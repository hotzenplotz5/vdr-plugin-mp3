// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-lyrics.h"
#include <cassert>
#include <cstdio>

int main() {
  using namespace mp3lyrics;
  auto l=Parse("\xef\xbb\xbf[ar:Test]\r\n[00:02.5][00:04.050]Grüße 世界\r\n[00:01.00]First\n[offset:+500]\n[00:05.0]\n",true);
  assert(l.kind==Kind::Timed && l.lines.size()==4);
  assert(l.lines[0].ms==500 && l.lines[0].text=="First");
  assert(l.lines[1].ms==2000 && l.lines[1].text=="Grüße 世界");
  assert(l.lines[2].ms==3550 && l.lines[3].ms==4500 && l.lines[3].text.empty());
  assert(l.Active(499)==-1 && l.Active(500)==0 && l.Active(1999)==0);
  assert(l.Active(2000)==1 && l.Active(4500)==3 && l.Active(500)==0);
  l=Parse("[00:00.1]A\n[00:00.100]B\n[offset:+200]\n",true);
  assert(l.kind==Kind::Timed && l.lines[0].ms==0 && l.Active(0)==1 && l.lines[1].text=="B");
  l=Parse("[0:01]A\n[offset:-100]\n",true);
  assert(l.lines.size()==1 && l.lines[0].ms==1100);
  l=Parse("[ti:Name]\nA\n\nB\n",true);
  assert(l.kind==Kind::Plain && l.lines.size()==3 && l.lines[1].text.empty() && l.Active(1000)==-1);
  l=Parse("[00:01]Literal\n",false);
  assert(l.kind==Kind::Plain && l.lines[0].text=="[00:01]Literal");
  assert(Parse("",true).kind==Kind::Missing);
  assert(Parse("[00:01]\n",true).kind==Kind::Missing);
  assert(Instrumental().kind==Kind::Instrumental);
  assert(Parse("[offset:bogus]\n[00:01]A",true).kind==Kind::Invalid);
  assert(Parse("[offset:+10]\n[offset:-10]\n[00:01]A",true).kind==Kind::Invalid);
  assert(Parse(std::string("a\0b",3),false).kind==Kind::Invalid);
  assert(Parse("\xc0\x80",false).kind==Kind::Invalid);
  assert(Parse("\xed\xa0\x80",false).kind==Kind::Invalid);
  assert(Parse("\xf4\x90\x80\x80",false).kind==Kind::Invalid);
  assert(Parse("\xf0\x9f\x8e\xb5",false).kind==Kind::Plain);
  assert(Parse(std::string(MaxBytes+1,'a'),false).kind==Kind::Invalid);
  assert(Parse(std::string(MaxLineBytes+1,'a'),false).kind==Kind::Invalid);
  std::string repeated;
  for(std::size_t i=0;i<1000;++i) repeated+="[0:01]";
  repeated+=std::string(1000,'x');
  assert(Parse(repeated,true).kind==Kind::Invalid);
  int t=0;
  assert(Timestamp("1440:00",t) && t==MaxTimeMs);
  assert(!Timestamp("1440:01",t) && !Timestamp("1:60",t) && !Timestamp("1:00.1234",t));
  const auto measure=[](const std::string &s) {
    int width=0;for(unsigned char c:s)if((c&0xc0)!=0x80)++width;return width;
  };
  auto rows=Wrap("abc def ghi",7,measure);
  assert(rows.size()==2 && rows[0]=="abc def" && rows[1]=="ghi");
  rows=Wrap("Grüße世界",3,measure);
  assert(rows.size()==3 && rows[0]=="Grü" && rows[1]=="ße世" && rows[2]=="界");
  for(const auto &row:rows)assert(Utf8(row));
  assert(Wrap("",3,measure).size()==1);
  rows=Wrap("abcdef",1,measure);
  assert(rows.size()==6 && rows[5]=="f");
  std::puts("music lyrics UTF-8, LRC timing, offsets, bounds and seek lookup passed");
  std::puts("music lyric line wrapping passed");
}
