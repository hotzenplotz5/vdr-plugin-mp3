// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_BRAINZ_H
#define VDR_MP3_MUSIC_BRAINZ_H

#include "music-album-match.h"
#include "music-release-metadata.h"
#include "music-online-cover.h"
#include <json-c/json.h>
#include <memory>

namespace mp3library {
constexpr std::size_t MaxBrainzResponse=2*1024*1024;
constexpr int BrainzSearchLimit=20;
enum class BrainzStatus { Found, Disabled, Cancelled, Busy, Missing, Retry, Invalid };
struct BrainzRelease {
  AlbumMatchData album;
  std::string releaseGroupMbid, date, country;
  ReleaseMetadata metadata;
};
struct BrainzSearchResult {
  std::vector<BrainzRelease> releases;
  bool complete=false;
};
inline std::string BrainzEncode(const std::string &s) {
  static const char hex[]="0123456789ABCDEF";
  std::string out;
  for(unsigned char ch:s) {
    if((ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||(ch>='0'&&ch<='9')||
       ch=='-'||ch=='_'||ch=='.'||ch=='~') out+=static_cast<char>(ch);
    else { out+='%'; out+=hex[ch>>4]; out+=hex[ch&15]; }
  }
  return out;
}
inline std::string BrainzPhrase(const std::string &s) {
  if(s.empty() || s.size()>512 || AlbumMatchFold(s).empty()) return "";
  std::string phrase="\"";
  for(unsigned char ch:s) {
    if(ch<32 || ch==127) return "";
    if(ch=='\\' || ch=='"') phrase+='\\';
    phrase+=static_cast<char>(ch);
  }
  return phrase+"\"";
}
inline std::string BrainzSearchUrl(const AlbumMatchData &local) {
  const auto title=BrainzPhrase(local.title), artist=BrainzPhrase(local.albumArtist);
  if(title.empty() || artist.empty()) return "";
  return "https://musicbrainz.org/ws/2/release/?fmt=json&limit=20&query="+
    BrainzEncode("release:"+title+" AND artist:"+artist);
}
inline std::string BrainzLookupUrl(const std::string &mbid) {
  const auto id=NormalizeReleaseMbid(mbid);
  return id.empty()?"":"https://musicbrainz.org/ws/2/release/"+id+
    "?fmt=json&inc=recordings%2Bartist-credits%2Brelease-groups%2Blabels";
}
inline json_object *BrainzField(json_object *object,const char *key) {
  json_object *v=nullptr;
  return object && json_object_is_type(object,json_type_object) &&
    json_object_object_get_ex(object,key,&v)?v:nullptr;
}
inline std::string BrainzText(json_object *object,const char *key) {
  auto *v=BrainzField(object,key);
  if(!v || !json_object_is_type(v,json_type_string)) return "";
  const auto len=json_object_get_string_len(v);
  if(len<=0 || len>4096) return "";
  std::string s(json_object_get_string(v),static_cast<std::size_t>(len));
  return s.find('\0')==std::string::npos?s:"";
}
inline int BrainzInt(json_object *object,const char *key,int max) {
  auto *v=BrainzField(object,key);
  if(!v || !json_object_is_type(v,json_type_int)) return 0;
  const auto n=json_object_get_int64(v);
  return n>0 && n<=max?static_cast<int>(n):0;
}
inline std::string BrainzCredit(json_object *object) {
  auto *credit=BrainzField(object,"artist-credit");
  if(!credit || !json_object_is_type(credit,json_type_array)) return "";
  const auto n=json_object_array_length(credit);
  if(n==0 || n>64) return "";
  std::string s;
  for(std::size_t i=0;i<n;++i) {
    auto *a=json_object_array_get_idx(credit,i);
    auto name=BrainzText(a,"name");
    if(name.empty()) name=BrainzText(BrainzField(a,"artist"),"name");
    if(name.empty()) return "";
    s+=name+BrainzText(a,"joinphrase");
    if(s.size()>4096) return "";
  }
  return s;
}
// Optional lists remain bounded; no user ratings, tags or annotations.
inline std::string BrainzArtistIds(json_object *object) {
  auto *credit=BrainzField(object,"artist-credit");
  if(!credit||!json_object_is_type(credit,json_type_array))return "";
  const auto n=json_object_array_length(credit);
  if(n>64)return "";
  std::string result;
  std::set<std::string> seen;
  for(std::size_t i=0;i<n;++i){
    const auto id=NormalizeReleaseMbid(BrainzText(BrainzField(json_object_array_get_idx(credit,i),"artist"),"id"));
    if(id.empty()||!seen.insert(id).second)continue;
    if(!result.empty())result+=",";
    result+=id;
  }
  return result;
}
inline std::string BrainzLabels(json_object *object) {
  auto *labels=BrainzField(object,"label-info");
  if(!labels||!json_object_is_type(labels,json_type_array))return "";
  const auto n=json_object_array_length(labels);
  if(n>64)return "";
  std::string result;
  std::set<std::string> seen;
  for(std::size_t i=0;i<n;++i){
    const auto name=BrainzText(BrainzField(json_object_array_get_idx(labels,i),"label"),"name");
    if(name.empty()||!seen.insert(name).second)continue;
    if(!result.empty())result+="; ";
    result+=name;
    if(result.size()>4096)return "";
  }
  return result;
}
inline int BrainzYear(const std::string &date) {
  if(date.size()<4 || (date.size()>4 && date[4]!='-')) return 0;
  int y=0;
  for(std::size_t i=0;i<4;++i) {
    if(date[i]<'0'||date[i]>'9') return 0;
    y=y*10+date[i]-'0';
  }
  return y;
}
using BrainzJson=std::unique_ptr<json_object,decltype(&json_object_put)>;
inline BrainzJson BrainzParse(const std::string &body) {
  BrainzJson root(nullptr,&json_object_put);
  if(body.empty() || body.size()>MaxBrainzResponse) return root;
  std::unique_ptr<json_tokener,decltype(&json_tokener_free)> tok(json_tokener_new_ex(32),&json_tokener_free);
  if(!tok) return root;
  json_tokener_set_flags(tok.get(),JSON_TOKENER_STRICT|JSON_TOKENER_VALIDATE_UTF8);
  root.reset(json_tokener_parse_ex(tok.get(),body.data(),static_cast<int>(body.size())));
  if(json_tokener_get_error(tok.get())!=json_tokener_success ||
     !root || !json_object_is_type(root.get(),json_type_object)) root.reset();
  return root;
}
inline bool BrainzReadRelease(json_object *o,bool full,BrainzRelease &out) {
  BrainzRelease r;
  auto &a=r.album;
  a.releaseMbid=NormalizeReleaseMbid(BrainzText(o,"id"));
  a.title=BrainzText(o,"title"); a.albumArtist=BrainzCredit(o);
  if(a.releaseMbid.empty() || a.title.empty() || a.albumArtist.empty()) return false;
  r.releaseGroupMbid=NormalizeReleaseMbid(BrainzText(BrainzField(o,"release-group"),"id"));
  r.date=BrainzText(o,"date"); r.country=BrainzText(o,"country");
  a.year=BrainzYear(r.date);
  a.trackCount=BrainzInt(o,"track-count",4096);
  a.discCount=BrainzInt(o,"medium-count",4096);
  if(full) {
    auto *media=BrainzField(o,"media");
    if(!media || !json_object_is_type(media,json_type_array)) return false;
    const auto n=json_object_array_length(media);
    if(n==0 || n>4096) return false;
    a.discCount=static_cast<int>(n);
    a.trackCount=0;
    for(std::size_t i=0;i<n;++i) {
      auto *m=json_object_array_get_idx(media,i);
      const int disc=BrainzInt(m,"position",4096), count=BrainzInt(m,"track-count",4096);
      auto *tracks=BrainzField(m,"tracks");
      if(!disc || !count || !tracks || !json_object_is_type(tracks,json_type_array) ||
         json_object_array_length(tracks)!=static_cast<std::size_t>(count) || count>4096-a.trackCount) return false;
      a.trackCount+=count;
      for(int j=0;j<count;++j) {
        auto *t=json_object_array_get_idx(tracks,static_cast<std::size_t>(j));
        AlbumMatchTrack track;
        track.disc=disc; track.number=BrainzInt(t,"position",4096);
        track.title=BrainzText(t,"title"); track.artist=BrainzCredit(t);
        track.durationMs=BrainzInt(t,"length",86400000);
        if(!track.number || track.title.empty()) return false;
        a.tracks.push_back(std::move(track));
      }
    }
    AlbumTrackMap positions;
    if(!AlbumMatchLayout(a,positions)) return false;
  }
  auto &m=r.metadata;
  m.releaseMbid=a.releaseMbid;m.releaseGroupMbid=r.releaseGroupMbid;
  m.title=a.title;m.artist=a.albumArtist;m.releaseDate=r.date;m.country=r.country;
  auto *group=BrainzField(o,"release-group");
  m.firstReleaseDate=BrainzText(group,"first-release-date");
  m.primaryType=BrainzText(group,"primary-type");
  m.labels=BrainzLabels(o);m.artistMbids=BrainzArtistIds(o);
  m.discCount=a.discCount;m.trackCount=a.trackCount;
  out=std::move(r);
  return true;
}
inline bool BrainzParseSearch(const std::string &body,BrainzSearchResult &out) {
  out=BrainzSearchResult();
  auto root=BrainzParse(body);
  if(!root) return false;
  auto *count=BrainzField(root.get(),"count"), *offset=BrainzField(root.get(),"offset");
  auto *releases=BrainzField(root.get(),"releases");
  if(!count || !json_object_is_type(count,json_type_int) || !offset ||
     !json_object_is_type(offset,json_type_int) || json_object_get_int64(offset)!=0 ||
     !releases || !json_object_is_type(releases,json_type_array)) return false;
  const auto total=json_object_get_int64(count);
  const auto n=json_object_array_length(releases);
  if(total<0 || n>BrainzSearchLimit || static_cast<std::uint64_t>(total)<n) return false;
  BrainzSearchResult result;
  result.complete=static_cast<std::uint64_t>(total)==n;
  std::set<std::string> seen;
  for(std::size_t i=0;i<n;++i) {
    BrainzRelease r;
    if(!BrainzReadRelease(json_object_array_get_idx(releases,i),false,r) ||
       !seen.insert(r.album.releaseMbid).second) return false;
    result.releases.push_back(std::move(r));
  }
  out=std::move(result);
  return true;
}
inline bool BrainzParseLookup(const std::string &body,const std::string &expected,BrainzRelease &out) {
  out=BrainzRelease();
  auto root=BrainzParse(body);
  BrainzRelease r;
  if(!root || !BrainzReadRelease(root.get(),true,r) ||
     r.album.releaseMbid!=NormalizeReleaseMbid(expected)) return false;
  out=std::move(r);
  return true;
}
inline BrainzStatus BrainzHttpResult(long code) {
  if(code==200) return BrainzStatus::Found;
  if(code==404) return BrainzStatus::Missing;
  return BrainzStatus::Retry;
}
// Standalone worker-only component. No automatic retries or redirects.
// The existing process-wide rate slot is shared with Cover Art Archive.
class BrainzHttps {
  struct Handle {
    CURL *p=curl_easy_init();
    ~Handle(){if(p) curl_easy_cleanup(p);}
  };
  struct Transfer {
    std::string body;
    const OnlineCancel &cancel;
    explicit Transfer(const OnlineCancel &c):cancel(c){}
    static size_t Write(char *data,size_t size,size_t count,void *arg) noexcept {
      auto &t=*static_cast<Transfer *>(arg);
      if(OnlineCancelled(t.cancel) || (size && count>MaxBrainzResponse/size)) return 0;
      const auto bytes=size*count;
      if(bytes>MaxBrainzResponse-t.body.size()) return 0;
      try { t.body.append(data,bytes); } catch(...) { return 0; }
      return bytes;
    }
    static int Progress(void *arg,curl_off_t,curl_off_t,curl_off_t,curl_off_t) noexcept {
      return OnlineCancelled(static_cast<Transfer *>(arg)->cancel)?1:0;
    }
  };
  static BrainzStatus Fetch(bool enabled,const std::string &url,std::string &body,const OnlineCancel &cancel) {
    body.clear();
    if(!enabled) return BrainzStatus::Disabled;
    if(OnlineCancelled(cancel)) return BrainzStatus::Cancelled;
    if(url.empty()) return BrainzStatus::Invalid;
    static const bool initialized=curl_global_init(CURL_GLOBAL_DEFAULT)==CURLE_OK;
    if(!initialized) return BrainzStatus::Retry;
    CoverRateSlot slot;
    if(!slot.Admit()) return BrainzStatus::Busy;
    Handle handle;
    if(!handle.p) return BrainzStatus::Retry;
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
       curl_easy_setopt(p,CURLOPT_MAXFILESIZE_LARGE,static_cast<curl_off_t>(MaxBrainzResponse))!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_WRITEFUNCTION,&Transfer::Write)!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_WRITEDATA,&transfer)!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_NOPROGRESS,0L)!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_XFERINFOFUNCTION,&Transfer::Progress)!=CURLE_OK ||
       curl_easy_setopt(p,CURLOPT_XFERINFODATA,&transfer)!=CURLE_OK) return BrainzStatus::Retry;
    const auto status=curl_easy_perform(p);
    if(OnlineCancelled(cancel)) return BrainzStatus::Cancelled;
    if(status!=CURLE_OK) return BrainzStatus::Retry;
    long code=0;
    if(curl_easy_getinfo(p,CURLINFO_RESPONSE_CODE,&code)!=CURLE_OK) return BrainzStatus::Retry;
    if(code==429 || code==503) slot.Backoff();
    const auto result=BrainzHttpResult(code);
    if(result==BrainzStatus::Found) body=std::move(transfer.body);
    return result;
  }
public:
  static BrainzStatus Search(bool enabled,const AlbumMatchData &local,BrainzSearchResult &out,const OnlineCancel &cancel={}) {
    out=BrainzSearchResult();
    if(!enabled) return BrainzStatus::Disabled;
    std::string body;
    const auto status=Fetch(enabled,BrainzSearchUrl(local),body,cancel);
    if(status!=BrainzStatus::Found) return status;
    return BrainzParseSearch(body,out)?BrainzStatus::Found:BrainzStatus::Invalid;
  }
  static BrainzStatus Lookup(bool enabled,const std::string &id,BrainzRelease &out,const OnlineCancel &cancel={}) {
    out=BrainzRelease();
    if(!enabled) return BrainzStatus::Disabled;
    std::string body;
    const auto status=Fetch(enabled,BrainzLookupUrl(id),body,cancel);
    if(status!=BrainzStatus::Found) return status;
    return BrainzParseLookup(body,id,out)?BrainzStatus::Found:BrainzStatus::Invalid;
  }
};
}
#endif
