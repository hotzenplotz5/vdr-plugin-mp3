// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_LYRICS_ONLINE_H
#define VDR_MP3_MUSIC_LYRICS_ONLINE_H
#include "music-lyrics-lrclib.h"
#include <curl/curl.h>
#include <chrono>
#include <functional>
#include <list>
#include <mutex>
#include <random>

namespace mp3lyrics {
using OnlineCancel=std::function<bool()>;
inline bool OnlineStopped(const OnlineCancel &cancel) noexcept {
  try {return cancel && cancel();}catch(...){return true;}
}
inline ProviderResult OnlineStatus(ProviderStatus status) {
  ProviderResult out;out.status=status;return out;
}
// One process-wide LRCLIB slot; no sleeps, background retries or concurrency.
// A subsequent explicit request may proceed only after the cooldown.
class LyricsRateSlot {
  using Clock=std::chrono::steady_clock;
  struct Shared {
    std::mutex mutex;
    Clock::time_point next=Clock::time_point::min();
    std::minstd_rand random{static_cast<unsigned>(Clock::now().time_since_epoch().count())};
  };
  static Shared &State(){static Shared s;return s;}
  std::unique_lock<std::mutex> guard;
public:
  LyricsRateSlot():guard(State().mutex,std::try_to_lock){}
  bool Admit(){return guard.owns_lock() && Clock::now()>=State().next;}
  void Finish(curl_off_t retry=0,bool throttled=false) {
    if(!guard.owns_lock())return;
    if(!throttled){State().next=Clock::now()+std::chrono::seconds(1);return;}
    // Honor Retry-After with positive jitter. A nonsensically huge value
    // disables requests for this process rather than wrapping the clock.
    if(retry>365LL*24*60*60){State().next=Clock::time_point::max();return;}
    const auto seconds=std::max<curl_off_t>(1,retry>0?retry:60);
    const auto jitter=std::uniform_int_distribution<long long>(0,seconds*300)(State().random);
    State().next=Clock::now()+std::chrono::seconds(seconds)+std::chrono::milliseconds(jitter);
  }
};
inline bool JsonContentType(const std::string &value) {
  auto mime=value.substr(0,value.find(';'));
  while(!mime.empty() && (mime.back()==' ' || mime.back()=='\t'))mime.pop_back();
  for(char &c:mime)if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');
  return mime=="application/json";
}
class LyricsHttps {
  struct Handle {
    CURL *p=curl_easy_init();
    ~Handle(){if(p)curl_easy_cleanup(p);}
  };
  struct Transfer {
    std::string body;
    const OnlineCancel &cancel;
    explicit Transfer(const OnlineCancel &c):cancel(c){}
    static size_t Write(char *data,size_t size,size_t count,void *arg) noexcept {
      auto &t=*static_cast<Transfer*>(arg);
      if(OnlineStopped(t.cancel)||(size && count>MaxProviderBody/size))return 0;
      const auto bytes=size*count;
      if(bytes>MaxProviderBody-t.body.size())return 0;
      try{t.body.append(data,bytes);}catch(...){return 0;}
      return bytes;
    }
    static int Progress(void *arg,curl_off_t,curl_off_t,curl_off_t,curl_off_t) noexcept {
      return OnlineStopped(static_cast<Transfer*>(arg)->cancel)?1:0;
    }
  };
public:
  // Only a fixed provider URL built from validated fields, never caller URLs.
  static ProviderResult Fetch(bool enabled,const Signature &sig,bool preferTimed,const OnlineCancel &cancel={}) {
    if(!enabled)return OnlineStatus(ProviderStatus::Disabled);
    if(OnlineStopped(cancel))return OnlineStatus(ProviderStatus::Cancelled);
    const auto url=SignatureUrl(sig);
    if(url.empty())return OnlineStatus(ProviderStatus::Invalid);
    static const bool initialized=curl_global_init(CURL_GLOBAL_DEFAULT)==CURLE_OK;
    if(!initialized)return OnlineStatus(ProviderStatus::Retry);
    LyricsRateSlot slot;
    if(!slot.Admit())return OnlineStatus(ProviderStatus::Busy);
    Handle handle;
    if(!handle.p)return OnlineStatus(ProviderStatus::Retry);
    Transfer transfer(cancel);
    CURL *p=handle.p;
    if(curl_easy_setopt(p,CURLOPT_URL,url.c_str())!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_PROTOCOLS_STR,"https")!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_FOLLOWLOCATION,0L)!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_SSL_VERIFYPEER,1L)!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_SSL_VERIFYHOST,2L)!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_NOSIGNAL,1L)!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_PROXY,"")!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_NETRC,static_cast<long>(CURL_NETRC_IGNORED))!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_USERAGENT,"VDR-MP3/0.10.5 (https://github.com/hotzenplotz5/vdr-plugin-mp3)")!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_CONNECTTIMEOUT_MS,2000L)!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_TIMEOUT_MS,8000L)!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_MAXFILESIZE_LARGE,static_cast<curl_off_t>(MaxProviderBody))!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_WRITEFUNCTION,&Transfer::Write)!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_WRITEDATA,&transfer)!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_NOPROGRESS,0L)!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_XFERINFOFUNCTION,&Transfer::Progress)!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_XFERINFODATA,&transfer)!=CURLE_OK)return OnlineStatus(ProviderStatus::Retry);
    const auto status=curl_easy_perform(p);
    long code=0;
    curl_easy_getinfo(p,CURLINFO_RESPONSE_CODE,&code);
    curl_off_t retry=0;
    if(code==429 || code==503)curl_easy_getinfo(p,CURLINFO_RETRY_AFTER,&retry);
    slot.Finish(retry,code==429||code==503);
    if(OnlineStopped(cancel))return OnlineStatus(ProviderStatus::Cancelled);
    if(status!=CURLE_OK)return OnlineStatus(ProviderStatus::Retry);
    if(code!=200 && code!=404)return OnlineStatus(ProviderStatus::Retry);
    char *type=nullptr;
    if(curl_easy_getinfo(p,CURLINFO_CONTENT_TYPE,&type)!=CURLE_OK || !type || !JsonContentType(type))
      return OnlineStatus(ProviderStatus::Invalid);
    return ParseProvider(code,sig,transfer.body,preferTimed);
  }
};
using LyricsFetch=std::function<ProviderResult(bool,const Signature&,bool,const OnlineCancel&)>;
// Worker-owned, process-local cache. No filesystem, no database, no export.
// At most eight bounded results, positive 30 min, confirmed missing 5 min.
// Clear explicitly on disabling or session teardown. No locks across I/O.
class LyricsCache {
  using Clock=std::chrono::steady_clock;
  struct Entry {
    std::string key;
    ProviderResult result;
    Clock::time_point expires;
  };
  std::list<Entry> items;
public:
  static constexpr std::size_t MaxEntries=8;
  void Clear(){items.clear();}
  std::size_t Size() const{return items.size();}
  ProviderResult Resolve(bool enabled,const Signature &sig,bool preferTimed,const LyricsFetch &fetch=LyricsHttps::Fetch,
                         const OnlineCancel &cancel={},Clock::time_point now=Clock::now()) {
    if(!enabled){Clear();return OnlineStatus(ProviderStatus::Disabled);}
    if(OnlineStopped(cancel))return OnlineStatus(ProviderStatus::Cancelled);
    if(!ValidSignature(sig))return OnlineStatus(ProviderStatus::Invalid);
    const auto key=SignatureUrl(sig)+"&local_ms="+std::to_string(sig.durationMs)+(preferTimed?"&timed=1":"&timed=0");
    for(auto i=items.begin();i!=items.end();) {
      if(i->expires<=now){i=items.erase(i);continue;}
      if(i->key==key){
        items.splice(items.begin(),items,i);
        return items.front().result;
      }
      ++i;
    }
    if(!fetch)return OnlineStatus(ProviderStatus::Retry);
    auto result=fetch(true,sig,preferTimed,cancel);
    if(OnlineStopped(cancel))return OnlineStatus(ProviderStatus::Cancelled);
    // Only validated provider results or an explicit TrackNotFound response.
    if(result.status==ProviderStatus::Found||result.status==ProviderStatus::Missing) {
      items.push_front({key,result,now+std::chrono::minutes(result.status==ProviderStatus::Found?30:5)});
      while(items.size()>MaxEntries)items.pop_back();
    }
    return result;
  }
};
}
#endif
