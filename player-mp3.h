/*
 * MP3/MPlayer plugin to VDR (C++)
 *
 * (C) 2001-2005 Stefan Huelswitt <s.huelswitt@gmx.de>
 *
 * This code is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This code is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 * Or, point your browser to http://www.gnu.org/copyleft/gpl.html
 */

#ifndef ___DVB_MP3_H
#define ___DVB_MP3_H

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <string>
#include <vdr/thread.h>
#include <vdr/player.h>

// -------------------------------------------------------------------

class cRingBufferFrame;
class cFrame;

class cPlayList;
class cSong;
class cSongInfo;
class cBackgroundScan;
class cDecoder;
class cOutput;
class cOutputDvb;
class cShuffle;
#ifdef HAVE_MUSIC_LIBRARY
namespace mp3library { template<class T> class PrefetchWorker; }
namespace mp3lyrics { struct Result; }
#endif

// -------------------------------------------------------------------

class cMP3PlayInfo {
public:
  char Title[64], Artist[64], Album[64], SMode[32], Filename[256];
  int Year, SampleFreq, Bitrate, MaxBitrate;
#ifdef HAVE_MUSIC_LIBRARY
  char Genre[128], FileFormat[16], NextTitle[128], NextArtist[128];
  int Disc, TrackNumber, Channels;
#endif
  int Num, MaxNum;
  // not in hash
  bool Loop, Shuffle;
  int Hash;
  };

// -------------------------------------------------------------------

struct MP3QueuePageV1;
class cPlayManager {
private:
  cMutex listMutex;
  cCondVar bgCond;
  cList<cSong> list;
  cSong *curr;
  int currIndex, maxIndex;
  //
  // Playback owns a separate song/decoder; playEntry only identifies the queue row.
  cSong *play, *playEntry;
  bool playNew, eol;
#ifdef HAVE_MUSIC_LIBRARY
  std::unique_ptr<mp3library::PrefetchWorker<cSong>> prefetch;
  void PrefetchNext(void); // listMutex held
  cSong *nextDisplay=nullptr; // queue-owned, listMutex held; refreshed on queue change
#endif
  //
  cShuffle *shuffle;
  bool shuffleMode, loopMode;
  //
  // The scan worker owns its own decoder, never a queue-row decoder.
  cSong *scan;
  bool stopscan, shutdown, scanRequested;
  std::atomic<bool> throttle, release;
  unsigned long long queueRevision, eventQueueRevision;
  void QueueChanged(void); // listMutex held
  int scanMode;
  std::thread worker;
  //
  void Action(void);
  void RequestScan(void);
  void ThrottleWait(void);
public:
  cPlayManager(void);
  ~cPlayManager();
  // Control interface (to be called from frontend thread only!)
  void Flush(bool notify=true);
  void Add(cPlayList *pl,bool replace=false);
  void QueuePage(MP3QueuePageV1 &page);
  bool Next(void);
  bool Prev(void);
  void Goto(int num);
  void ToggleShuffle(void);
  void ToggleLoop(void);
  void SetLoop(bool enabled);
  void SetShuffle(bool enabled);
  bool Info(int num, cMP3PlayInfo *info,bool modernDetails=false);
  void Halt(bool notify=true);
  // Player interface (to be called from player thread only!)
  cSong *Current(bool &prepared);
  bool NewCurrent(void);
  bool NextCurrent(void);
  void Release(void);
  void Throttle(bool thr);
  };

extern cPlayManager *mgr;
#ifdef HAVE_MUSIC_LIBRARY
void StopReplayArtwork(void);
struct MP3LyricsPageV1;
void ReadReplayLyrics(MP3LyricsPageV1 &page);
#ifdef HAVE_MUSIC_ONLINE_METADATA
void ConfigureReplayLyrics(bool enabled);
#endif
#ifdef HAVE_MUSIC_ONLINE_COVERS
void ConfigureReplayOnlineCache(const std::string &path);
#ifdef HAVE_MUSIC_ONLINE_METADATA
void ConfigureReplayAssignments(const std::string &catalog,const std::string &assignments,bool automatic=false);
#endif
#endif
#endif

// -------------------------------------------------------------------

class cMP3Player : public cPlayer, cThread {
friend class cOutputDvb;
private:
  std::atomic<bool> active, runRequested;
  bool started;
  std::thread playerWorker;
  cRingBufferFrame *ringBuffer;
  cMutex playModeMutex;
  cCondVar playModeCond;
  enum eCommand { cmdPlay, cmdPause, cmdPauseOnly, cmdRestart, cmdSkip, cmdArtwork };
  struct Command { eCommand type; int seconds; };
  std::deque<Command> commands;
//
  std::atomic<int> playindex, total;
#ifdef HAVE_MUSIC_LIBRARY
  std::atomic<bool> modernArtwork{false};
  bool modernRequested=false, ambientRequested=true;
  std::atomic<bool> coverOnly{false};
  int replayCoverMode=2; // immutable for playback session
  struct ArtworkWake { std::mutex mutex; cMP3Player *owner=nullptr; };
  std::shared_ptr<ArtworkWake> artworkWake;
  bool artworkChanged=false; // player-thread-only command flag
#endif
  cDecoder *decoder;
  cOutput *output;
  cFrame *rframe, *pframe;
  enum ePlayMode { pmPlay, pmStopped, pmPaused, pmStartup };
  std::atomic<ePlayMode> playMode;
  enum eState { msStart, msStop, msDecode, msNormalize, msResample, msOutput, msError, msEof, msWait, msRestart };
  eState state;
  bool levelgood, resetResample, seekEventPending;
  std::atomic<bool> isStream;
  unsigned int dvbSampleRate;
//
  void Empty(void);
  void SetPlayMode(ePlayMode mode);
  void Request(eCommand command,int seconds=0);
  void RequestStop(void);
  void ApplyCommands(void);
  void DoPlay(void);
  void DoPause(void);
  void DoSkip(int seconds);
protected:
  virtual void Activate(bool On);
  virtual void Action(void);
public:
  cMP3Player(void);
  virtual ~cMP3Player();
  void Pause(void);
  void PauseOnly(void) { Request(cmdPauseOnly); }
  void StopAsync(void) { RequestStop(); }
  void Play(void);
  bool PrevCheck(void);
  void SkipSeconds(int secs);
  // Latest PCM frame position selected for output; no decoder, DB or file access.
  // This is the player timeline, not a hardware DAC presentation timestamp.
  int PositionMs(void) const { return playindex.load(); }
  virtual bool GetIndex(int &Current, int &Total, bool SnapToIFrame=false);
  virtual bool GetReplayMode(bool &Play, bool &Forward, int &Speed);
  bool Active(void) { return active; }
  bool IsStream(void) { return isStream; }
#ifdef HAVE_MUSIC_LIBRARY
  bool ModernArtwork(void) const { return modernArtwork.load(); }
  int ReplayCoverMode(void) const { return replayCoverMode; }
  void CoverOnly(bool value) { if(coverOnly.exchange(value)!=value) Request(cmdArtwork,1); }
  void LyricsVisible(bool visible,bool preferTimed=true);
  std::shared_ptr<const mp3lyrics::Result> LyricsSnapshot(std::uint64_t &id,bool &pending) const;
#endif
  };

#endif //___DVB_MP3_H
