/*
 * Test-only VDR audio sink. GPL-2.0-or-later.
 * Not built, installed or loaded by the normal plugin.
 */
#include <atomic>
#include <cstdint>
#include <chrono>
#include <thread>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>
#include <map>
#include <cstring>
#include <fstream>
#include <vdr/osd.h>
#include <sstream>
#include <functional>
#include <memory>
#include <condition_variable>
#include "../service.h"
#include "../lpcm-output-service.h"
#include <cassert>
#include <vdr/status.h>
#include <vdr/device.h>
#include <vdr/plugin.h>

static std::atomic<unsigned long long> pcmBytes{0};
static std::atomic<unsigned long long> nonZeroPcmBytes{0};
static std::atomic<unsigned long long> pcmEnergy{0};
static std::atomic<unsigned> delayMs{0}, plays{0}, freezes{0}, clears{0};
static std::atomic<unsigned long long> stillHash{0};
static std::atomic<unsigned> stillCount{0};
static std::atomic<int> stillWidth{0},stillHeight{0};
static std::atomic<bool> stillPes{false};
static std::mutex captureMutex;
static bool capturing=false;
static std::uint64_t captureBytes=0,captureHash=14695981039346656037ULL,captureBoundary=0;
static long long boundaryGapUs=-1;
static unsigned capturePeak=0,captureClipped=0;
static std::chrono::steady_clock::time_point lastPacket;

