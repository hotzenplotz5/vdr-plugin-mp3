// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_ONLINE_COVER_H
#define VDR_MP3_MUSIC_ONLINE_COVER_H
#include "music-online-cache.h"
#include <curl/curl.h>
#include <chrono>
#include <functional>
#include <mutex>

namespace mp3library {
using OnlineCancel=std::function<bool()>;
inline bool OnlineCancelled(const OnlineCancel &cancel) noexcept {
  try { return cancel && cancel(); } catch(...) { return true; }
}
inline bool CoverProviderUrl(const std::string &url) {
  CURLU *parsed=curl_url();
  if(!parsed) return false;
  bool ok=curl_url_set(parsed,CURLUPART_URL,url.c_str(),0)==CURLUE_OK;
  auto part=[&](CURLUPart p) {
    char *raw=nullptr;
    std::string result;
    if(curl_url_get(parsed,p,&raw,0)==CURLUE_OK && raw) result=raw;
    curl_free(raw);
    return result;
  };
  if(ok) {
    const auto host=part(CURLUPART_HOST),port=part(CURLUPART_PORT);
    const std::string suffix=".archive.org";
    ok=part(CURLUPART_SCHEME)=="https" && (port.empty() || port=="443") &&
       part(CURLUPART_USER).empty() && part(CURLUPART_PASSWORD).empty() &&
       (host=="coverartarchive.org" || host=="archive.org" ||
        (host.size()>suffix.size() && host.compare(host.size()-suffix.size(),suffix.size(),suffix)==0));
  }
  curl_url_cleanup(parsed);
  return ok;
}
inline OnlineCoverStatus CoverHttpResult(long code,const std::vector<unsigned char> &body,Artwork &out) {
  out=Artwork();
  if(code==404) return OnlineCoverStatus::NotFound;
  if(code==200 && StoreArtwork(out,ArtworkOrigin::OnlineCover,body.data(),body.size())) return OnlineCoverStatus::Found;
  return OnlineCoverStatus::Retry; // 429/503, invalid image, other failures are not negative cache entries
}

// One process-wide initial request slot shared by all instances. Never hold
// up an OSD or audio thread; even the worker does not wait for another caller.
class CoverRateSlot {
  using Clock=std::chrono::steady_clock;
  struct Shared {
    std::mutex mutex;
    Clock::time_point next=Clock::time_point::min();
  };
  static Shared &State(){static Shared s; return s;}
  std::unique_lock<std::mutex> guard;
public:
  CoverRateSlot():guard(State().mutex,std::try_to_lock) {}
  bool Admit() {
    if(!guard.owns_lock()) return false;
    const auto now=Clock::now();
    if(now<State().next) return false;
    State().next=now+std::chrono::seconds(1);
    return true;
  }
  void Backoff() {
    if(guard.owns_lock()) State().next=Clock::now()+std::chrono::seconds(60);
  }
};

// Worker-only HTTPS transport. No arbitrary URLs, authentication, cookies,
// ambient proxy or netrc credentials. Redirects are checked BEFORE requests.
// A separate cache/worker policy decides when to invoke this transport.
class CoverHttps {
  struct Transfer {
    std::vector<unsigned char> body;
    const OnlineCancel &cancel;
    explicit Transfer(const OnlineCancel &c):cancel(c){}
    static size_t Write(char *data,size_t size,size_t count,void *arg) noexcept {
      auto &t=*static_cast<Transfer *>(arg);
      if(OnlineCancelled(t.cancel) || (size && count>MaxArtworkBytes/size)) return 0;
      const auto bytes=size*count;
      if(bytes>MaxArtworkBytes-t.body.size()) return 0;
      try {
        auto *first=reinterpret_cast<unsigned char *>(data);
        t.body.insert(t.body.end(),first,first+bytes);
      } catch(...) { return 0; }
      return bytes;
    }
    static int Progress(void *arg,curl_off_t,curl_off_t,curl_off_t,curl_off_t) noexcept {
      return OnlineCancelled(static_cast<Transfer *>(arg)->cancel)?1:0;
    }
  };
  struct Handle {
    CURL *p=curl_easy_init();
    ~Handle(){if(p) curl_easy_cleanup(p);}
  };
public:
  static OnlineCoverStatus Fetch(const std::string &mbid,Artwork &out,const OnlineCancel &cancel={}) {
    out=Artwork();
    if(OnlineCancelled(cancel)) return OnlineCoverStatus::Cancelled;
    std::string url=ReleaseFrontCoverUrl(mbid);
    if(url.empty()) return OnlineCoverStatus::Retry;
    // libcurl global init must be explicit for multithreaded consumers.
    // Process-lifetime initialization; do not tear down another plugin's curl.
    static const bool initialized=curl_global_init(CURL_GLOBAL_DEFAULT)==CURLE_OK;
    if(!initialized) return OnlineCoverStatus::Retry;
    CoverRateSlot slot;
    if(!slot.Admit()) return OnlineCoverStatus::Retry;
    using Clock=std::chrono::steady_clock;
    const auto deadline=Clock::now()+std::chrono::seconds(8);
    for(unsigned redirect=0;redirect<=3;++redirect) {
      if(OnlineCancelled(cancel)) return OnlineCoverStatus::Cancelled;
      if(!CoverProviderUrl(url)) return OnlineCoverStatus::Retry;
      const auto left=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-Clock::now()).count();
      if(left<=0) return OnlineCoverStatus::Retry;
      Handle handle;
      if(!handle.p) return OnlineCoverStatus::Retry;
      Transfer transfer(cancel);
      CURL *p=handle.p;
      if(curl_easy_setopt(p,CURLOPT_URL,url.c_str())!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_PROTOCOLS_STR,"https")!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_REDIR_PROTOCOLS_STR,"https")!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_FOLLOWLOCATION,0L)!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_SSL_VERIFYPEER,1L)!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_SSL_VERIFYHOST,2L)!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_NOSIGNAL,1L)!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_PROXY,"")!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_NETRC,static_cast<long>(CURL_NETRC_IGNORED))!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_USERAGENT,"VDR-MP3/0.10.5 (https://github.com/hotzenplotz5/vdr-plugin-mp3)")!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_CONNECTTIMEOUT_MS,std::min<long>(2000,static_cast<long>(left)))!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_TIMEOUT_MS,static_cast<long>(left))!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_MAXFILESIZE_LARGE,static_cast<curl_off_t>(MaxArtworkBytes))!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_WRITEFUNCTION,&Transfer::Write)!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_WRITEDATA,&transfer)!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_NOPROGRESS,0L)!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_XFERINFOFUNCTION,&Transfer::Progress)!=CURLE_OK ||
         curl_easy_setopt(p,CURLOPT_XFERINFODATA,&transfer)!=CURLE_OK) return OnlineCoverStatus::Retry;
      const auto status=curl_easy_perform(p);
      if(OnlineCancelled(cancel)) return OnlineCoverStatus::Cancelled;
      if(status!=CURLE_OK) return OnlineCoverStatus::Retry;
      long code=0;
      if(curl_easy_getinfo(p,CURLINFO_RESPONSE_CODE,&code)!=CURLE_OK) return OnlineCoverStatus::Retry;
      if(code==429 || code==503) slot.Backoff();
      if(code==301 || code==302 || code==303 || code==307 || code==308) {
        char *target=nullptr;
        if(curl_easy_getinfo(p,CURLINFO_REDIRECT_URL,&target)!=CURLE_OK || !target) return OnlineCoverStatus::Retry;
        url=target;
      } else return CoverHttpResult(code,transfer.body,out);
    }
    return OnlineCoverStatus::Retry;
  }
};

