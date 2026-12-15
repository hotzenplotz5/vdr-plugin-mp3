// SPDX-License-Identifier: GPL-2.0-or-later
#ifdef HAVE_MUSIC_AVDECODER
#include "decoder-av.h"
#include <chrono>
#include <cmath>
#include <climits>

void cAvInfo::Read(mp3audio::LocalAvFile &file,cFileInfo &fi) {
  if(HasInfo()) return;
  cCacheData *cached=InfoCache.Search(&fi);
  if(cached) {
    // Match the native cache policy: only reuse normalization and metadata
    // owned by this decoder and this exact file identity.
    if(cached->DecoderID==DEC_AV && cached->SampleFreq==file.rate && cached->Channels==file.channels) {
      Set(cached);cached->Unlock();ConvertToSys();return;
    }
    cached->Unlock();
  }
  Clear();
  auto tag=[&](const char *key)->char * {
    const char *value=file.Tag(key);
    if(!value || !*value) return nullptr;
    char *copy=strdup(value);
    if(copy) for(char *p=copy;*p;++p) if(*p=='\n' || *p=='\r') *p=' ';
    return copy;
  };
  Title=tag("title");Artist=tag("artist");Album=tag("album");
  FakeTitle(fi.Filename);
  const char *date=file.Tag("date");
  if(date) {char *end=nullptr;const long year=strtol(date,&end,10);
    if(end-date==4 && (!*end || *end=='-' || *end=='/') && year>=1800 && year<=2100) Year=static_cast<int>(year);}
  Frames=static_cast<int>(std::min<int64_t>(file.durationSamples,INT_MAX));
  Total=static_cast<int>(std::min<int64_t>(file.durationSamples/file.rate,INT_MAX));
  SampleFreq=file.rate;Channels=file.channels;ChMode=Channels>1?3:0;Bitrate=file.bitrate;
  DecoderID=DEC_AV;InfoDone();
  InfoCache.Cache(this,&fi);ConvertToSys();
}
cAvDecoder::cAvDecoder(const char *name):cDecoder(name),file(name) {}
cAvDecoder::~cAvDecoder(){Clean();}
bool cAvDecoder::Probe(bool keep) {
  if(!file.FileInfo(false)) return false;
  std::unique_ptr<mp3audio::LocalAvFile> candidate(new mp3audio::LocalAvFile);
  if(!candidate->Open(filename)) return false;
  info.Read(*candidate,file);
  if(keep) reader=std::move(candidate);
  return true;
}
bool cAvDecoder::Valid() {
  if(!TryLock()) return false;
  const bool ok=Probe(false);Unlock();return ok;
}
cFileInfo *cAvDecoder::FileInfo() {
  if(file.HasInfo()) return &file;
  if(!TryLock()) return nullptr;
  const bool ok=Probe(false);Unlock();return ok?&file:nullptr;
}
cSongInfo *cAvDecoder::SongInfo(bool get) {
  if(info.HasInfo()) return &info;
  if(!get || !TryLock()) return nullptr;
  const bool ok=Probe(false);Unlock();return ok?&info:nullptr;
}
cPlayInfo *cAvDecoder::PlayInfo() {
  if(!playing) return nullptr;
  pi.Index=static_cast<int>(std::min<int64_t>(index/info.SampleFreq,INT_MAX));
  pi.Total=info.Total;return &pi;
}
void cAvDecoder::Clean() {
  playing=false;
  {std::lock_guard<std::mutex> guard(bufferMutex);run=false;changed.notify_all();}
  if(worker.joinable()) worker.join();
  reader.reset();ready=reading=false;count=0;index=0;
}
bool cAvDecoder::Start() {
  Lock(true);Clean();
  bool ok=false;
  if(Probe(true)) {
    run=true;playing=true;
    try {worker=std::thread(&cAvDecoder::Action,this);ok=true;}
    catch(...) {Clean();}
  }
  Unlock();return ok;
}
bool cAvDecoder::Stop(){Lock();Clean();Unlock();return true;}
void cAvDecoder::Action() {
  std::unique_lock<std::mutex> guard(bufferMutex);
  while(run) {
    changed.wait(guard,[this]{return !run || !ready;});
    if(!run) break;
    reading=true;guard.unlock();
    const int n=reader->Read(buffer,1152);
    guard.lock();reading=false;count=n;ready=true;changed.notify_all();
  }
}
struct Decode *cAvDecoder::Done(eDecodeStatus status) {
  result.status=status;result.pcm=&pcm;
  result.index=info.SampleFreq>0?static_cast<int>(std::min<int64_t>(index*1000/info.SampleFreq,INT_MAX)):0;
  Unlock();return &result;
}
struct Decode *cAvDecoder::Decode() {
  Lock();
  if(!playing) return Done(dsError);
  std::unique_lock<std::mutex> guard(bufferMutex);
  if(!changed.wait_for(guard,std::chrono::milliseconds(20),[this]{return ready || !run;}))
    return Done(dsSoftError);
  if(!run || count<0) return Done(dsError);
  if(count==0) return Done(dsEof);
  pcm.samplerate=info.SampleFreq;pcm.channels=info.Channels;pcm.length=count;
  for(int i=0;i<count;++i)
    for(int ch=0;ch<info.Channels;++ch)
      pcm.samples[ch][i]=buffer[i*info.Channels+ch]>>(31-MAD_F_FRACBITS);
  index+=count;ready=false;changed.notify_all();
  return Done(dsPlay);
}
bool cAvDecoder::Skip(int seconds,float bsecs) {
  Lock();
  bool ok=false;
  if(playing && reader) {
    std::unique_lock<std::mutex> guard(bufferMutex);
    if(changed.wait_for(guard,std::chrono::milliseconds(100),[this]{return !reading;})) {
      const auto delta=static_cast<int64_t>((static_cast<double>(seconds)-bsecs)*info.SampleFreq);
      const int64_t target=std::max<int64_t>(0,index+delta);
      std::unique_ptr<mp3audio::LocalAvFile> candidate(new mp3audio::LocalAvFile);
      // The worker is quiescent and cannot consume the old handle until
      // this lock is released. Preserve its pending block on failure.
      if(candidate->Open(filename) && candidate->Seek(target)) {
        reader.swap(candidate);index=target;ready=false;changed.notify_all();ok=true;
      }
    }
  }
  Unlock();return ok;
}
#endif