// Optional memory-backed OSD for the modern replay regression. Unlike the
// default dummy provider it executes VDR's real bitmap/pixmap drawing.
// Expose only synthetic fixture text and drawing properties to the test.
static std::mutex replayOsdMutex;
static std::map<std::pair<int,int>,std::string> replayOsdText,replayActiveText;
static bool replayHintVisible=false;
static std::string replayFocus;
static int replayOsdDepth=0;
static int nativeAlbumCoverPainted=0;
static std::string nativeAlbumTrackCount;
static int albumWidth=0,albumHeight=0;
static std::vector<std::uint32_t> albumPixels;
static bool replayOsdTransparent=false;
static std::vector<std::uint32_t> replayPixels;
static std::vector<unsigned char> replayStill;
static int replayWidth=1920,replayHeight=1080;
static int panelLeft=0,panelTop=0,panelWidth=0,panelHeight=0,progressTop=-1;
static void ReplayTestSize(int &w,int &h) {
  const char *size=getenv("MP3_TEST_REPLAY_SIZE");
  if(size && !strcmp(size,"sd")) {w=720;h=576;}
  else if(size && !strcmp(size,"hd")) {w=1280;h=720;}
  else {w=1920;h=1080;}
}
class cTestReplayOsd : public cOsd {
  bool panel=false,hint=false,albumBrowser=false;
public:
  cTestReplayOsd(int x,int y,uint level):cOsd(x,y,level){}
  ~cTestReplayOsd() override {
    std::lock_guard<std::mutex> guard(replayOsdMutex);
    if(panel){replayOsdDepth=0;replayOsdTransparent=false;replayOsdText.clear();replayActiveText.clear();replayFocus.clear();}
    if(hint){replayHintVisible=false;replayFocus.clear();}
    if(albumBrowser){nativeAlbumCoverPainted=0;albumPixels.clear();nativeAlbumTrackCount.clear();}
  }
  eOsdError SetAreas(const tArea *areas,int n) override {
    const auto result=cOsd::SetAreas(areas,n);
    int w=0,h=0;ReplayTestSize(w,h);
    // The full-width replay panel starts below the top safe-area edge,
    // unlike a full-screen menu, and is taller than the cover-only overlay.
    if(result==oeOk && n==1 && areas[0].bpp==32 && Top()>=h/10 && Top()<h/3 &&
       areas[0].Width()>=w*3/5 && areas[0].Height()>=h/2) {
      panel=true;
      std::lock_guard<std::mutex> guard(replayOsdMutex);
      replayOsdDepth=areas[0].bpp;replayOsdTransparent=false;replayOsdText.clear();replayActiveText.clear();
      replayWidth=w;replayHeight=h;
      panelLeft=Left();panelTop=Top();panelWidth=areas[0].Width();panelHeight=areas[0].Height();progressTop=-1;
      replayPixels.assign(static_cast<std::size_t>(w)*h,0);
    }
    return result;
  }
  void DrawRectangle(int x1,int y1,int x2,int y2,tColor color) override {
    cOsd::DrawRectangle(x1,y1,x2,y2,color);
    if(color==0xFF13232C && x1==0 && y1==0) {
      std::lock_guard<std::mutex> guard(replayOsdMutex);
      if(!albumBrowser) {
        ReplayTestSize(albumWidth,albumHeight);
        albumPixels.assign(static_cast<std::size_t>(albumWidth)*albumHeight,0);
      }
      albumBrowser=true;nativeAlbumCoverPainted=0;nativeAlbumTrackCount.clear();
    }
    if(panel) {
      std::lock_guard<std::mutex> guard(replayOsdMutex);
      if(x1==0 && x2>=Width()-1 && y1==0 && y2>=Height()-1)replayOsdTransparent=color==clrTransparent;
      if(color==0xFF656B70 && x2-x1>=Width()*3/4 && y2-y1<=Height()/20)
        progressTop=Top()+y1;
      for(auto *rows:{&replayOsdText,&replayActiveText})for(auto i=rows->begin();i!=rows->end();) {
        if(i->first.first>=y1 && i->first.first<=y2 && i->first.second>=x1 && i->first.second<=x2)i=rows->erase(i);else ++i;
      }
    }
  }
  void DrawText(int x,int y,const char *s,tColor fg,tColor bg,const cFont *font,
                int width=0,int height=0,int align=taDefault) override {
    cOsd::DrawText(x,y,s,fg,bg,font,width,height,align);
    if(s) {
      std::lock_guard<std::mutex> guard(replayOsdMutex);
      if(albumBrowser && !strncmp(s,"Tracks: ",8))nativeAlbumTrackCount=s;
      if(panel) {
        // DrawText may draw left and right aligned strings into the same
        // rectangle (elapsed and total time). Track their actual horizontal
        // text origins, matching VDR's memory pixmap alignment.
        int textX=x;
        const int textWidth=font->Width(s);
        if(width>textWidth && !(align&taLeft))
          textX+=(align&taRight)?width-textWidth:(width-textWidth)/2;
        replayOsdText[{y,textX}]=s;
        if(fg==0xFF75E6BD)replayActiveText[{y,textX}]=s;
      } else if(Top()>replayHeight*2/3 && Height()<=replayHeight/5 && Width()>=replayWidth*3/5 && (fg==0xFF15232D || fg==0xFF80F5EF)) {
        hint=true;replayHintVisible=true;
      }
      if((panel||hint) && (fg==0xFF15232D || fg==0xFF80F5EF))replayFocus=s;
    }
  }
  void Flush() override {
    if(IsTrueColor()){
      LOCK_PIXMAPS;
      while(cPixmap *pix=RenderPixmaps()) {
        // Verify the selected fixture cover in actual rendered VDR pixels,
        // and preserve a separate native album-browser framebuffer.
        if(albumBrowser) {
          if(auto *memory=dynamic_cast<cPixmapMemory*>(pix)) {
            const auto &v=pix->ViewPort();
            const int x=Left()+v.Left(),y=Top()+v.Top();
            const auto *data=reinterpret_cast<const std::uint32_t*>(memory->Data());
            unsigned red=0,blue=0;
            for(int i=0;i<v.Width()*v.Height();++i) {
              const auto c=data[i];
              if((c>>24)==255 && ((c>>8)&255)<60) {
                if(((c>>16)&255)>180 && (c&255)<60)++red;
                if((c&255)>180 && ((c>>16)&255)<60)++blue;
              }
            }
            std::lock_guard<std::mutex> guard(replayOsdMutex);
            if(red>100)nativeAlbumCoverPainted=1;
            if(blue>100)nativeAlbumCoverPainted=2;
            if(x>=0 && y>=0 && v.Width()>0 && v.Height()>0 &&
               x+v.Width()<=albumWidth && y+v.Height()<=albumHeight &&
               albumPixels.size()==static_cast<std::size_t>(albumWidth)*albumHeight)
              for(int row=0;row<v.Height();++row)
                std::memcpy(albumPixels.data()+(y+row)*albumWidth+x,
                  data+row*v.Width(),v.Width()*sizeof(std::uint32_t));
          }
        }
        // Test-only framebuffer assembled from VDR's actual dirty pixmaps.
        if(panel) {
          const auto &v=pix->ViewPort();
          auto *memory=dynamic_cast<cPixmapMemory*>(pix);
          const int x=Left()+v.Left(),y=Top()+v.Top();
          std::lock_guard<std::mutex> guard(replayOsdMutex);
          if(memory && x>=0 && y>=0 && v.Width()>0 && v.Height()>0 &&
             x+v.Width()<=replayWidth && y+v.Height()<=replayHeight && replayPixels.size()==static_cast<std::size_t>(replayWidth)*replayHeight)
            for(int row=0;row<v.Height();++row)
              std::memcpy(replayPixels.data()+(y+row)*replayWidth+x,
                memory->Data()+row*v.Width()*sizeof(std::uint32_t),v.Width()*sizeof(std::uint32_t));
        }
        DestroyPixmap(pix);
      }
    }
  }
};
class cTestReplayProvider : public cOsdProvider {
protected:
  cOsd *CreateOsd(int x,int y,uint level) override {return new cTestReplayOsd(x,y,level);}
  bool ProvidesTrueColor() override {return true;}
};