using CoverFetch=std::function<OnlineCoverStatus(const std::string&,Artwork&,const OnlineCancel&)>;
// Composable worker-only policy, injectable for offline tests. Disabled
// means no cache lookup or network traffic. Only confirmed 404s are cached.
inline OnlineCoverStatus ResolveOnlineCover(bool enabled,OnlineCoverCache &cache,const std::string &mbid,
  Artwork &out,std::int64_t now,const CoverFetch &fetch,const OnlineCancel &cancel={}) {
  out=Artwork();
  if(OnlineCancelled(cancel)) return OnlineCoverStatus::Cancelled;
  const auto id=NormalizeReleaseMbid(mbid);
  if(!enabled || id.empty()) return OnlineCoverStatus::Miss;
  const auto cached=cache.Get(id,out,now);
  if(OnlineCancelled(cancel)) {out=Artwork(); return OnlineCoverStatus::Cancelled;}
  if(cached!=OnlineCoverStatus::Miss) return cached;
  if(!fetch) return OnlineCoverStatus::Retry;
  auto result=fetch(id,out,cancel);
  if(OnlineCancelled(cancel)) result=OnlineCoverStatus::Cancelled;
  if(result==OnlineCoverStatus::Found && (out.bytes.empty() || out.bytes.size()>MaxArtworkBytes || !ArtworkMime(out.bytes.data(),out.bytes.size()))) result=OnlineCoverStatus::Retry;
  if(result!=OnlineCoverStatus::Found) out=Artwork();
  if(result==OnlineCoverStatus::Found || result==OnlineCoverStatus::NotFound) cache.Put(id,result,out,now);
  return result;
}
}
#endif
