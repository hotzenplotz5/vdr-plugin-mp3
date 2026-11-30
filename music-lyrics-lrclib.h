// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_LYRICS_LRCLIB_H
#define VDR_MP3_MUSIC_LYRICS_LRCLIB_H
#include "music-lyrics.h"
#include <json-c/json.h>
#include <cmath>
#include <memory>

namespace mp3lyrics {
// Pure provider contract: no network or disk operation here. Only the
// separately authorized worker may transmit the four signature fields.
struct Signature {
  std::string title,artist,album;
  int durationMs=0;
};
constexpr std::size_t MaxProviderBody=2*1024*1024;
inline bool SignatureField(const std::string &s) {
  return s.size()<=512 && Utf8(s) && HasText(s) &&
    s.find_first_of("\r\n\t")==std::string::npos;
}
inline bool ValidSignature(const Signature &s) {
  return SignatureField(s.title) && SignatureField(s.artist) &&
    SignatureField(s.album) && s.durationMs>=1000 && s.durationMs<=3600000;
}
// Strict conservative comparison: preserve punctuation/version qualifiers,
// Unicode and accents. Do not equate remixes, live or karaoke editions.
inline std::string SignatureFold(const std::string &s) {
  std::string out;
  bool space=false;
  for(unsigned char c:s) {
    if(c==' ') {space=!out.empty();continue;}
    if(space) {out+=' ';space=false;}
    out+=static_cast<char>(c>='A'&&c<='Z'?c-'A'+'a':c);
  }
  return out;
}
inline std::string UrlField(const std::string &s) {
  static const char hex[]="0123456789ABCDEF";
  std::string result;
  for(unsigned char c:s) {
    if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||
       c=='-'||c=='_'||c=='.'||c=='~')result+=static_cast<char>(c);
    else {result+='%';result+=hex[c>>4];result+=hex[c&15];}
  }
  return result;
}
inline std::string SignatureUrl(const Signature &s) {
  if(!ValidSignature(s))return {};
  return "https://lrclib.net/api/get?track_name="+UrlField(s.title)+
    "&artist_name="+UrlField(s.artist)+"&album_name="+UrlField(s.album)+
    "&duration="+std::to_string((s.durationMs+500)/1000);
}
enum class ProviderStatus { Found, Missing, Mismatch, Invalid, Retry, Disabled, Cancelled, Busy };
struct ProviderResult {
  ProviderStatus status=ProviderStatus::Invalid;
  std::int64_t id=0;
  Lyrics lyrics;
};
inline json_object *Member(json_object *obj,const char *name) {
  json_object *value=nullptr;
  return obj && json_object_object_get_ex(obj,name,&value)?value:nullptr;
}
inline bool StringMember(json_object *obj,const char *name,std::string &out,std::size_t limit) {
  auto *value=Member(obj,name);
  if(!value || !json_object_is_type(value,json_type_string))return false;
  const auto size=static_cast<std::size_t>(json_object_get_string_len(value));
  if(size>limit)return false;
  out.assign(json_object_get_string(value),size);
  return Utf8(out);
}
inline ProviderResult ParseProvider(long http,const Signature &local,const std::string &body,bool preferTimed=true) {
  ProviderResult result;
  if(!ValidSignature(local))return result;
  if(http!=200 && http!=404){result.status=ProviderStatus::Retry;return result;}
  if(body.empty()||body.size()>MaxProviderBody)return result;
  std::unique_ptr<json_tokener,decltype(&json_tokener_free)> tok(json_tokener_new_ex(16),json_tokener_free);
  if(!tok)return result;
  json_tokener_set_flags(tok.get(),JSON_TOKENER_STRICT);
  std::unique_ptr<json_object,decltype(&json_object_put)> obj(
    json_tokener_parse_ex(tok.get(),body.data(),static_cast<int>(body.size())),json_object_put);
  if(!obj || json_tokener_get_error(tok.get())!=json_tokener_success ||
     !json_object_is_type(obj.get(),json_type_object))return result;
  // Do not accept trailing non-whitespace content.
  if(body.find_first_not_of(" \t\r\n",json_tokener_get_parse_end(tok.get()))!=std::string::npos)return result;
  auto *root=obj.get();
  if(http==404) {
    std::string name;
    auto *code=Member(root,"statusCode");
    if(code && json_object_is_type(code,json_type_int) && json_object_get_int64(code)==404 &&
       StringMember(root,"name",name,64) && name=="TrackNotFound")result.status=ProviderStatus::Missing;
    return result;
  }
  std::string title,artist,album;
  auto *id=Member(root,"id"),*duration=Member(root,"duration"),*instrumental=Member(root,"instrumental");
  if(!id || !json_object_is_type(id,json_type_int) || json_object_get_int64(id)<=0 ||
     !duration || (!json_object_is_type(duration,json_type_int)&&!json_object_is_type(duration,json_type_double)) ||
     !instrumental || !json_object_is_type(instrumental,json_type_boolean) ||
     !StringMember(root,"trackName",title,512) || !StringMember(root,"artistName",artist,512) ||
     !StringMember(root,"albumName",album,512))return result;
  const double seconds=json_object_get_double(duration);
  if(!std::isfinite(seconds)||seconds<1||seconds>3600)return result;
  if(SignatureFold(local.title)!=SignatureFold(title) || SignatureFold(local.artist)!=SignatureFold(artist) ||
     SignatureFold(local.album)!=SignatureFold(album) ||
     std::abs(seconds*1000-local.durationMs)>2000) {
    result.status=ProviderStatus::Mismatch;return result;
  }
  std::string synced,plain;
  const bool haveSync=StringMember(root,"syncedLyrics",synced,MaxBytes);
  const bool havePlain=StringMember(root,"plainLyrics",plain,MaxBytes);
  if(json_object_get_boolean(instrumental)) {
    if((haveSync&&HasText(synced))||(havePlain&&HasText(plain)))return result;
    result.lyrics=Instrumental();
  } else {
    auto timed=haveSync?Parse(synced,true):Lyrics();
    if(timed.kind==Kind::Timed && !timed.lines.empty() &&
       timed.lines.back().ms>local.durationMs+2000)timed=Invalid();
    auto text=havePlain?Parse(plain,false):Lyrics();
    if(timed.kind==Kind::Timed && (preferTimed||text.kind!=Kind::Plain))result.lyrics=std::move(timed);
    else if(text.kind==Kind::Plain)result.lyrics=std::move(text);
    else return result;
  }
  result.id=json_object_get_int64(id);
  result.status=ProviderStatus::Found;
  return result;
}
}
#endif