class cTestAudioDevice : public cDevice {
public:
  bool HasDecoder(void) const override { return true; }
  void GetOsdSize(int &w,int &h,double &aspect) override {
    if(getenv("MP3_TEST_REPLAY_OSD")){ReplayTestSize(w,h);aspect=1.0;}
    else cDevice::GetOsdSize(w,h,aspect);
  }
  bool SetPlayMode(ePlayMode) override { return true; }
  bool Poll(cPoller &,int) override { return true; }
  bool Flush(int) override { return true; }
  void Play(void) override { cDevice::Play(); ++plays; }
  void Freeze(void) override { cDevice::Freeze(); ++freezes; }
  void Clear(void) override { cDevice::Clear(); ++clears; }
  int PlayVideo(const uchar *,int length) override { return length; }
  void StillPicture(const uchar *data,int length) override {
    // Validate the actual VDR device boundary as a PES-only output
    // would. Retain ES hashing for legacy static fallback tests.
    std::vector<unsigned char> es;
    bool pes=length>=9 && data[0]==0 && data[1]==0 && data[2]==1 && data[3]==0xe0;
    if(pes) {
      for(int off=0;off<length;) {
        if(length-off<9) { pes=false; break; }
        const auto *p=data+off;
        const int n=(int(p[4])<<8)|p[5];
        if(p[0] || p[1] || p[2]!=1 || p[3]!=0xe0 ||
           n<=3 || n+6>length-off || p[6]!=0x80 || p[7] || p[8]) {
          pes=false; break;
        }
        es.insert(es.end(),p+9,p+6+n);
        off+=n+6;
      }
    }
    if(pes) { data=es.data(); length=static_cast<int>(es.size()); }
    std::uint64_t hash=14695981039346656037ULL;
    for(int i=0;i<length;++i) { hash^=data[i]; hash*=1099511628211ULL; }
    stillPes=pes;
    stillWidth=0; stillHeight=0;
    for(int i=0;i+6<length;++i) {
      if(data[i]==0 && data[i+1]==0 && data[i+2]==1 && data[i+3]==0xb3) {
        stillWidth=(data[i+4]<<4)|(data[i+5]>>4);
        stillHeight=((data[i+5]&15)<<8)|data[i+6];
        break;
      }
    }
    if(getenv("MP3_TEST_REPLAY_DUMP")) {
      std::lock_guard<std::mutex> guard(replayOsdMutex);
      replayStill.assign(data,data+length);
    }
    stillHash=hash; ++stillCount;
  }
  int PlayAudio(const uchar *data,int length,uchar id) override {
    if(id==0xA0 && length>9) {
      const int offset=9+data[8]+7; // PES and DVD LPCM headers
      if(offset<length) {
        if(getenv("MP3_TEST_LPCM24")) {
          // Canonical chronological 24-bit sample bytes, independently
          // unpacked from the actual PES received by VDR's device.
          const int quant=(data[offset-2]>>6)&3;
          const int payload=length-offset;
          assert((data[offset-2]&7)==1);
          assert(quant==2 || (quant==0 && payload==4));
          assert(quant!=2 || payload%12==0);
          std::vector<unsigned char> canonical;
          if(quant==2) {
            for(int i=offset;i<length;i+=12)
              for(int j=0;j<4;++j) {
                canonical.push_back(data[i+2*j]);
                canonical.push_back(data[i+2*j+1]);
                canonical.push_back(data[i+8+j]);
              }
          } else {
            for(int i=offset;i<length;i+=2) {
              canonical.push_back(data[i]);
              canonical.push_back(data[i+1]);
              canonical.push_back(0);
            }
          }
          pcmBytes.fetch_add(canonical.size());
          {
            std::lock_guard<std::mutex> lock(captureMutex);
            if(capturing) {
              const auto now=std::chrono::steady_clock::now();
              if(captureBytes==captureBoundary && captureBytes>0)
                boundaryGapUs=std::chrono::duration_cast<std::chrono::microseconds>(now-lastPacket).count();
              else if(captureBytes<captureBoundary && captureBytes+canonical.size()>captureBoundary)
                boundaryGapUs=0;
              for(auto byte:canonical) {captureHash^=byte;captureHash*=1099511628211ULL;}
              captureBytes+=canonical.size(); lastPacket=now;
            }
          }
          if(delayMs.load()) std::this_thread::sleep_for(std::chrono::milliseconds(delayMs.load()));
          return length;
        }
        pcmBytes.fetch_add(length-offset);
        unsigned long long nonzero=0;
        for(int i=offset;i<length;++i) if(data[i]) ++nonzero;
        nonZeroPcmBytes.fetch_add(nonzero);
        unsigned long long energy=0;
        for(int i=offset;i+1<length;i+=2) {
          int sample=(int(data[i])<<8)|data[i+1];
          if(sample>=32768) sample-=65536;
          energy+=static_cast<unsigned long long>(static_cast<long long>(sample)*sample);
        }
        pcmEnergy.fetch_add(energy);
        {
          std::lock_guard<std::mutex> lock(captureMutex);
          if(capturing) {
            const auto now=std::chrono::steady_clock::now();
            if(captureBytes==captureBoundary && captureBytes>0)
              boundaryGapUs=std::chrono::duration_cast<std::chrono::microseconds>(now-lastPacket).count();
            else if(captureBytes<captureBoundary && captureBytes+length-offset>captureBoundary)
              boundaryGapUs=0; // boundary inside a single packet
            for(int i=offset;i<length;++i) { captureHash^=data[i]; captureHash*=1099511628211ULL; }
            for(int i=offset;i+1<length;i+=2) {
              int sample=(int(data[i])<<8)|data[i+1];
              if(sample>=32768) sample-=65536;
              unsigned magnitude=sample<0?-sample:sample;
              if(magnitude>capturePeak) capturePeak=magnitude;
              if(sample==32767 || sample==-32768) ++captureClipped;
            }
            captureBytes+=length-offset; lastPacket=now;
          }
        }
        if(delayMs.load()) std::this_thread::sleep_for(std::chrono::milliseconds(delayMs.load()));
      }
    }
    return length;
  }
};

