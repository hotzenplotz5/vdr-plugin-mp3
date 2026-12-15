// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_DECODER_AV_H
#define VDR_MP3_DECODER_AV_H
#define DEC_AV DEC_ID('A','V','F',' ')
#define DEC_AV_STR "AVF"
#ifdef HAVE_MUSIC_AVDECODER
#include "decoder-core.h"
#include "music-avfile.h"
#include <mad.h>
#include <memory>
#include <thread>
#include <mutex>
#include <condition_variable>
class cAvInfo : public cSongInfo {
public:
  void Read(mp3audio::LocalAvFile &file,cFileInfo &fi);
};
class cAvDecoder : public cDecoder {
  cFileInfo file;
  cAvInfo info;
  std::unique_ptr<mp3audio::LocalAvFile> reader;
  std::thread worker;
  std::mutex bufferMutex;
  std::condition_variable changed;
  bool run=false,ready=false,reading=false;
  int count=0;
  int64_t index=0;
  mad_pcm pcm{};
  int32_t buffer[2*1152]{};
  struct Decode result{};
  void Action();
  void Clean();
  struct Decode *Done(eDecodeStatus status);
  bool Probe(bool keep);
public:
  explicit cAvDecoder(const char *name);
  ~cAvDecoder() override;
  bool Valid() override;
  cFileInfo *FileInfo() override;
  cSongInfo *SongInfo(bool get) override;
  cPlayInfo *PlayInfo() override;
  bool Start() override;
  bool Stop() override;
  bool Skip(int seconds,float bsecs) override;
  struct Decode *Decode() override;
};
#endif
#endif
