// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-lyrics-lrclib.h"
#include <cassert>
#include <cstdio>

int main() {
  using namespace mp3lyrics;
  Signature sig;sig.title="Grüße & Test";sig.artist="Artist";sig.album="Album";sig.durationMs=120000;
  assert(ValidSignature(sig));
  assert(SignatureUrl(sig)=="https://lrclib.net/api/get?track_name=Gr%C3%BC%C3%9Fe%20%26%20Test&artist_name=Artist&album_name=Album&duration=120");
  const std::string prefix=R"({"id":12,"trackName":"Grüße & Test","artistName":" artist ","albumName":"Album","duration":120.5,"instrumental":false,)";
  const auto body=prefix+R"("syncedLyrics":"[00:01.00]Test one\n[00:02.30]Test two","plainLyrics":"Test one\nTest two"})";
  auto result=ParseProvider(200,sig,body);
  assert(result.status==ProviderStatus::Found && result.id==12 && result.lyrics.kind==Kind::Timed);
  assert(result.lyrics.Active(2300)==1);
  assert(ParseProvider(200,sig,body,false).lyrics.kind==Kind::Plain);
  auto other=sig;other.title+=" (live)";
  assert(ParseProvider(200,other,body).status==ProviderStatus::Mismatch);
  other=sig;other.durationMs+=3000;
  assert(ParseProvider(200,other,body).status==ProviderStatus::Mismatch);
  other=sig;other.album="";
  assert(SignatureUrl(other).empty());
  assert(ParseProvider(200,sig,body+"garbage").status==ProviderStatus::Invalid);
  assert(ParseProvider(200,sig,std::string(MaxProviderBody+1,' ')).status==ProviderStatus::Invalid);
  assert(ParseProvider(404,sig,R"({"name":"TrackNotFound","statusCode":404})").status==ProviderStatus::Missing);
  assert(ParseProvider(404,sig,"").status==ProviderStatus::Invalid);
  assert(ParseProvider(429,sig,body).status==ProviderStatus::Retry);
  assert(ParseProvider(503,sig,body).status==ProviderStatus::Retry);
  auto bad=prefix+R"("syncedLyrics":"[03:00.0]Outside duration","plainLyrics":null})";
  assert(ParseProvider(200,sig,bad).status==ProviderStatus::Invalid);
  const std::string instrumental=R"({"id":13,"trackName":"Grüße & Test","artistName":"Artist","albumName":"Album","duration":120,"instrumental":true,"plainLyrics":null,"syncedLyrics":null})";
  assert(ParseProvider(200,sig,instrumental).lyrics.kind==Kind::Instrumental);
  std::puts("music LRCLIB contract, exact match, duration, bounds and instrumental fixtures passed");
}