class cTestMenuStatus : public cStatus {
  std::mutex mutex;
  std::string title,current,message;
  std::vector<std::string> rows;
protected:
  void OsdClear(void) override {
    std::lock_guard<std::mutex> guard(mutex);
    title.clear(); current.clear(); message.clear(); rows.clear();
  }
  void OsdTitle(const char *text) override {
    std::lock_guard<std::mutex> guard(mutex);
    title=text?text:""; current.clear(); rows.clear();
  }
  void OsdCurrentItem(const char *text,int) override {
    std::lock_guard<std::mutex> guard(mutex);
    current=text?text:"";
  }
  void OsdStatusMessage(const char *text) override {
    std::lock_guard<std::mutex> guard(mutex);
    message=text?text:"";
  }
  void OsdItem(const char *text,int index) override {
    if(index<0||index>=4096)return;
    std::lock_guard<std::mutex> guard(mutex);
    if(rows.size()<=static_cast<std::size_t>(index))rows.resize(index+1);
    rows[index]=text?text:"";
  }
public:
  cString Snapshot() {
    std::lock_guard<std::mutex> guard(mutex);
    return cString::sprintf("%s|%s",title.c_str(),current.c_str());
  }
  cString Message() {
    std::lock_guard<std::mutex> guard(mutex);
    return cString::sprintf("message: %s",message.c_str());
  }
  cString Rows() {
    std::lock_guard<std::mutex> guard(mutex);
    std::string result="rows:";
    for(const auto &row:rows)result+="|"+row;
    return cString(result.c_str());
  }
};

