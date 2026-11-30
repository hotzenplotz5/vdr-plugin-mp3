// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_LYRICS_H
#define VDR_MP3_MUSIC_LYRICS_H
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include <utility>

namespace mp3lyrics {
constexpr std::size_t MaxBytes=256*1024, MaxLines=4096, MaxLineBytes=8192;
constexpr int MaxTimeMs=24*60*60*1000;

enum class Kind { Missing, Plain, Timed, Invalid, Instrumental };
struct Line {
  int ms;
  std::string text;
};
struct Lyrics {
  Kind kind=Kind::Missing;
  std::vector<Line> lines;
  // Index of the last due line; duplicate timestamps retain input order.
  // -1 before the first timestamp or when no timed lyrics are available.
  int Active(int positionMs) const {
    if(kind!=Kind::Timed || positionMs<0) return -1;
    auto i=std::upper_bound(lines.begin(),lines.end(),positionMs,
      [](int position,const Line &line){return position<line.ms;});
    return i==lines.begin()?-1:static_cast<int>(i-lines.begin()-1);
  }
};
inline Lyrics Invalid() { Lyrics result; result.kind=Kind::Invalid; return result; }

// Strict UTF-8: reject embedded NUL, overlong forms, surrogates, truncation
// and out-of-range scalars. No dependency on process locale or TagLib.
inline bool Utf8(const std::string &text) {
  for(std::size_t i=0;i<text.size();) {
    const unsigned char c=text[i++];
    if(c<0x80) { if(c==0 || (c<32 && c!=9 && c!=10 && c!=13)) return false; continue; }
    unsigned n=0, cp=0, minimum=0;
    if(c>=0xc2 && c<=0xdf) {n=1;cp=c&31;minimum=0x80;}
    else if(c>=0xe0 && c<=0xef) {n=2;cp=c&15;minimum=0x800;}
    else if(c>=0xf0 && c<=0xf4) {n=3;cp=c&7;minimum=0x10000;}
    else return false;
    if(n>text.size()-i) return false;
    while(n--) {
      const unsigned char d=text[i++];
      if((d&0xc0)!=0x80) return false;
      cp=(cp<<6)|(d&63);
    }
    if(cp<minimum || cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff)) return false;
  }
  return true;
}
inline bool Digits(const std::string &s,std::size_t first,std::size_t end,int &value,int limit) {
  if(first>=end || end>s.size()) return false;
  value=0;
  for(std::size_t i=first;i<end;++i) {
    if(s[i]<'0' || s[i]>'9') return false;
    const int d=s[i]-'0';
    if(value>(limit-d)/10 || (value==0 && d>limit)) return false;
    value=value*10+d;
    if(value>limit) return false;
  }
  return true;
}
inline bool Timestamp(const std::string &tag,int &ms) {
  const auto colon=tag.find(':');
  if(colon==std::string::npos) return false;
  const auto dot=tag.find('.',colon+1);
  const auto end=dot==std::string::npos?tag.size():dot;
  int min=0,sec=0,frac=0;
  if(end-colon!=3 || !Digits(tag,0,colon,min,1440) ||
     !Digits(tag,colon+1,end,sec,59)) return false;
  if(dot!=std::string::npos) {
    const auto n=tag.size()-dot-1;
    if(n<1 || n>3 || !Digits(tag,dot+1,tag.size(),frac,999)) return false;
    if(n==1) frac*=100;
    else if(n==2) frac*=10;
  }
  const int value=(min*60+sec)*1000+frac;
  if(value>MaxTimeMs) return false;
  ms=value;
  return true;
}
inline bool Offset(const std::string &tag,int &offset) {
  if(tag.compare(0,7,"offset:")!=0) return false;
  std::size_t start=7;
  bool negative=false;
  if(start<tag.size() && (tag[start]=='+' || tag[start]=='-')) negative=tag[start++]=='-';
  int value=0;
  if(!Digits(tag,start,tag.size(),value,MaxTimeMs)) return false;
  offset=negative?-value:value;
  return true;
}
inline bool Metadata(const std::string &tag) {
  const auto colon=tag.find(':');
  if(colon==std::string::npos) return false;
  const auto key=tag.substr(0,colon);
  return key=="ar" || key=="al" || key=="ti" || key=="au" || key=="by" ||
    key=="re" || key=="ve" || key=="length" || key=="la" || key=="id" ||
    key=="offset";
}
inline bool HasText(const std::string &s) {
  return s.find_first_not_of(" \t\r\n")!=std::string::npos;
}
inline Lyrics Parse(const std::string &input,bool lrc) {
  if(input.size()>MaxBytes || !Utf8(input)) return Invalid();
  Lyrics out;
  std::vector<Line> plain,timed;
  std::size_t start=input.compare(0,3,"\xef\xbb\xbf")==0?3:0;
  std::size_t count=0,timedBytes=0;
  int offset=0;
  bool haveOffset=false,plainText=false,timedText=false;
  while(start<input.size()) {
    const auto newline=input.find('\n',start);
    const auto end=newline==std::string::npos?input.size():newline;
    if(++count>MaxLines || end-start>MaxLineBytes) return Invalid();
    auto line=input.substr(start,end-start);
    if(!line.empty() && line.back()=='\r') line.pop_back();
    start=newline==std::string::npos?input.size():newline+1;
    std::size_t pos=0;
    std::vector<int> times;
    bool metadata=false;
    if(lrc) {
      while(pos<line.size() && line[pos]=='[') {
        const auto close=line.find(']',pos+1);
        if(close==std::string::npos) break;
        const auto tag=line.substr(pos+1,close-pos-1);
        int value=0;
        if(Timestamp(tag,value)) {
          if(times.size()>=MaxLines) return Invalid();
          times.push_back(value);
        } else if(pos==0 && Metadata(tag)) {
          if(tag.compare(0,7,"offset:")==0) {
            if(!Offset(tag,value) || (haveOffset && offset!=value)) return Invalid();
            offset=value; haveOffset=true;
          }
          metadata=true;
          pos=close+1;
          break;
        } else break;
        pos=close+1;
      }
    }
    if(metadata && !HasText(line.substr(pos))) continue;
    if(times.empty()) {
      plainText=plainText || HasText(line);
      plain.push_back({-1,std::move(line)});
    } else {
      auto text=line.substr(pos);
      timedText=timedText || HasText(text);
      if(times.size()>MaxLines-timed.size() ||
         (!text.empty() && times.size()>(MaxBytes-timedBytes)/text.size())) return Invalid();
      timedBytes+=times.size()*text.size();
      for(int time:times) timed.push_back({time,text});
    }
  }
  if(!timed.empty()) {
    // LRC positive offset advances presentation: timestamps are moved
    // earlier. Clamp pre-roll to zero, retain stable order for equal times.
    for(auto &line:timed) line.ms=std::max(0,line.ms-offset);
    std::stable_sort(timed.begin(),timed.end(),[](const Line &a,const Line &b){return a.ms<b.ms;});
    if(timedText) {out.kind=Kind::Timed;out.lines=std::move(timed);}
  } else if(plainText) {out.kind=Kind::Plain;out.lines=std::move(plain);}
  return out;
}
// Font-dependent layout of a single already-validated cue. Prefer word
// boundaries, never split a UTF-8 code point; very long words hard-wrap.
// This runs only for visible cues (not every lyric in a song).
template<class Measure>
inline std::vector<std::string> Wrap(const std::string &line,int width,Measure measure) {
  std::vector<std::string> rows;
  if(line.empty() || width<=0) {rows.push_back("");return rows;}
  auto space=[](char ch){return ch==' ' || ch=='\t';};
  std::vector<std::size_t> ends{0};
  for(std::size_t i=1;i<=line.size();++i)
    if(i==line.size() || (static_cast<unsigned char>(line[i])&0xc0)!=0x80)ends.push_back(i);
  std::size_t first=0;
  while(first+1<ends.size()) {
    // At least one code point, even when a glyph exceeds the area.
    std::size_t low=first+1,high=ends.size()-1;
    while(low<high) {
      const auto mid=low+(high-low+1)/2;
      if(measure(line.substr(ends[first],ends[mid]-ends[first]))<=width)low=mid;
      else high=mid-1;
    }
    std::size_t end=low;
    if(end+1<ends.size() && !space(line[ends[end]])) {
      for(std::size_t i=end;i>first+1;--i)
        if(space(line[ends[i-1]])){end=i-1;break;}
    }
    while(end>first+1 && space(line[ends[end-1]]))--end;
    rows.push_back(line.substr(ends[first],ends[end]-ends[first]));
    first=end;
    while(first+1<ends.size() && space(line[ends[first]]))++first;
  }
  return rows;
}
inline Lyrics Instrumental() { Lyrics result; result.kind=Kind::Instrumental; return result; }
}
#endif