class cPluginTestOutput : public cPlugin {
  cTestMenuStatus status;
  std::vector<MP3EventV1> events;
  bool eventThreadOk=true, sequenceOk=true, reentrantOk=true;
  std::string queryResult,playResult,editResult,artworkResult;
  unsigned queryCompletions=0,playCompletions=0,editCompletions=0,artworkCompletions=0;
  std::mutex eventMutex,dispatchMutex;
  std::condition_variable dispatched;
  std::function<void()> pending;
  template<class T,class F> bool InvokeWith(T &data,F call) {
    if(cThread::IsMainThread()) return call(data);
    struct Request { T value; bool done=false,ok=false; };
    auto request=std::make_shared<Request>(); request->value=data;
    std::unique_lock<std::mutex> lock(dispatchMutex);
    if(pending) return false;
    pending=[this,request,call] {
      const bool ok=call(request->value);
      { std::lock_guard<std::mutex> guard(dispatchMutex); request->ok=ok; request->done=true; }
      dispatched.notify_all();
    };
    if(!dispatched.wait_for(lock,std::chrono::seconds(5),[&]{return request->done;})) return false;
    data=request->value; return request->ok;
  }
  template<class T> bool Invoke(const char *id,T &data) {
    return InvokeWith(data,[id](T &value) {
      auto *mp3=cPluginManager::GetPlugin("mp3");
      return mp3 && mp3->Service(id,&value);
    });
  }
public:
  const char *Version(void) override { return "0.1"; }
  const char *Description(void) override { return "CI audio sink, not a real output plugin"; }
  bool Initialize(void) override {
    new cTestAudioDevice; // owned by VDR's device registry
    if(getenv("MP3_TEST_REPLAY_OSD"))new cTestReplayProvider; // owned by VDR
    return true;
  }
  void MainThreadHook() override {
    std::function<void()> work;
    { std::lock_guard<std::mutex> guard(dispatchMutex); work=std::move(pending); pending=nullptr; }
    if(work) work();
  }
  bool Service(const char *id,void *data) override {
    if(!strcmp(id,VDR_LPCM24_SERVICE)) {
      if(!getenv("MP3_TEST_LPCM24")) return false;
      if(data) {
        auto &r=*static_cast<VdrLpcm24_v1_0*>(data);
        if(r.size==sizeof(r))
          r.accepted=r.device==cDevice::PrimaryDevice() && dynamic_cast<const cTestAudioDevice*>(r.device)!=nullptr;
      }
      return true;
    }
    std::lock_guard<std::mutex> guard(eventMutex);
    if(!strcmp(id,"MP3-CatalogArtworkResult-v1")) {
      if(!data) return true;
      const auto &r=*static_cast<const MP3CatalogArtworkResultV1*>(data);
      if(r.size!=sizeof(r) || (r.bytes && !r.png)) return false;
      eventThreadOk=eventThreadOk && cThread::IsMainThread();
      unsigned width=0,height=0;
      if(r.bytes>=24 && !memcmp(r.png,"\211PNG\r\n\032\n",8)) {
        for(unsigned i=16;i<20;++i) width=(width<<8)|r.png[i];
        for(unsigned i=20;i<24;++i) height=(height<<8)|r.png[i];
      }
      ++artworkCompletions;
      artworkResult=std::to_string(r.requestId)+" "+std::to_string(r.status)+" "+std::to_string(r.bytes)+" "+std::to_string(width)+" "+std::to_string(height);
      return true;
    }
    if(!strcmp(id,"MP3-CatalogResult-v1")) {
      if(!data) return true;
      const auto &r=*static_cast<const MP3CatalogResultV1*>(data);
      if(r.size!=sizeof(r) || (r.count && !r.rows)) return false;
      eventThreadOk=eventThreadOk && cThread::IsMainThread();
      ++queryCompletions;
      queryResult=std::to_string(r.requestId)+" "+std::to_string(r.status)+" "+std::to_string(r.flags)+" "+std::to_string(r.count);
      for(unsigned i=0;i<r.count;++i) {
        const auto &row=r.rows[i];
        queryResult+="|"+std::to_string(row.id)+","+std::to_string(row.favorite)+","+std::to_string(row.count)+","+row.title;
        if(row.flags&MP3_CATALOG_ALBUM_SOURCE_ALIAS) queryResult+=","+std::string(row.source);
        if(r.kind==MP3_CATALOG_TRACK_BY_ID) queryResult+=","+std::string(row.source)+","+row.path;
      }
      return true;
    }
    if(!strcmp(id,"MP3-CatalogPlayResult-v1")) {
      if(!data) return true;
      const auto &r=*static_cast<const MP3CatalogPlayResultV1*>(data);
      if(r.size!=sizeof(r)) return false;
      eventThreadOk=eventThreadOk && cThread::IsMainThread();
      ++playCompletions;
      playResult=std::to_string(r.requestId)+" "+std::to_string(r.status)+" "+std::to_string(r.count);
      return true;
    }
    if(!strcmp(id,"MP3-CatalogEditResult-v1")) {
      if(!data) return true;
      const auto &r=*static_cast<const MP3CatalogEditResultV1*>(data);
      if(r.size!=sizeof(r)) return false;
      eventThreadOk=eventThreadOk && cThread::IsMainThread();
      ++editCompletions;
      editResult=std::to_string(r.requestId)+" "+std::to_string(r.status);
      return true;
    }
    if(strcmp(id,"MP3-Event-v1")) return false;
    if(!data) return true;
    const auto &e=*static_cast<const MP3EventV1*>(data);
    if(e.size!=sizeof(e) || e.state.size!=sizeof(e.state)) return false;
    eventThreadOk=eventThreadOk && cThread::IsMainThread();
    if(!events.empty() && events.back().state.sequence>=e.state.sequence) sequenceOk=false;
    MP3PlaybackStateV1 snap{}; snap.size=sizeof(snap);
    auto *mp3=cPluginManager::GetPlugin("mp3");
    reentrantOk=reentrantOk && mp3 && mp3->Service("MP3-PlaybackState-v1",&snap) && snap.sequence>=e.state.sequence;
    if(events.size()>=2048) events.erase(events.begin());
    events.push_back(e);
    return true;
  }
  cString SVDRPCommand(const char *command,const char *option,int &code) override {
    auto *mp3=cPluginManager::GetPlugin("mp3");
    if(!strcasecmp(command,"MP3CAP")) {
      MP3CapabilitiesV1 caps{}; caps.size=sizeof(caps);
      if(!mp3 || !mp3->Service("MP3-Capabilities-v1",&caps)) { code=550; return "Unavailable"; }
      return cString::sprintf("%u",caps.flags);
    }
    if(!strcasecmp(command,"MP3LYRICS")) {
      auto page=std::make_unique<MP3LyricsPageV1>();
      page->size=sizeof(*page);
      long long track=0;
      if(sscanf(option,"%lld %u %u",&track,&page->offset,&page->limit)!=3) { code=501;return "Invalid"; }
      page->trackId=track;
      if(!Invoke("MP3-LyricsPage-v1",*page)) {code=550;return "Unavailable";}
      std::string result=std::to_string(page->status)+" "+std::to_string(page->state)+" "+
        std::to_string(page->kind)+" "+std::to_string(page->revision)+" "+
        std::to_string(page->total)+" "+std::to_string(page->count);
      for(unsigned i=0;i<page->count;++i)
        result+="|"+std::to_string(page->lines[i].timeMs)+","+page->lines[i].text;
      return cString(result.c_str());
    }
    if(!strcasecmp(command,"MP3QUEUE")) {
      MP3QueuePageV1 page{}; page.size=sizeof(page);
      if(sscanf(option,"%u %u",&page.offset,&page.limit)!=2 ||
         !Invoke("MP3-QueuePage-v1",page)) { code=550; return "Unavailable"; }
      std::string result=std::to_string(page.status)+" "+std::to_string(page.revision)+" "+
        std::to_string(page.selected)+" "+std::to_string(page.total)+" "+std::to_string(page.count);
      for(unsigned i=0;i<page.count;++i) {
        const auto &row=page.rows[i];
        result+="|"+std::to_string(row.position)+","+std::to_string(row.trackId)+","+row.title;
      }
      return cString(result.c_str());
    }
    if(!strcasecmp(command,"MP3STATE")) {
      MP3PlaybackStateV1 s{}; s.size=sizeof(s);
      if(!mp3 || !mp3->Service("MP3-PlaybackState-v1",&s)) { code=550; return "Unavailable"; }
      return cString::sprintf("%u %lld %d %d %u %u %u %llu %d|%s",s.mode,(long long)s.trackId,s.selected,s.count,s.loop,s.shuffle,s.scan,(unsigned long long)s.sequence,s.positionMs,s.filename);
    }
    if(!strcasecmp(command,"MP3CMD")) {
      MP3PlaybackControlV1 c{}; c.size=sizeof(c);
      std::istringstream in(option?option:"");
      if(!(in>>c.action>>c.seconds) || !Invoke("MP3-PlaybackControl-v1",c)) { code=550; return "Unavailable"; }
      return cString::sprintf("%u",c.result);
    }
    if(!strcasecmp(command,"MP3ART")) {
      MP3CatalogArtworkV1 q{}; q.size=sizeof(q); q.trackId=strtoll(option?option:"0",nullptr,10);
      { std::lock_guard<std::mutex> guard(eventMutex); artworkResult.clear(); }
      if(!Invoke("MP3-CatalogArtwork-v1",q)) { code=550; return "Unavailable"; }
      return cString::sprintf("%llu %u",(unsigned long long)q.requestId,q.status);
    }
    if(!strcasecmp(command,"MP3ARTRESULT")) {
      std::lock_guard<std::mutex> guard(eventMutex);
      return cString(artworkResult.empty()?"pending":artworkResult.c_str());
    }
    if(!strcasecmp(command,"MP3SCAN")) {
      MP3CatalogScanV1 q{}; q.size=sizeof(q); q.action=atoi(option?option:"0");
      if(!Invoke("MP3-CatalogScan-v1",q)) { code=550; return "Unavailable"; }
      return cString::sprintf("%u",q.status);
    }
    if(!strcasecmp(command,"MP3SERVICECHECK")) {
      if(!mp3) { code=550; return "Unavailable"; }
      const int check=atoi(option?option:"");
      bool valid=false;
      MP3CatalogQueryV1 q{}; q.size=sizeof(q); q.kind=MP3_CATALOG_TRACKS; q.limit=1;
      switch(check) {
        case 1: {
          MP3CapabilitiesV1 caps{}; caps.size=sizeof(caps);
          MP3CapabilitiesV1 bad{}; bad.size=sizeof(bad)-1;
          valid=mp3->Service("MP3-Capabilities-v1",nullptr) &&
            mp3->Service("MP3-Capabilities-v1",&caps) &&
            !mp3->Service("MP3-Capabilities-v1",&bad);
          break;
        }
        case 2:
          q.limit=0;
          valid=Invoke("MP3-CatalogQuery-v1",q) && q.status==MP3_CATALOG_INVALID && !q.requestId;
          break;
        case 3:
          memset(q.search,'x',sizeof(q.search));
          valid=Invoke("MP3-CatalogQuery-v1",q) && q.status==MP3_CATALOG_INVALID && !q.requestId;
          break;
        case 4:
          q.kind=MP3_CATALOG_ARTISTS; q.artist[0]='x';
          valid=Invoke("MP3-CatalogQuery-v1",q) && q.status==MP3_CATALOG_INVALID;
          break;
        case 5: {
          // Deliberately call from a non-main thread.
          std::thread worker([&] {
            valid=mp3->Service("MP3-CatalogQuery-v1",&q) &&
              q.status==MP3_CATALOG_WRONG_THREAD && !q.requestId;
          });
          worker.join();
          break;
        }
        case 6: {
          MP3CatalogPlayV1 play{}; play.size=sizeof(play); play.kind=MP3_PLAY_TRACK; play.id=-1;
          valid=Invoke("MP3-CatalogPlay-v1",play) && play.status==MP3_CATALOG_INVALID && !play.requestId;
          break;
        }
        case 7: {
          MP3CatalogArtworkV1 art{}; art.size=sizeof(art);
          valid=Invoke("MP3-CatalogArtwork-v1",art) && art.status==MP3_CATALOG_INVALID && !art.requestId;
          break;
        }
        case 8: {
          MP3CatalogEditV1 edit{}; edit.size=sizeof(edit); edit.kind=MP3_EDIT_FAVORITE; edit.trackId=1; edit.favorite=2;
          valid=Invoke("MP3-CatalogEdit-v1",edit) && edit.status==MP3_CATALOG_INVALID && !edit.requestId;
          break;
        }
      }
      if(!valid) { code=550; return cString::sprintf("Service contract check %d failed",check); }
      return "PASS";
    }
    if(!strcasecmp(command,"MP3COMPLETIONS")) {
      std::lock_guard<std::mutex> guard(eventMutex);
      return cString::sprintf("%u %u %u %u",queryCompletions,playCompletions,editCompletions,artworkCompletions);
    }
    if(!strcasecmp(command,"MP3BATCH")) {
      // Submit all four independent families and their duplicate requests in
      // ONE owner-thread call. Even a fast worker cannot be consumed between
      // submissions; no timing-dependent BUSY assertion.
      struct Batch {
        MP3CatalogQueryV1 query{};
        MP3CatalogPlayV1 play{};
        MP3CatalogEditV1 edit{};
        MP3CatalogArtworkV1 art{};
      } batch;
      batch.query.size=sizeof(batch.query); batch.query.kind=MP3_CATALOG_TRACKS; batch.query.limit=1;
      batch.play.size=sizeof(batch.play); batch.play.kind=MP3_PLAY_TRACK; batch.play.id=INT64_MAX;
      batch.edit.size=sizeof(batch.edit); batch.edit.kind=MP3_EDIT_FAVORITE; batch.edit.trackId=INT64_MAX; batch.edit.favorite=1;
      batch.art.size=sizeof(batch.art); batch.art.trackId=INT64_MAX;
      { std::lock_guard<std::mutex> guard(eventMutex); queryResult.clear(); playResult.clear(); editResult.clear(); artworkResult.clear(); }
      bool valid=InvokeWith(batch,[](Batch &b) {
        auto *provider=cPluginManager::GetPlugin("mp3");
        if(!provider) return false;
        auto pair=[provider](const char *id,auto &data) {
          if(!provider->Service(id,&data) || data.status!=MP3_CATALOG_ACCEPTED || !data.requestId) return false;
          auto rejected=data;
          return provider->Service(id,&rejected) && rejected.status==MP3_CATALOG_BUSY && !rejected.requestId;
        };
        // Do not short-circuit families so the test reports failure only
        // after exercising all four independent submission paths.
        const bool q=pair("MP3-CatalogQuery-v1",b.query);
        const bool p=pair("MP3-CatalogPlay-v1",b.play);
        const bool e=pair("MP3-CatalogEdit-v1",b.edit);
        const bool a=pair("MP3-CatalogArtwork-v1",b.art);
        return q && p && e && a;
      });
      if(!valid) { code=550; return "Concurrent service admission failed"; }
      return cString::sprintf("%llu %llu %llu %llu",
        (unsigned long long)batch.query.requestId,(unsigned long long)batch.play.requestId,
        (unsigned long long)batch.edit.requestId,(unsigned long long)batch.art.requestId);
    }
    if(!strcasecmp(command,"MP3QUERY") || !strcasecmp(command,"MP3QUERYARTIST")) {
      MP3CatalogQueryV1 q{}; q.size=sizeof(q);
      std::istringstream in(option?option:"");
      std::string search;
      int64_t identity=0;
      if(!(in>>q.kind>>q.limit>>q.offset>>q.flags>>identity)) { code=501; return "Bad query"; }
      if(q.kind==MP3_CATALOG_TRACK_BY_ID) q.trackId=identity; else q.playlistId=identity;
      std::getline(in>>std::ws,search);
      if(!strcasecmp(command,"MP3QUERYARTIST"))
        strn0cpy(q.artist,search.c_str(),sizeof(q.artist));
      else
        strn0cpy(q.search,search.c_str(),sizeof(q.search));
      { std::lock_guard<std::mutex> guard(eventMutex); queryResult.clear(); }
      if(!Invoke("MP3-CatalogQuery-v1",q)) { code=550; return "Unavailable"; }
      return cString::sprintf("%llu %u",(unsigned long long)q.requestId,q.status);
    }
    if(!strcasecmp(command,"MP3QUERYRESULT")) { std::lock_guard<std::mutex> guard(eventMutex); return cString(queryResult.empty()?"pending":queryResult.c_str()); }
    if(!strcasecmp(command,"MP3ALBUM") || !strcasecmp(command,"MP3ALBUMALIAS")) {
      MP3CatalogPlayV1 q{}; q.size=sizeof(q);
      q.kind=!strcasecmp(command,"MP3ALBUMALIAS")?MP3_PLAY_ALBUM_ALIAS:MP3_PLAY_ALBUM;
      strn0cpy(q.source,option?option:"",sizeof(q.source));
      strn0cpy(q.album,"Continuous",sizeof(q.album));
      strn0cpy(q.albumArtist,"CI",sizeof(q.albumArtist));
      { std::lock_guard<std::mutex> guard(eventMutex); playResult.clear(); }
      if(!Invoke("MP3-CatalogPlay-v1",q)) { code=550; return "Unavailable"; }
      return cString::sprintf("%llu %u",(unsigned long long)q.requestId,q.status);
    }
    if(!strcasecmp(command,"MP3CATPLAY")) {
      MP3CatalogPlayV1 q{}; q.size=sizeof(q);
      std::istringstream in(option?option:"");
      if(!(in>>q.kind>>q.id>>q.enqueue)) { code=501; return "Bad play"; }
      { std::lock_guard<std::mutex> guard(eventMutex); playResult.clear(); }
      if(!Invoke("MP3-CatalogPlay-v1",q)) { code=550; return "Unavailable"; }
      return cString::sprintf("%llu %u",(unsigned long long)q.requestId,q.status);
    }
    if(!strcasecmp(command,"MP3CATPLAYRESULT")) { std::lock_guard<std::mutex> guard(eventMutex); return cString(playResult.empty()?"pending":playResult.c_str()); }
    if(!strcasecmp(command,"MP3EDIT")) {
      MP3CatalogEditV1 q{}; q.size=sizeof(q);
      std::istringstream in(option?option:"");
      std::string name;
      if(!(in>>q.kind>>q.trackId>>q.playlistId>>q.favorite)) { code=501; return "Bad edit"; }
      std::getline(in>>std::ws,name);
      strn0cpy(q.name,name.c_str(),sizeof(q.name));
      { std::lock_guard<std::mutex> guard(eventMutex); editResult.clear(); }
      if(!Invoke("MP3-CatalogEdit-v1",q)) { code=550; return "Unavailable"; }
      return cString::sprintf("%llu %u",(unsigned long long)q.requestId,q.status);
    }
    if(!strcasecmp(command,"MP3EDITRESULT")) { std::lock_guard<std::mutex> guard(eventMutex); return cString(editResult.empty()?"pending":editResult.c_str()); }
    if(!strcasecmp(command,"MP3EVENTS")) {
      std::lock_guard<std::mutex> guard(eventMutex);
      std::string result;
      for(const auto &e:events) {
        if(!result.empty()) result+=';';
        result+=std::to_string(e.kind)+","+std::to_string(e.state.mode)+","+std::to_string(e.state.trackId)+","+std::to_string(e.state.positionMs)+","+std::to_string(e.state.scan);
      }
      return cString::sprintf("%d %d %d|%s",eventThreadOk,sequenceOk,reentrantOk,result.c_str());
    }
    if(!strcasecmp(command,"LIBRARYTRACKCOUNT")) {
      std::lock_guard<std::mutex> guard(replayOsdMutex);
      return cString(nativeAlbumTrackCount.empty()?"none":nativeAlbumTrackCount.c_str());
    }
    if(!strcasecmp(command,"LIBRARYCOVER")) {
      std::lock_guard<std::mutex> guard(replayOsdMutex);
      code=900;return cString::sprintf("%d",nativeAlbumCoverPainted);
    }
    if(!strcasecmp(command,"LIBRARYDUMP")) {
      const char *dir=getenv("MP3_TEST_REPLAY_DUMP");
      std::lock_guard<std::mutex> guard(replayOsdMutex);
      if(!dir || !nativeAlbumCoverPainted || albumPixels.empty()) {
        code=550;return "No rendered album cover";
      }
      std::ofstream overlay(std::string(dir)+"/library.bgra",std::ios::binary|std::ios::trunc);
      overlay.write(reinterpret_cast<const char*>(albumPixels.data()),albumPixels.size()*sizeof(std::uint32_t));
      overlay.close();
      if(!overlay){code=550;return "Album frame write failed";}
      return "Rendered album frame";
    }
    if(!strcasecmp(command,"REPLAYGEOMETRY")) {
      std::lock_guard<std::mutex> guard(replayOsdMutex);
      if(replayOsdDepth!=32){code=550;return "No replay panel";}
      return cString::sprintf("%d %d %d %d %d %d %d",replayWidth,replayHeight,
          panelLeft,panelTop,panelWidth,panelHeight,progressTop);
    }
    if(!strcasecmp(command,"REPLAYDUMP")) {
      const char *dir=getenv("MP3_TEST_REPLAY_DUMP");
      std::lock_guard<std::mutex> guard(replayOsdMutex);
      if(!dir || replayOsdDepth!=32 || replayPixels.size()!=static_cast<std::size_t>(replayWidth)*replayHeight || replayStill.empty()) {
        code=550;return "No rendered replay frame";
      }
      const std::string base=dir;
      std::ofstream overlay(base+"/osd.bgra",std::ios::binary|std::ios::trunc);
      std::ofstream still(base+"/still.m2v",std::ios::binary|std::ios::trunc);
      overlay.write(reinterpret_cast<const char*>(replayPixels.data()),replayPixels.size()*sizeof(std::uint32_t));
      still.write(reinterpret_cast<const char*>(replayStill.data()),replayStill.size());
      overlay.close();still.close();
      if(!overlay || !still){code=550;return "Replay frame write failed";}
      return "Rendered replay frame";
    }
    if(!strcasecmp(command,"REPLAYFOCUS")) {
      std::lock_guard<std::mutex> guard(replayOsdMutex);
      return cString(replayFocus.empty()?"none":replayFocus.c_str());
    }
    if(!strcasecmp(command,"REPLAYACTIVE")) {
      std::lock_guard<std::mutex> guard(replayOsdMutex);
      std::string value;
      for(const auto &row:replayActiveText)value+="|"+row.second;
      return cString(value.empty()?"none":value.c_str());
    }
    if(!strcasecmp(command,"REPLAYHINT")) {
      std::lock_guard<std::mutex> guard(replayOsdMutex);
      return cString(replayHintVisible?"1":"0");
    }
    if(!strcasecmp(command,"REPLAYOSD")) {
      std::lock_guard<std::mutex> guard(replayOsdMutex);
      std::string value=std::to_string(replayOsdDepth)+" "+(replayOsdTransparent?"1":"0");
      for(const auto &row:replayOsdText)value+="|"+row.second;
      return cString(value.c_str());
    }
    if(!strcasecmp(command,"OSD")) return status.Snapshot();
    if(!strcasecmp(command,"OSDMESSAGE")) return status.Message();
    if(!strcasecmp(command,"OSDROWS")) return status.Rows();
    if(!strcasecmp(command,"STILLPES")) return stillPes.load()?"1":"0";
    if(!strcasecmp(command,"STILL")) return cString::sprintf("%u %llu %d %d",stillCount.load(),stillHash.load(),stillWidth.load(),stillHeight.load());
    if(!strcasecmp(command,"CLEARS")) return cString::sprintf("%u",clears.load());
    if(!strcasecmp(command,"CONTROL")) return cString::sprintf("%u %u",plays.load(),freezes.load());
    if(!strcasecmp(command,"DELAY")) {
      const int ms=atoi(option);
      if(ms<0 || ms>100) { code=501; return "Invalid test delay"; }
      delayMs=ms;
      return "Test delay set";
    }
    if(!strcasecmp(command,"PCMCAPTURE")) {
      std::lock_guard<std::mutex> lock(captureMutex);
      captureBytes=0; captureHash=14695981039346656037ULL;
      capturePeak=captureClipped=0;
      captureBoundary=strtoull(option?option:"0",nullptr,10); boundaryGapUs=-1; capturing=true;
      return "Capture started";
    }
    if(!strcasecmp(command,"PCMPEAK")) {
      std::lock_guard<std::mutex> lock(captureMutex);
      return cString::sprintf("%u %u",capturePeak,captureClipped);
    }
    if(!strcasecmp(command,"PCMRESULT")) {
      std::lock_guard<std::mutex> lock(captureMutex);
      return cString::sprintf("%llu %llu %lld",static_cast<unsigned long long>(captureBytes),
        static_cast<unsigned long long>(captureHash),boundaryGapUs);
    }
    if(!strcasecmp(command,"ENERGY")) return cString::sprintf("%llu",pcmEnergy.load());
    if(!strcasecmp(command,"BYTES"))
      return cString::sprintf("%llu %llu",pcmBytes.load(),nonZeroPcmBytes.load());
    return NULL;
  }
};

VDRPLUGINCREATOR(cPluginTestOutput);
