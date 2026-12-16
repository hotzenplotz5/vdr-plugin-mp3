/*
 * MP3/MPlayer plugin to VDR (C++)
 *
 * (C) 2001-2009 Stefan Huelswitt <s.huelswitt@gmx.de>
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

#include <stdlib.h>
#include <getopt.h>
#include <strings.h>
#include <typeinfo>
#include <functional>
#include <vector>
#include <algorithm>

// TagLib templates use a member named d; include before legacy debug macros.
#ifdef HAVE_MUSIC_TAGLIB
#include "music-tags.h"
#endif
// Standalone catalog query types also precede the legacy debug macros.
#ifdef HAVE_MUSIC_LIBRARY
#include <climits>
#include "music-query.h"
#include "music-service-catalog.h"
#include "music-service-artwork.h"
#include "music-favorites.h"
#include "music-path.h"
#include "music-replay-artwork.h"
#include "music-lyrics-worker.h"
#include "music-replay-view.h"
#ifdef HAVE_MUSIC_ONLINE_METADATA
#include "music-identify-native.h"
#endif
#ifdef HAVE_MUSIC_SKINDESIGNER
#include <libskindesignerapi/skindesignerapi.h>
#include <libskindesignerapi/skindesignerosdbase.h>
#endif
#endif
#include "common.h"

#include <vdr/menuitems.h>
#include <vdr/status.h>
#include <vdr/plugin.h>
#include <vdr/interface.h>
#include <vdr/skins.h>

#include "setup.h"
#include "setup-mp3.h"
#include "data-mp3.h"
#include "data-src.h"
#include "player-mp3.h"
#include "menu.h"
#include "menu-async.h"
#include "decoder.h"
#include "i18n.h"
#include "version.h"
#include "service.h"
#include "music-events.h"

#ifdef HAVE_MUSIC_LIBRARY
#include <memory>
#include <fnmatch.h>
#include <sys/vfs.h>
#include "music-scanner.h"
#include "music-worker.h"
#endif

#ifdef DEBUG
#include <mad.h>
#endif

const char *sourcesSub=0;
cFileSources MP3Sources;

static const char *plugin_name=0;
const char *i18n_name=0;

// --- cMenuSetupMP3 --------------------------------------------------------

// Native setup categories. Each child edits a private copy; OK applies the
// category, Back discards it. Keep all existing setup.conf keys and values.
enum class MP3SetupGroup { Playback, Display, Library, Lyrics, Online, Classic, Advanced };

class cMenuSetupMP3Section : public cOsdMenu {
private:
  cMP3Setup data;
  MP3SetupGroup group;
  std::function<void(const cMP3Setup&)> save;
  const char *cddb[3], *disp[2], *scan[3], *bgr[3];
  const char *aout[AUDIOOUTMODES], *classicInfoModes[3];
  int classicInfoIndex=0, amode=0, amodes[AUDIOOUTMODES];
#ifdef HAVE_MUSIC_LIBRARY
  const char *replayViews[3], *gainModes[4];
#endif
#ifdef HAVE_MUSIC_ONLINE_COVERS
  std::function<bool()> clearCovers;
  std::function<mp3library::Worker::Snapshot()> coverStatus;
#endif
public:
  cMenuSetupMP3Section(MP3SetupGroup selected,const char *title,const cMP3Setup &initial,
                     std::function<void(const cMP3Setup&)> apply
#ifdef HAVE_MUSIC_ONLINE_COVERS
                     ,bool onlineConfigured,std::function<bool()> clear,
                     std::function<mp3library::Worker::Snapshot()> status
#endif
                     );
  eOSState ProcessKey(eKeys Key) override;
};

cMenuSetupMP3Section::cMenuSetupMP3Section(MP3SetupGroup selected,const char *title,
                                        const cMP3Setup &initial,std::function<void(const cMP3Setup&)> apply
#ifdef HAVE_MUSIC_ONLINE_COVERS
                                        ,bool onlineConfigured,std::function<bool()> clear,
                                        std::function<mp3library::Worker::Snapshot()> status
#endif
                                        )
:cOsdMenu(title,32),data(initial),group(selected),save(std::move(apply))
{
  SetMenuCategory(mcPluginSetup);
  static const char allowed[]="abcdefghijklmnopqrstuvwxyz0123456789-_";
  switch(group) {
    case MP3SetupGroup::Playback:
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Initial loop mode"), &data.InitLoopMode));
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Initial shuffle mode"), &data.InitShuffleMode));
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Abort player at end of list"), &data.AbortAtEOL));
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Enqueue to running playlist"), &data.EnqueueSongs));
#ifdef HAVE_MUSIC_LIBRARY
      gainModes[0]=tr("Legacy normalizer");gainModes[1]=tr("ReplayGain track");
      gainModes[2]=tr("ReplayGain album");gainModes[3]=tr("disabled");
      Add(new cMenuEditStraItem(tr("Setup.MP3$Catalog volume adjustment"), &data.ReplayGainMode,4,gainModes));
#endif
      break;
    case MP3SetupGroup::Display:
#ifdef HAVE_MUSIC_LIBRARY
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Modern Now Playing"), &data.ModernReplay));
#endif
      bgr[0]=tr("Black");bgr[1]=tr("Live");bgr[2]=tr("Images");
      Add(new cMenuEditStraItem(tr("Setup.MP3$Background mode"), &data.BackgrMode,3,bgr));
#ifdef HAVE_MUSIC_LIBRARY
      {
        static const char *coverModes[]={"SD (720x576)","HD (1280x720)","Full HD (1920x1080)"};
        Add(new cMenuEditStraItem(tr("Setup.MP3$Catalog cover resolution"), &data.CoverMode,3,coverModes));
      }
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Ambient Now Playing background"), &data.AmbientReplay));
      replayViews[0]=tr("Now Playing");replayViews[1]=tr("Lyrics");replayViews[2]=tr("Cover only");
      Add(new cMenuEditStraItem(tr("Setup.MP3$Default replay view"),&data.DefaultReplayView,3,replayViews));
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Remember replay view"),&data.RememberReplayView));
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Show replay audio details"),&data.ReplayAudioInfo));
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Show next track"),&data.ReplayNextTrack));
#endif
      break;
    case MP3SetupGroup::Library:
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Mainmenu mode"), &data.MenuMode,tr("Playlists"),tr("Browser")));
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Keep selection menu"), &data.KeepSelect));
      Add(new cMenuEditBoolItem(tr("Hide mainmenu entry"), &data.HideMainMenu));
      break;
    case MP3SetupGroup::Lyrics:
#ifdef HAVE_MUSIC_LIBRARY
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Enable lyrics"), &data.LyricsEnabled));
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Prefer synchronized lyrics"), &data.PreferTimedLyrics));
#ifdef HAVE_MUSIC_ONLINE_METADATA
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Online lyrics (LRCLIB)"), &data.OnlineLyrics));
      Add(new cOsdItem(tr("Online lyrics require online music services"),osUnknown,false));
#endif
#endif
      break;
    case MP3SetupGroup::Online:
#ifdef HAVE_MUSIC_ONLINE_COVERS
#ifdef HAVE_MUSIC_ONLINE_METADATA
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Online music services"), &data.OnlineEnabled));
      if(onlineConfigured)Add(new cMenuEditBoolItem(tr("Setup.MP3$Automatic missing cover download"), &data.AutoCoverDownload));
#else
      if(onlineConfigured)Add(new cMenuEditBoolItem(tr("Setup.MP3$Online music services"), &data.OnlineEnabled));
#endif
      if(!onlineConfigured)Add(new cOsdItem(tr("Online cover paths are not configured"),osUnknown,false));
      clearCovers=std::move(clear);coverStatus=std::move(status);
      if(clearCovers)SetHelp(nullptr,nullptr,tr("Cache status"),tr("Clear cover cache"));
#endif
      break;
    case MP3SetupGroup::Classic:
      disp[0]=tr("classic");disp[1]=tr("via skin");
      Add(new cMenuEditStraItem(tr("Setup.MP3$Classic replay renderer"), &data.ReplayDisplay,2,disp));
      classicInfoIndex=std::max(0,std::min(2,data.DisplayMode-1));
      classicInfoModes[0]=tr("Title and artist");
      classicInfoModes[1]=tr("Title, artist and album");
      classicInfoModes[2]=tr("Title, album and audio details");
      Add(new cMenuEditStraItem(tr("Setup.MP3$Classic info rotation"), &classicInfoIndex,3,classicInfoModes));
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Title/Artist order"), &data.TitleArtistOrder,tr("Normal"),tr("Reversed")));
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Editor display mode"), &data.EditorMode,tr("Filenames"),tr("ID3 names")));
      scan[0]=tr("disabled");scan[1]=tr("ID3 only");scan[2]=tr("ID3 & Level");
      Add(new cMenuEditStraItem(tr("Setup.MP3$Background scan"), &data.BgrScan,3,scan));
      break;
    case MP3SetupGroup::Advanced: {
      int numModes=0;
      aout[numModes]=trVDR("DVB");amodes[numModes]=AUDIOOUTMODE_DVB;++numModes;
#ifdef WITH_OSS
      aout[numModes]=tr("OSS");amodes[numModes]=AUDIOOUTMODE_OSS;++numModes;
#endif
      for(int i=0;i<numModes;++i)if(amodes[i]==data.AudioOutMode)amode=i;
      Add(new cMenuEditStraItem(tr("Setup.MP3$Audio output mode"), &amode,numModes,aout));
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Audio mode"), &data.AudioMode,tr("Round"),tr("Dither")));
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Use 48kHz mode only"), &data.Only48kHz));
      Add(new cMenuEditIntItem(tr("Setup.MP3$Normalizer level"), &data.TargetLevel,0,MAX_TARGET_LEVEL));
      Add(new cMenuEditIntItem(tr("Setup.MP3$Limiter level"), &data.LimiterLevel,MIN_LIMITER_LEVEL,100));
      Add(new cMenuEditBoolItem(tr("Setup.MP3$Use HTTP proxy"), &data.UseProxy));
      Add(new cMenuEditStrItem(tr("Setup.MP3$HTTP proxy host"), data.ProxyHost,MAX_HOSTNAME,allowed));
      Add(new cMenuEditIntItem(tr("Setup.MP3$HTTP proxy port"), &data.ProxyPort,1,65535));
      cddb[0]=tr("disabled");cddb[1]=tr("local only");cddb[2]=tr("local&remote");
      Add(new cMenuEditStraItem(tr("Setup.MP3$CDDB for CD-Audio"), &data.UseCddb,3,cddb));
      Add(new cMenuEditStrItem(tr("Setup.MP3$CDDB server"), data.CddbHost,MAX_HOSTNAME,allowed));
      Add(new cMenuEditIntItem(tr("Setup.MP3$CDDB port"), &data.CddbPort,1,65535));
      break;
    }
  }
}

eOSState cMenuSetupMP3Section::ProcessKey(eKeys Key)
{
#ifdef HAVE_MUSIC_ONLINE_COVERS
  if(clearCovers&&Key==kBlue){
    if(Interface->Confirm(tr("Clear downloaded online covers?")))
      SetStatus(clearCovers()?tr("Cover cache clear started"):tr("Cover cache clear not started"));
    return osContinue;
  }
  if(coverStatus&&Key==kYellow){
    const auto state=coverStatus();
    using State=mp3library::Worker::State;
    switch(state.state){
      case State::Idle:SetStatus(tr("Cover cache maintenance idle"));break;
      case State::Running:SetStatus(tr("Cover cache maintenance running"));break;
      case State::Complete:SetStatus(tr("Online cover entries cleared"));break;
      case State::Cancelled:SetStatus(tr("Cancellation requested"));break;
      case State::Failed:SetStatus(tr("Cover cache missing, busy or invalid"));break;
    }
    return osContinue;
  }
#endif
  const auto state=cOsdMenu::ProcessKey(Key);
  if(state==osUnknown && Key==kOk) {
    if(group==MP3SetupGroup::Advanced)data.AudioOutMode=amodes[amode];
    if(group==MP3SetupGroup::Classic)data.DisplayMode=classicInfoIndex+1;
    save(data);
    return osBack;
  }
  return state;
}

class cMenuSetupMP3 : public cMenuSetupPage {
private:
  cMP3Setup data;
  std::vector<MP3SetupGroup> groups;
  std::vector<const char*> names;
  void Group(MP3SetupGroup group,const char *name) {
    groups.push_back(group);names.push_back(name);
    Add(new cOsdItem(cString::sprintf("%s ...",name)));
  }
#ifdef HAVE_MUSIC_ONLINE_COVERS
  bool onlineConfigured=false;
  std::function<void()> applyOnline;
  std::function<bool()> clearCovers;
  std::function<mp3library::Worker::Snapshot()> coverStatus;
#endif
protected:
  void Store(void) override;
public:
  cMenuSetupMP3(
#ifdef HAVE_MUSIC_ONLINE_COVERS
    bool configured,std::function<void()> apply,std::function<bool()> clear,
    std::function<mp3library::Worker::Snapshot()> status
#endif
    );
  eOSState ProcessKey(eKeys Key) override;
};

cMenuSetupMP3::cMenuSetupMP3(
#ifdef HAVE_MUSIC_ONLINE_COVERS
    bool configured,std::function<void()> apply,std::function<bool()> clear,
    std::function<mp3library::Worker::Snapshot()> status
#endif
    )
{
#ifdef HAVE_MUSIC_ONLINE_COVERS
  onlineConfigured=configured;applyOnline=std::move(apply);
  clearCovers=std::move(clear);coverStatus=std::move(status);
#endif
  data=MP3Setup;
  SetSection(tr("MP3"));
  Group(MP3SetupGroup::Playback,tr("Setup.MP3$Playback"));
  Group(MP3SetupGroup::Display,tr("Setup.MP3$Display"));
  Group(MP3SetupGroup::Library,tr("Setup.MP3$Music library and navigation"));
#ifdef HAVE_MUSIC_LIBRARY
  Group(MP3SetupGroup::Lyrics,tr("Lyrics"));
#endif
#ifdef HAVE_MUSIC_ONLINE_COVERS
  Group(MP3SetupGroup::Online,tr("Setup.MP3$Online services"));
#endif
  Group(MP3SetupGroup::Classic,tr("Setup.MP3$Classic playback"));
  Group(MP3SetupGroup::Advanced,tr("Setup.MP3$Advanced settings"));
}

eOSState cMenuSetupMP3::ProcessKey(eKeys Key)
{
  if(HasSubMenu())return cOsdMenu::ProcessKey(Key);
  const auto state=cOsdMenu::ProcessKey(Key);
  const auto row=Current();
  if(state==osUnknown && Key==kOk && row>=0 && static_cast<size_t>(row)<groups.size()) {
    return AddSubMenu(new cMenuSetupMP3Section(groups[row],names[row],MP3Setup,
        [this](const cMP3Setup &updated){data=updated;Store();}
#ifdef HAVE_MUSIC_ONLINE_COVERS
        ,onlineConfigured,clearCovers,coverStatus
#endif
        ));
  }
  return state;
}

void cMenuSetupMP3::Store(void)
{
  // A child only invokes Store after an explicit OK.
  MP3Setup=data;
  SetupStore("InitLoopMode",     MP3Setup.InitLoopMode   );
  SetupStore("InitShuffleMode",  MP3Setup.InitShuffleMode);
  SetupStore("AudioMode",        MP3Setup.AudioMode      );
  SetupStore("AudioOutMode",     MP3Setup.AudioOutMode   );
  SetupStore("BgrScan",          MP3Setup.BgrScan        );
  SetupStore("EditorMode",       MP3Setup.EditorMode     );
  SetupStore("DisplayMode",      MP3Setup.DisplayMode    );
  SetupStore("BackgrMode",       MP3Setup.BackgrMode     );
#ifdef HAVE_MUSIC_LIBRARY
  SetupStore("CoverMode",        MP3Setup.CoverMode      );
  SetupStore("ModernReplay", MP3Setup.ModernReplay);
  SetupStore("AmbientReplay", MP3Setup.AmbientReplay);
  SetupStore("LyricsEnabled", MP3Setup.LyricsEnabled);
  SetupStore("PreferTimedLyrics", MP3Setup.PreferTimedLyrics);
#ifdef HAVE_MUSIC_ONLINE_METADATA
  SetupStore("OnlineLyrics", MP3Setup.OnlineLyrics);
#endif
  SetupStore("DefaultReplayView", MP3Setup.DefaultReplayView);
  SetupStore("RememberReplayView", MP3Setup.RememberReplayView);
  SetupStore("LastReplayView", MP3Setup.LastReplayView);
  SetupStore("ReplayAudioInfo", MP3Setup.ReplayAudioInfo);
  SetupStore("ReplayNextTrack", MP3Setup.ReplayNextTrack);
  SetupStore("ReplayGainMode",   MP3Setup.ReplayGainMode );
#ifdef HAVE_MUSIC_ONLINE_COVERS
  SetupStore("OnlineEnabled", MP3Setup.OnlineEnabled);
#ifdef HAVE_MUSIC_ONLINE_METADATA
  SetupStore("AutoCoverDownload", MP3Setup.AutoCoverDownload);
#endif
  if(applyOnline)applyOnline();
#endif
#endif
  SetupStore("MenuMode",         MP3Setup.MenuMode       );
  SetupStore("TargetLevel",      MP3Setup.TargetLevel    );
  SetupStore("LimiterLevel",     MP3Setup.LimiterLevel   );
  SetupStore("Only48kHz",        MP3Setup.Only48kHz      );
  SetupStore("UseProxy",         MP3Setup.UseProxy       );
  SetupStore("ProxyHost",        MP3Setup.ProxyHost      );
  SetupStore("ProxyPort",        MP3Setup.ProxyPort      );
  SetupStore("UseCddb",          MP3Setup.UseCddb        );
  SetupStore("CddbHost",         MP3Setup.CddbHost       );
  SetupStore("CddbPort",         MP3Setup.CddbPort       );
  SetupStore("AbortAtEOL",       MP3Setup.AbortAtEOL     );
  SetupStore("ReplayDisplay",    MP3Setup.ReplayDisplay  );
  SetupStore("HideMainMenu",     MP3Setup.HideMainMenu   );
  SetupStore("KeepSelect",       MP3Setup.KeepSelect     );
  SetupStore("TitleArtistOrder", MP3Setup.TitleArtistOrder);
  SetupStore("EnqueueSongs",     MP3Setup.EnqueueSongs   );
}

// --- cAsyncStatus ------------------------------------------------------------

cAsyncStatus asyncStatus;

cAsyncStatus::cAsyncStatus(void)
{
  text=0;
  changed=false;
}

cAsyncStatus::~cAsyncStatus()
{
  free((void *)text);
}

void cAsyncStatus::Set(const char *Text)
{
  Lock();
  free((void *)text);
  text=Text ? strdup(Text) : 0;
  changed=true;
  Unlock();
}

const char *cAsyncStatus::Begin(void)
{
  Lock();
  return text;
}

void cAsyncStatus::Finish(void)
{
  changed=false;
  Unlock();
}

// --- --------------------------------------------------------------------

static cString TitleArtist(const char *title, const char *artist)
{
  const char *fmt;
  if(artist && artist[0]) {
    if(MP3Setup.TitleArtistOrder) fmt="%2$s - %1$s";
    else  fmt="%s - %s";
    }
  else fmt="%s";
  return cString::sprintf(fmt,title,artist);
}

// --- cMP3Control --------------------------------------------------------

#define MAXROWS 120

#ifdef HAVE_MUSIC_LIBRARY
// Only VDR's main thread accesses this deferred native menu request.
enum class ReplayMenuRequest { Normal, Actions, Library, StopLibrary, Browse };
static ReplayMenuRequest replayMenuRequest=ReplayMenuRequest::Normal;
static bool RequestReplayMenu(ReplayMenuRequest target)
{
  if(!cRemote::CallPlugin(plugin_name))return false;
  replayMenuRequest=target;
  return true;
}
#endif

class cMP3Control : public cControl {
private:
  cOsd *osd;
  const cFont *font;
  cSkinDisplayReplay *disp;
  int bw, bh, bwc, fw, fh;
  //
  cMP3Player *player;
  bool visible, shown, bigwin, statusActive;
  bool modern=false;
  cFont *modernTitle=nullptr,*modernBody=nullptr;
  tColor modernBg=clrBlack;
  int modernMargin=0;
  bool lastPlaying=false;
  bool UseSkin(void) const { return !modern && MP3Setup.ReplayDisplay; }
#ifdef HAVE_MUSIC_LIBRARY
  bool lyricsView=false, lastLyricsPending=false, lyricScrollFocus=false;
  cFont *modernActive=nullptr,*controlFont=nullptr,*coverControlFont=nullptr;
  cOsd *coverHint=nullptr;
  int controlRow=0,coverControlWidth=0,coverControlRow=0,modernInfoLeft=0;
  int controlFocus=mp3library::PlayPause;
  bool controlsDirty=true,coverPlaying=false,coverLoop=false,coverShuffle=false;
  void DrawControls(cOsd *target,int width,int y,int row,const cFont *face,bool play,bool loop,bool shuffle);
  void DrawCoverControls(bool force=false);
  bool ActivateControl(int action);
  cTimeMs coverHintTime;
  void ShowCoverHint(void);
  void HideCoverHint(void);
  int replayView=0; // 0=Now Playing, 1=lyrics, 2=centered cover
  int lyricScroll=0, lyricRow=0, lastCue=-2, lastLyricRow=-1;
  std::uint64_t lastLyricsId=0;
  std::shared_ptr<const mp3lyrics::Result> lastLyrics;
  bool OpenModern(void);
  void CycleReplayView(void);
  void SelectReplayView(int view);
  bool DrawLyrics(bool changed);
  std::vector<std::string> WrappedLyrics(const std::string &line) const;
  void ScrollLyrics(int direction);
  void DrawModern(const cMP3PlayInfo &mode,int index,int total,bool changed);
#endif
  time_t timeoutShow, greentime, oktime;
  cTimeMs lastkeytime;
  int number;
  bool selecting;
  //
  cMP3PlayInfo *lastMode;
  time_t fliptime, listtime;
  int hashlist[MAXROWS];
  int flip, flipint, top, rows;
  int lastIndex, lastTotal, lastTop;
  int framesPerSecond;
  //
  bool jumpactive, jumphide, jumpsecs;
  int jumpmm;
  //
  void ShowTimed(int Seconds=0);
  void ShowProgress(bool open=false, bool bigWin=false);
  void ShowStatus(bool force);
  void HideStatus(void);
  void DisplayInfo(const char *s=0);
  void JumpDisplay(void);
  void JumpProcess(eKeys Key);
  void Jump(void);
  void Stop(void);
  void Write(int x, int y, int w, const char *text, int fg=clrWhite, int bg=clrGray50);
  void Fill(int x, int y, int w, int h, int fg);
  inline void Flush(void);
public:
  cMP3Control(void);
  virtual ~cMP3Control();
  virtual eOSState ProcessKey(eKeys Key);
  virtual void Show(void) { ShowTimed(); }
  virtual void Hide(void);
  virtual cOsdObject *GetInfo(void) override;
  bool Visible(void) { return visible; }
  bool Active(void) const { return player && player->Active(); }
  unsigned ControlRequest(unsigned action,int seconds);
  static bool SetPlayList(cPlayList *plist,int enqueue=-1);
#ifdef HAVE_MUSIC_LIBRARY
  static bool ModernReplayActive();
  static bool ApplyReplayView(int view);
  static bool ApplyReplayControl(int action);
#endif
  };

cMP3Control::cMP3Control(void)
:cControl(player=new cMP3Player)
{
  visible=shown=bigwin=selecting=jumpactive=jumphide=statusActive=false;
  timeoutShow=greentime=oktime=0;
  number=0;
  lastMode=0;
  framesPerSecond=SecondsToFrames(1);
  osd=0; disp=0;
  font=cFont::GetFont(fontOsd);
#ifdef HAVE_MUSIC_LIBRARY
  replayView=MP3Setup.InitialReplayView();
#endif
  cStatus::MsgReplaying(this,"MP3",0,true);
}

cMP3Control::~cMP3Control()
{
  Hide();
  delete lastMode;lastMode=nullptr;
  Stop();
}

void cMP3Control::Stop(void)
{
  cStatus::MsgReplaying(this,0,0,false);
  delete player; player=0;
  mgr->Halt();
  mgr->Flush(); //XXX remove later
}

unsigned cMP3Control::ControlRequest(unsigned action,int seconds)
{
  if(!Active()) return MP3_CONTROL_INACTIVE;
  switch(action) {
    case MP3_CONTROL_PLAY: player->Play(); break;
    case MP3_CONTROL_PAUSE: if(player->IsStream()) return MP3_CONTROL_INVALID; player->PauseOnly(); break;
    case MP3_CONTROL_STOP: player->StopAsync(); break;
    case MP3_CONTROL_SET_LOOP:
      if(seconds!=0 && seconds!=1) return MP3_CONTROL_INVALID;
      mgr->SetLoop(seconds!=0); break;
    case MP3_CONTROL_SET_SHUFFLE:
      if(seconds!=0 && seconds!=1) return MP3_CONTROL_INVALID;
      mgr->SetShuffle(seconds!=0); break;
    case MP3_CONTROL_NEXT: if(!mgr->Next()) return MP3_CONTROL_INVALID; player->Play(); break;
    case MP3_CONTROL_PREVIOUS: if(!mgr->Prev()) return MP3_CONTROL_INVALID; player->Play(); break;
    case MP3_CONTROL_SEEK_RELATIVE:
      if(player->IsStream() || !seconds || seconds<-3600 || seconds>3600) return MP3_CONTROL_INVALID;
      player->SkipSeconds(seconds); break;
    default: return MP3_CONTROL_INVALID;
  }
  return MP3_CONTROL_ACCEPTED;
}

bool cMP3Control::SetPlayList(cPlayList *plist,int enqueue)
{
  const bool append=enqueue<0?MP3Setup.EnqueueSongs!=0:enqueue!=0;
  bool res;
#if APIVERSNUM > 20402
  cMutexLock ControlMutexLock;
  cControl *control=cControl::Control(ControlMutexLock);
#else
  cControl *control=cControl::Control();
#endif
  // Dispose a finished MP3 control before installing its replacement queue:
  // its destructor flushes the old manager state.
  if(control && typeid(*control)==typeid(cMP3Control) &&
     !static_cast<cMP3Control*>(control)->Active()) {
    cControl::Shutdown();
    control=0;
  }
  // is there a running MP3 player?
  if(control && typeid(*control)==typeid(cMP3Control)) {
    // add songs to running playlist
    mgr->Add(plist,!append);
    if(!append)
      static_cast<cMP3Control*>(control)->player->Play();
    res=true;
    }
  else {
    mgr->Flush();
    mgr->Add(plist);
    cControl::Launch(new cMP3Control);
    res=false;
    }
  delete plist;
  return res;
}

cOsdObject *cMP3Control::GetInfo(void)
{
#ifdef HAVE_MUSIC_LIBRARY
  // VDR handles kInfo globally: it calls Hide() and then GetInfo(),
  // consuming the key before ProcessKey(). Reopen/cycle our own replay
  // display here and return no separate menu.
  if(player && player->Active() && player->ModernArtwork() && !selecting && !jumpactive)
    CycleReplayView();
#endif
  return nullptr;
}

void cMP3Control::ShowTimed(int Seconds)
{
#ifdef HAVE_MUSIC_LIBRARY
  HideCoverHint();
#endif
  if(!visible) {
    ShowProgress(true);
    timeoutShow=(Seconds>0) ? time(0)+Seconds : 0;
    }
}

void cMP3Control::Hide(void)
{
#ifdef HAVE_MUSIC_LIBRARY
  HideCoverHint();
  // Closing any native menu returns to the selected modern replay view.
  if(player && player->ModernArtwork())shown=false;
#endif
  HideStatus();
  timeoutShow=0;
  if(visible) {
    delete osd; osd=0;
    delete disp; disp=0;
    delete modernTitle; modernTitle=nullptr;
    delete modernBody; modernBody=nullptr;
#ifdef HAVE_MUSIC_LIBRARY
    delete modernActive;modernActive=nullptr;
    delete controlFont;controlFont=nullptr;
    if(lyricsView && player) player->LyricsVisible(false);
    lyricsView=false;lyricScrollFocus=false;lastLyrics.reset();lastLyricsId=0;lastCue=-2;lyricScroll=0;lyricRow=0;lastLyricRow=-1;
#endif
    modern=false;
    visible=bigwin=false;
#if APIVERSNUM >= 10500
    SetNeedsFastResponse(false);
#else
    needsFastResponse=false;
#endif
    }
}

void cMP3Control::ShowStatus(bool force)
{
  if((asyncStatus.Changed() || (force && !statusActive)) && !jumpactive) {
    const char *text=asyncStatus.Begin();
    if(text) {
      if(UseSkin() || !osd) {
        if(statusActive) Skins.Message(mtStatus,0);
        Skins.Message(mtStatus,text);
        }
      else {
        if(!statusActive) osd->SaveRegion(0,bh-2*fh,bw-1,bh-fh-1);
        osd->DrawText(0,bh-2*fh,text,clrBlack,clrCyan,font,bw,fh,taCenter);
        osd->Flush();
        }
      statusActive=true;
      }
    else
      HideStatus();
    asyncStatus.Finish();
    }
}

void cMP3Control::HideStatus(void)
{
  if(statusActive) {
    if(UseSkin() || !osd)
      Skins.Message(mtStatus,0);
    else {
      osd->RestoreRegion();
      osd->Flush();
      }
    if(modern && lastMode) lastMode->Hash=-1;
    }
  statusActive=false;
}

#define CTAB    11 // some tabbing values for the progress display
#define CTAB2   5

void cMP3Control::Write(int x, int y, int w, const char *text, int fg, int bg)
{
  if(osd) {
    x*=fw; if(x<0) x+=bw;
    y*=fh; if(y<0) y+=bh;
    osd->DrawText(x,y,text,fg,bg,font,w*fw);
    }
}

void cMP3Control::Fill(int x, int y, int w, int h, int fg)
{
  if(osd) {
    x*=fw; if(x<0) x+=bw;
    y*=fh; if(y<0) y+=bh;
    osd->DrawRectangle(x,y,x+w*fw-1,y+h*fh-1,fg);
    }
}

void cMP3Control::Flush(void)
{
  if(UseSkin()) Skins.Flush();
  else if(osd) osd->Flush();
}

#ifdef HAVE_MUSIC_LIBRARY
// The information area is mapped from video-normalized coordinates to the
// physical OSD, intersected with the user's safe-area configuration.
bool cMP3Control::OpenModern(void)
{
  int width=0,height=0;
  double aspect=1.0;
  cDevice::PrimaryDevice()->GetOsdSize(width,height,aspect);
  if(width<=0 || height<=0) return false;
  const auto g=mp3library::NowPlayingGeometry(static_cast<mp3library::CoverMode>(player->ReplayCoverMode()));
  const int left=std::max(Setup.OSDLeft,width*g.left/g.width);
  const int right=std::min(Setup.OSDLeft+Setup.OSDWidth,width*g.infoRight/g.width);
  const int y=std::max(Setup.OSDTop,height*g.top/g.height);
  const int bottom=std::min(Setup.OSDTop+Setup.OSDHeight,height*95/100);
  const int coverBottom=height*(g.top+g.coverSize)/g.height;
  // Budget both rows and the progress strip below the actual still image,
  // even when VDR's safe area is narrower than the video canvas.
  const int lowerSpace=bottom-coverBottom;
  if(lowerSpace<84) {
    d(printf("mp3-modern: insufficient lower space canvas=%dx%d bottom=%d coverBottom=%d\n",width,height,bottom,coverBottom));
    return false;
  }
  controlRow=std::max(24,std::min(height/12,lowerSpace*3/10));
  bw=(right-left)&~7; bh=bottom-2*controlRow-y;
  modernInfoLeft=std::max(0,width*g.infoLeft/g.width-left);
  const int infoWidth=bw-modernInfoLeft;
  if(infoWidth<160 || bh<120) {
    d(printf("mp3-modern: insufficient content canvas=%dx%d infoWidth=%d height=%d\n",width,height,infoWidth,bh));
    return false;
  }
  // Fontconfig resolves the regular sans face locally. Keep VDR's classic
  // font unchanged; size the modern faces to this actual safe area.
  const auto type=mp3library::ModernType(infoWidth,bh);
  // Font size is not the measured FreeType line height. Ascenders,
  // descenders and rounding can exceed the nominal size. Fit the actual
  // line metrics to the available geometry before falling back.
  int bodySize=std::max(8,std::min(type.body,(lowerSpace-2*controlRow)/3));
  modernMargin=type.margin;
  const int maxLine=std::min(bh/11,(y+bh-coverBottom-height/40)*3/7);
  bool fontFits=false;
  for(;;) {
    modernBody=cFont::CreateFont("DejaVu Sans:Book",bodySize);
    int titleSize=std::min(type.title,bodySize*7/4);
    modernTitle=cFont::CreateFont("DejaVu Sans:Bold",titleSize);
    if(modernBody && modernTitle && modernBody->Width("M")>0 && modernTitle->Width("M")>0) {
      const int textGap=std::max(1,bodySize/8);
      fh=modernBody->Height()+textGap;
      // Two title lines must end before the reserved album/lyrics area.
      while(modernTitle && 2*modernTitle->Height()>3*fh && titleSize>bodySize) {
        delete modernTitle;
        modernTitle=cFont::CreateFont("DejaVu Sans:Bold",--titleSize);
      }
      if(modernTitle && modernTitle->Width("M")>0 && 2*modernTitle->Height()<=3*fh &&
         infoWidth>2*modernMargin && fh<=maxLine) {fontFits=true;break;}
    } else fh=0;
    delete modernBody;modernBody=nullptr;delete modernTitle;modernTitle=nullptr;
    if(bodySize<=8 || fh<=0 || maxLine<=0 || infoWidth<=2*modernMargin)break;
    bodySize=std::max(8,std::min(bodySize-1,bodySize*maxLine/fh));
  }
  if(!fontFits) {
    d(printf("mp3-modern: font fit rejected canvas=%dx%d safe=%d,%d %dx%d coverBottom=%d row=%d body=%d line=%d max=%d\n",
      width,height,left,y,bw,bh,coverBottom,controlRow,bodySize,fh,maxLine));
    return false;
  }
  fw=std::max(1,modernBody->Width(' ')*2);
  bwc=bw/fw+1; rows=0;
  osd=cOsdProvider::NewOsd(left,y);
  bool accepted=false;
  if(osd)for(const int depth:{32}) {
    tArea area={0,0,bw-1,bh+2*controlRow-1,depth};
    if(osd->CanHandleAreas(&area,1)==oeOk && osd->SetAreas(&area,1)==oeOk) {
      accepted=true;break;
    }
  }
  if(!accepted || !osd->IsTrueColor()) {
    d(printf("mp3-modern: truecolor area rejected %d,%d %dx%d\n",left,y,bw,bh+2*controlRow));
    delete osd;osd=nullptr;delete modernTitle;modernTitle=nullptr;
    delete modernBody;modernBody=nullptr;return false;
  }
  // A full-width OSD requires transparency: indexed/opaque output falls
  // back to the existing native replay and action menu instead of hiding
  // the cover behind a black rectangle.
  modernBg=osd->IsTrueColor()?clrTransparent:clrBlack;
  modernActive=cFont::CreateFont("DejaVu Sans:Bold",bodySize);
  if(!modernActive || modernActive->Width("M")<=0 || modernActive->Height()>fh) {
    delete modernActive;modernActive=nullptr;
  }
  controlFont=cFont::CreateFont("DejaVu Sans:Book",std::max(9,std::min(controlRow/4,bw/55)));
  controlsDirty=true;
  d(printf("mp3-modern: opened canvas=%dx%d area=%d,%d %dx%d coverBottom=%d row=%d body=%d line=%d max=%d\n",
    width,height,left,y,bw,bh+2*controlRow,coverBottom,controlRow,bodySize,fh,maxLine));
  osd->DrawRectangle(0,0,bw-1,bh+2*controlRow-1,modernBg);
  return true;
}

// Render an actual focusable control grid into the replay OSD, not a VDR
// menu. Only draw on changed focus, view or transport state.
void cMP3Control::DrawControls(cOsd *target,int width,int y,int row,const cFont *face,bool play,bool loop,bool shuffle)
{
  using namespace mp3library;
  if(!target || !face || width<120 || row<16)return;
  const bool stream=player->IsStream();
  if(!ReplayButtonEnabled(controlFocus,MP3Setup.LyricsEnabled!=0,stream))
    controlFocus=mp3library::Stop;
  const tColor clear=target->IsTrueColor()?clrTransparent:clrBlack;
  const tColor accent=0xFF75E6BD,focusColor=0xFF80F5EF;
  const char *labels[ReplayButtonCount]={
    tr("Previous"),tr("Rewind"),play?tr("Pause"):tr("Play"),tr("Stop"),
    tr("Forward"),tr("Next"),tr("Player"),tr("Lyrics"),tr("Cover"),
    tr("Music"),tr("Repeat"),tr("Shuffle")
  };
  const int gap=std::max(4,width/145),pad=std::max(1,gap/2);
  target->DrawRectangle(0,y,width-1,y+2*row-1,clear);
  // All six columns retain their existing logical mapping and labels.
  // Indexed cover hints retain a simple high-contrast fallback.
  const bool trueColor=target->IsTrueColor();
  auto pill=[&](int x1,int y1,int x2,int y2,tColor color) {
    const int d=y2-y1;
    if(d<2 || x2-x1<d) {target->DrawRectangle(x1,y1,x2,y2,color);return;}
    target->DrawEllipse(x1,y1,x1+d,y2,color);
    target->DrawEllipse(x2-d,y1,x2,y2,color);
    target->DrawRectangle(x1+d/2,y1,x2-d/2,y2,color);
  };
  for(int i=0;i<ReplayButtonCount;++i) {
    const int col=i%6,level=i/6;
    const int left=width*col/6+gap,right=width*(col+1)/6-gap-1;
    const int top=y+level*row+pad,bottom=y+(level+1)*row-pad-1;
    if(right<=left || bottom<=top)continue;
    const bool enabled=ReplayButtonEnabled(i,MP3Setup.LyricsEnabled!=0,stream);
    const bool focus=i==controlFocus && !lyricScrollFocus;
    const bool active=(i==ViewPlayer && replayView==0)||(i==ViewLyrics && replayView==1)||
      (i==ViewCover && replayView==2)||(i==Repeat && loop)||(i==Shuffle && shuffle);
    const tColor fg=!enabled?0xFF858D96:focus?(trueColor?focusColor:0xFF15232D):active?accent:clrWhite;
    const int cellWidth=right-left+1,cellHeight=bottom-top+1;
    const int labelHeight=std::min(face->Height(),cellHeight);
    const int cx=(left+right)/2;
    const auto fit=FitReplayText(labels[i],std::max(1,cellWidth-2*pad),
      [&](const std::string &text){return face->Width(text.c_str());});
    if(!trueColor) {
      target->DrawRectangle(left,top,right,bottom,focus?0xFFE0EAF0:clrBlack);
      if(active)target->DrawRectangle(left+pad,bottom-2,right-pad,bottom,accent);
      target->DrawText(left+pad,top,fit.c_str(),fg,clrTransparent,face,cellWidth-2*pad,cellHeight,taCenter);
      continue;
    }
    {
      const int pillHeight=std::min(cellHeight,std::max(labelHeight+2*pad,row*2/3));
      const int py=top+(cellHeight-pillHeight)/2,by=py+pillHeight-1;
      const int stroke=std::max(1,row/40);
      pill(left,py,right,by,focus?focusColor:active?accent:0xA04B6068);
      pill(left+stroke,py+stroke,right-stroke,by-stroke,active?0xFF174741:0xC014262D);
      // Small scalable pictograms are drawn without symbol-font or asset
      // dependencies. Only add an icon if the complete label still fits.
      const int icon=std::max(8,std::min(labelHeight,pillHeight/2));
      const int space=std::max(3,icon/3);
      const int textWidth=face->Width(fit.c_str());
      if(textWidth+icon+space+pillHeight/2<=cellWidth) {
        const int x=cx-(textWidth+icon+space)/2,cy=py+pillHeight/2;
        const int u=std::max(1,icon/9),s=std::max(1,icon/3);
        auto line=[&](int x1,int y1,int x2,int y2) {
          const int dx=abs(x2-x1),dy=-abs(y2-y1),sx=x1<x2?1:-1,sy=y1<y2?1:-1;
          int error=dx+dy;
          for(;;) {
            target->DrawRectangle(x1,y1,x1+u-1,y1+u-1,fg);
            if(x1==x2 && y1==y2)break;
            const int e=2*error;
            if(e>=dy){error+=dy;x1+=sx;}
            if(e<=dx){error+=dx;y1+=sy;}
          }
        };
        const int l=x+u,r=x+icon-u-1,m=(l+r)/2,t=cy-s,b=cy+s;
        if(i<6) {
          const int h=std::max(2,icon/3),thick=std::max(1,icon/6);
          auto triangle=[&](int a,int z,bool forward) {
            for(int px=a;px<=z;++px) {
              const int d=forward?z-px:px-a;
              const int half=h*d/std::max(1,z-a);
              target->DrawRectangle(px,cy-half,px,cy+half,fg);
            }
          };
          if(i==PlayPause && play) {
            target->DrawRectangle(l,cy-h,l+thick-1,cy+h,fg);
            target->DrawRectangle(r-thick+1,cy-h,r,cy+h,fg);
          } else if(i==mp3library::Stop) {
            target->DrawRectangle(m-h,cy-h,m+h,cy+h,fg);
          } else if(i==PlayPause)triangle(l,r,true);
          else if(i==Previous || i==Next) {
            const bool forward=i==Next;
            if(forward){triangle(l,r-thick-1,true);target->DrawRectangle(r-thick+1,cy-h,r,cy+h,fg);}
            else {triangle(l+thick+1,r,false);target->DrawRectangle(l,cy-h,l+thick-1,cy+h,fg);}
          } else {
            const bool forward=i==SeekForward;
            triangle(l,m,forward);triangle(m+1,r,forward);
          }
        } else if(i==ViewPlayer || i==ViewCover) {
          line(l,t,r,t);line(l,b,r,b);line(l,t,l,b);line(r,t,r,b);
          if(i==ViewPlayer){line(m,b,m,b+u);line(m-s/2,b+u,m+s/2,b+u);}
          else {line(l+u,b-u,m,t+s/2);line(m,t+s/2,r-u,b-u);}
        } else if(i==ViewLyrics) {
          line(l,t,r,t);line(l,cy,r-s/2,cy);line(l,b,m,b);
        } else if(i==Music) {
          target->DrawEllipse(l,cy,l+2*s,b+u,fg);
          line(l+2*s,cy+u,l+2*s,t);
          line(l+2*s,t,r,t+u);
        } else if(i==Repeat) {
          line(l,t,r,t);line(r,t,r,cy-u);
          line(r,t,r-s/2,t-s/2);line(r,t,r-s/2,t+s/2);
          line(r,b,l,b);line(l,b,l,cy+u);
          line(l,b,l+s/2,b-s/2);line(l,b,l+s/2,b+s/2);
        } else if(i==Shuffle) {
          line(l,t,m,cy);line(m,cy,r,b);line(l,b,r,t);
          line(r,t,r-s/2,t-s/2);line(r,t,r-s/2,t+s/2);
          line(r,b,r-s/2,b-s/2);line(r,b,r-s/2,b+s/2);
        }
        target->DrawText(x+icon+space,py,fit.c_str(),fg,clrTransparent,face,textWidth,pillHeight,taLeft);
      } else {
        target->DrawText(left+pad,py,fit.c_str(),fg,clrTransparent,face,cellWidth-2*pad,pillHeight,taCenter);
      }
    }
  }
  controlsDirty=false;
}

void cMP3Control::HideCoverHint(void)
{
  if(coverHint){delete coverHint;coverHint=nullptr;if(!visible)SetNeedsFastResponse(false);}
  delete coverControlFont;coverControlFont=nullptr;
}

void cMP3Control::DrawCoverControls(bool force)
{
  if(!coverHint || !coverControlFont)return;
  bool play=false,forward=false;int speed=0;
  GetReplayMode(play,forward,speed);
  const bool loop=lastMode && lastMode->Loop,shuffle=lastMode && lastMode->Shuffle;
  if(force || controlsDirty || play!=coverPlaying || loop!=coverLoop || shuffle!=coverShuffle) {
    DrawControls(coverHint,coverControlWidth,0,coverControlRow,coverControlFont,play,loop,shuffle);
    coverHint->Flush();
    coverPlaying=play;coverLoop=loop;coverShuffle=shuffle;
  }
}

void cMP3Control::ShowCoverHint(void)
{
  HideCoverHint();
  if(visible || Skins.IsOpen() || cOsd::IsOpen())return;
  int width=0,height=0;double aspect=1.0;
  cDevice::PrimaryDevice()->GetOsdSize(width,height,aspect);
  if(width<320 || height<240)return;
  const int left=std::max(Setup.OSDLeft,width/20);
  const int right=std::min(Setup.OSDLeft+Setup.OSDWidth,width*19/20);
  const int bottom=std::min(Setup.OSDTop+Setup.OSDHeight,height*97/100);
  const int w=(right-left)&~7,row=std::max(28,height/12),h=2*row;
  if(w<160 || bottom-h<Setup.OSDTop)return;
  coverControlFont=cFont::CreateFont("DejaVu Sans:Book",std::max(9,std::min(row/4,w/55)));
  if(!coverControlFont)return;
  coverHint=cOsdProvider::NewOsd(left,bottom-h);
  if(!coverHint){HideCoverHint();return;}
  bool accepted=false;
  for(const int depth:{32,8,4}) {
    tArea area={0,0,w-1,h-1,depth};
    if(coverHint->CanHandleAreas(&area,1)==oeOk && coverHint->SetAreas(&area,1)==oeOk) {
      accepted=true;break;
    }
  }
  if(!accepted){HideCoverHint();return;}
  coverControlWidth=w;coverControlRow=row;
  coverHintTime.Set(8000);
  SetNeedsFastResponse(true);
  DrawCoverControls(true);
}

bool cMP3Control::ActivateControl(int action)
{
  using namespace mp3library;
  if(!ReplayButtonEnabled(action,MP3Setup.LyricsEnabled!=0,player->IsStream()))return false;
  controlsDirty=true;
  switch(action) {
    case Previous:if(!player->PrevCheck())mgr->Prev();player->Play();break;
    case SeekBack:player->SkipSeconds(-JUMPSIZE);break;
    case PlayPause:player->Pause();break;
    case mp3library::Stop:
      if(!RequestReplayMenu(ReplayMenuRequest::StopLibrary))return false;
      Hide();shown=true;player->StopAsync();
      break;
    case SeekForward:player->SkipSeconds(JUMPSIZE);break;
    case Next:mgr->Next();player->Play();break;
    case ViewPlayer:SelectReplayView(0);break;
    case ViewLyrics:SelectReplayView(1);break;
    case ViewCover:SelectReplayView(2);break;
    case Music:if(RequestReplayMenu(ReplayMenuRequest::Library))Hide();else return false;break;
    case Repeat:mgr->ToggleLoop();break;
    case Shuffle:mgr->ToggleShuffle();break;
    default:return false;
  }
  if(coverHint)coverHintTime.Set(8000);
  return true;
}

bool cMP3Control::ApplyReplayControl(int action)
{
#if APIVERSNUM > 20402
  cMutexLock lock;
  cControl *control=cControl::Control(lock);
#else
  cControl *control=cControl::Control();
#endif
  auto *mp3=dynamic_cast<cMP3Control*>(control);
  return mp3 && mp3->Active() && mp3->player->ModernArtwork() && mp3->ActivateControl(action);
}

void cMP3Control::SelectReplayView(int view)
{
  replayView=mp3library::InitialReplayView(view,false,-1,MP3Setup.LyricsEnabled!=0);
  if(MP3Setup.RememberReplayView) {
    MP3Setup.LastReplayView=replayView;
    if(auto *plugin=cPluginManager::GetPlugin(plugin_name))plugin->SetupStore("LastReplayView",replayView);
  }
  Hide();
  player->CoverOnly(replayView==2);
  // Reopen only after VDR has destroyed the menu that owns the OSD.
  shown=false;
}

void cMP3Control::CycleReplayView(void)
{
  SelectReplayView(mp3library::NextReplayView(replayView,MP3Setup.LyricsEnabled!=0));
}

bool cMP3Control::ModernReplayActive()
{
#if APIVERSNUM > 20402
  cMutexLock lock;
  cControl *control=cControl::Control(lock);
#else
  cControl *control=cControl::Control();
#endif
  auto *mp3=dynamic_cast<cMP3Control*>(control);
  return mp3 && mp3->Active() && mp3->player->ModernArtwork();
}

bool cMP3Control::ApplyReplayView(int view)
{
#if APIVERSNUM > 20402
  cMutexLock lock;
  cControl *control=cControl::Control(lock);
#else
  cControl *control=cControl::Control();
#endif
  auto *mp3=dynamic_cast<cMP3Control*>(control);
  if(!mp3 || !mp3->Active() || !mp3->player->ModernArtwork())return false;
  if(view<0){mp3->Hide();mp3->shown=false;}
  else mp3->SelectReplayView(view);
  return true;
}

std::vector<std::string> cMP3Control::WrappedLyrics(const std::string &line) const
{
  return mp3lyrics::Wrap(line,bw-modernInfoLeft-2*modernMargin,[&](const std::string &part){
    const int normal=modernBody->Width(part.c_str());
    return modernActive?std::max(normal,modernActive->Width(part.c_str())):normal;
  });
}

void cMP3Control::ScrollLyrics(int direction)
{
  if(!lastLyrics || lastLyrics->lyrics.kind!=mp3lyrics::Kind::Plain)return;
  const auto &lines=lastLyrics->lyrics.lines;
  if(lines.empty())return;
  lyricScroll=std::max(0,std::min(static_cast<int>(lines.size())-1,lyricScroll));
  if(direction>0) {
    const auto rows=WrappedLyrics(lines[lyricScroll].text);
    if(lyricRow+1<static_cast<int>(rows.size()))++lyricRow;
    else if(lyricScroll+1<static_cast<int>(lines.size())) {++lyricScroll;lyricRow=0;}
  } else if(lyricRow>0) --lyricRow;
  else if(lyricScroll>0) {
    --lyricScroll;
    lyricRow=static_cast<int>(WrappedLyrics(lines[lyricScroll].text).size())-1;
  }
}

bool cMP3Control::DrawLyrics(bool changed)
{
  std::uint64_t id=0;bool pending=false;
  const auto result=player->LyricsSnapshot(id,pending);
  if(id!=lastLyricsId) {lyricScroll=0;lyricRow=0;}
  const auto kind=result?result->lyrics.kind:mp3lyrics::Kind::Missing;
  if(kind!=mp3lyrics::Kind::Plain && lyricScrollFocus) {
    lyricScrollFocus=false;controlsDirty=true;changed=true;
  }
  const int cue=kind==mp3lyrics::Kind::Timed?result->lyrics.Active(player->PositionMs()):lyricScroll;
  if(!changed && id==lastLyricsId && result==lastLyrics && pending==lastLyricsPending && cue==lastCue && lyricRow==lastLyricRow)
    return false;
  lastLyricsId=id;lastLyrics=result;lastLyricsPending=pending;lastCue=cue;lastLyricRow=lyricRow;
  const int top=5*fh,bottom=bh-2*fh-fh/3-1;
  const int lines=(bottom-top+1)/fh;
  if(lines<1)return false;
  const tColor bg=modernBg,muted=0xFFB2B7BE,accent=0xFF75E6BD;
  osd->DrawRectangle(modernInfoLeft,top-fh,bw-1,bottom,bg);
  const char *source=result && result->origin==mp3lyrics::Origin::Online? "LRCLIB":
    result && result->origin!=mp3lyrics::Origin::None?tr("Local lyrics"):tr("Lyrics");
  std::string label=source;
  if(kind==mp3lyrics::Kind::Timed)label+="  /  "+std::string(tr("Synchronized"));
  if(kind==mp3lyrics::Kind::Plain)label+="  /  "+std::string(tr("Unsynchronized"))+
    (lyricScrollFocus?"  \xE2\x86\x91\xE2\x86\x93  /  OK":"  \xE2\x86\x91");
  const auto fitted=mp3library::FitReplayText(label,bw-modernInfoLeft-2*modernMargin,
    [&](const std::string &part){return modernBody->Width(part.c_str());});
  if(lyricScrollFocus)osd->DrawRectangle(modernInfoLeft,top-fh,bw-1,top-1,0xFFE0EAF0);
  osd->DrawText(modernInfoLeft+modernMargin,top-fh,fitted.c_str(),lyricScrollFocus?0xFF15232D:muted,clrTransparent,modernBody,bw-modernInfoLeft-2*modernMargin,fh);
  if(kind!=mp3lyrics::Kind::Timed && kind!=mp3lyrics::Kind::Plain) {
    const char *message=pending?tr("Loading lyrics..."):kind==mp3lyrics::Kind::Instrumental?
      tr("Instrumental"):result && result->online==mp3lyrics::OnlineOutcome::Unavailable?
      tr("Online lyrics unavailable"):result && result->online==mp3lyrics::OnlineOutcome::Mismatch?
      tr("Online lyrics did not match"):tr("No lyrics available");
    osd->DrawText(modernInfoLeft+modernMargin,top,message,muted,clrTransparent,modernBody,bw-modernInfoLeft-2*modernMargin,fh);
    return true;
  }
  const int count=static_cast<int>(result->lyrics.lines.size());
  int row=0;
  auto draw=[&](const std::string &text,bool active) {
    const int y=top+row*fh;
    if(active)osd->DrawRectangle(modernInfoLeft,y+fh/5,modernInfoLeft+std::max(2,modernMargin/4),y+4*fh/5,accent);
    const cFont *face=active && modernActive?modernActive:modernBody;
    const tColor color=active?accent:kind==mp3lyrics::Kind::Timed?0xFF858D96:clrWhite;
    osd->DrawText(modernInfoLeft+modernMargin,y,text.c_str(),color,clrTransparent,face,bw-modernInfoLeft-2*modernMargin,fh);
    ++row;
  };
  const bool timed=kind==mp3lyrics::Kind::Timed;
  const int first=std::max(0,timed?cue:lyricScroll);
  // Reserve only a few preceding rows so the current timed cue is always
  // visible, including when either neighboring cue wraps.
  if(timed && cue>0) {
    std::vector<std::string> previous;
    const auto budget=static_cast<std::size_t>(lines/3);
    for(int n=cue-1;n>=0 && previous.size()<budget;--n) {
      const auto wrapped=WrappedLyrics(result->lyrics.lines[n].text);
      for(auto i=wrapped.rbegin();i!=wrapped.rend() && previous.size()<budget;++i)previous.push_back(*i);
    }
    for(auto i=previous.rbegin();i!=previous.rend();++i)draw(*i,false);
  }
  for(int n=first;n<count && row<lines;++n) {
    const auto wrapped=WrappedLyrics(result->lyrics.lines[n].text);
    const int start=!timed && n==first?lyricRow:0;
    for(int i=start;i<static_cast<int>(wrapped.size()) && row<lines;++i)draw(wrapped[i],timed && n==cue);
  }
  return true;
}

void cMP3Control::DrawModern(const cMP3PlayInfo &mode,int index,int total,bool changed)
{
  const cFont *titleFont=modernTitle;
  const cFont *body=modernBody;
  const int margin=modernMargin,content=bw-2*margin;
  const int infoWidth=content-modernInfoLeft;
  const tColor bg=modernBg,muted=0xFFC1C8CE,accent=0xFF75E6BD;
  const auto text=[&](int y,const std::string &s,tColor color,const cFont *face,int height,int align=taLeft,bool full=false) {
    const int w=full?content:infoWidth;
    const auto fit=mp3library::FitReplayText(s,w,[&](const std::string &part){return face->Width(part.c_str());});
    osd->DrawText(margin+(full?0:modernInfoLeft),y,fit.c_str(),color,clrTransparent,face,w,height,align);
  };
  bool play=false,forward=false; int speed=0;
  GetReplayMode(play,forward,speed);
  if(changed) {
    osd->DrawRectangle(modernInfoLeft,0,bw-1,bh-2*fh-fh/3-1,bg);
    text(0,mode.Artist,muted,body,fh);
    const auto title=mp3lyrics::Wrap(mode.Title,infoWidth,[&](const std::string &part){return titleFont->Width(part.c_str());});
    const int titleHeight=titleFont->Height();
    if(!title.empty())text(fh,title[0],clrWhite,titleFont,titleHeight);
    if(title.size()>1)text(fh+titleHeight,title[1]+(title.size()>2?"\xE2\x80\xA6":""),clrWhite,titleFont,titleHeight);
    if(lyricsView && title.size()<=1 && mode.Album[0])text(3*fh,mode.Album,muted,body,fh);
    if(!lyricsView) {
      text(4*fh,mode.Album,clrWhite,body,fh);
      std::string detail;
      auto add=[&](const std::string &part) {
        if(part.empty())return;
        if(!detail.empty())detail+="  \xC2\xB7  ";
        detail+=part;
      };
      if(mode.Year>0)add(std::to_string(mode.Year));
      add(mode.Genre);
      if(mode.Disc>0)add(std::string(tr("Disc"))+" "+std::to_string(mode.Disc));
      if(mode.TrackNumber>0)add(std::string(tr("Track"))+" "+std::to_string(mode.TrackNumber));
      text(5*fh,detail,muted,body,fh);
      detail.clear();
      if(MP3Setup.ReplayAudioInfo) {
        add(mode.FileFormat);
        if(mode.SampleFreq>0)add(*cString::sprintf("%.1f kHz",mode.SampleFreq/1000.0));
        if(mode.Bitrate>0)add(*cString::sprintf("%d kbps",mode.Bitrate/1000));
        if(mode.Channels>0)add(*cString::sprintf("%d %s",mode.Channels,tr("Channels")));
        text(6*fh,detail,muted,body,fh);
      }
      if(MP3Setup.ReplayNextTrack && mode.NextTitle[0]) {
        const cString next=TitleArtist(mode.NextTitle,mode.NextArtist);
        text(7*fh,tr("Next track"),muted,body,fh);
        text(8*fh,*next,clrWhite,body,fh);
      }
    }
  }
  const bool lyricsChanged=lyricsView && DrawLyrics(changed);
  const bool flags=!lastMode || mode.Loop!=lastMode->Loop || mode.Shuffle!=lastMode->Shuffle || play!=lastPlaying;
  if(!statusActive && !jumpactive && !selecting && (changed || flags)) {
    osd->DrawRectangle(0,bh-2*fh,bw-1,bh-fh-1,bg);
    text(bh-2*fh,*cString::sprintf("%s   %d/%d%s%s",play?tr("Playing"):tr("Paused"),
      mode.Num,mode.MaxNum,mode.Loop?"   R":"",mode.Shuffle?"   S":""),muted,body,fh,taCenter,true);
  }
  if(changed || index!=lastIndex || total!=lastTotal) {
    const int barY=bh-2*fh-fh/3,barH=std::max(2,fh/10),knob=std::max(2,fh/9);
    osd->DrawRectangle(0,barY-knob,bw-1,barY+barH+knob,bg);
    osd->DrawRectangle(margin,barY,bw-margin-1,barY+barH-1,0xFF656B70);
    if(total>0 && index>0) {
      const int filled=static_cast<int>(static_cast<long long>(content)*std::min(index,total)/total);
      if(filled>0) {
        osd->DrawRectangle(margin,barY,margin+filled-1,barY+barH-1,accent);
        const int x=margin+filled-1,cy=barY+barH/2;
        osd->DrawEllipse(x-knob,cy-knob,x+knob,cy+knob,0xFF80F5EF);
      }
    }
    osd->DrawRectangle(0,bh-fh,bw-1,bh-1,bg);
    text(bh-fh,*cString::sprintf("%02d:%02d",index/60,index%60),clrWhite,body,fh,taLeft,true);
    if(total>0)text(bh-fh,*cString::sprintf("%02d:%02d",total/60,total%60),muted,body,fh,taRight,true);
  }
  const bool redrawControls=changed || flags || controlsDirty;
  if(redrawControls)DrawControls(osd,bw,bh,controlRow,controlFont?controlFont:body,play,mode.Loop,mode.Shuffle);
  if(changed || lyricsChanged || flags || redrawControls || index!=lastIndex || total!=lastTotal) osd->Flush();
  lastPlaying=play;
}
#endif

void cMP3Control::ShowProgress(bool open, bool bigWin)
{
  int index, total;

  if(player->GetIndex(index,total) && total>=0) {
    if(!visible && open) {
      HideStatus();
      #ifdef HAVE_MUSIC_LIBRARY
      modern=!bigWin && replayView!=2 && player->ModernArtwork() && OpenModern();
      if(modern && replayView==1 && MP3Setup.LyricsEnabled) {
        lyricsView=true;player->LyricsVisible(true,MP3Setup.PreferTimedLyrics!=0);
      }
      #endif
      if(modern) { bigWin=false; }
      else if(UseSkin()) {
        disp=Skins.Current()->DisplayReplay(false);
        if(!disp) return;
        bigWin=false;
        }
      else {
        int bt, bp;
        fw=font->Width(' ')*2;
        fh=font->Height();
        if(bigWin) {
          bw=Setup.OSDWidth;
          bh=Setup.OSDHeight;
          bt=0;
          bp=2*fh;
          rows=(bh-bp-fh/3)/fh;
          }
        else {
          bw=Setup.OSDWidth;
          bh=bp=2*fh;
          bt=Setup.OSDHeight-bh;
          rows=0;
          }
        bwc=bw/fw+1;
        //d(printf("mp3: bw=%d bh=%d bt=%d bp=%d bwc=%d rows=%d fw=%d fh=%d\n",
        //  bw,bh,bt,bp,bwc,rows,fw,fh))
        osd=cOsdProvider::NewOsd(Setup.OSDLeft,Setup.OSDTop+bt);
        if(!osd) return;
        if(bigWin) {
          tArea Areas[] = { { 0,0,bw-1,bh-bp-1,2 }, { 0,bh-bp,bw-1,bh-1,4 } };
          osd->SetAreas(Areas,sizeof(Areas)/sizeof(tArea));
          }
        else {
          tArea Areas[] = { { 0,0,bw-1,bh-1,4 } };
          osd->SetAreas(Areas,sizeof(Areas)/sizeof(tArea));
          }
        osd->DrawRectangle(0,0,bw-1,bh-1,clrGray50);
        osd->Flush();
        }
      ShowStatus(true);
      bigwin=bigWin;
      visible=true;
#if APIVERSNUM >= 10500
      SetNeedsFastResponse(true);
#else
      needsFastResponse=true;
#endif
      fliptime=listtime=0; flipint=0; flip=-1; top=lastTop=-1; lastIndex=lastTotal=-1;
      delete lastMode; lastMode=0;
      }

    cMP3PlayInfo *mode=new cMP3PlayInfo;
    bool valid=mgr->Info(-1,mode,modern);
    bool changed=(!lastMode || mode->Hash!=lastMode->Hash);
    if(changed) { d(printf("mp3-ctrl: mode change detected\n")) }

    if(valid) { // send progress to status monitor
      if(changed || mode->Loop!=lastMode->Loop || mode->Shuffle!=lastMode->Shuffle)
        cStatus::MsgReplaying(this,cString::sprintf("[%c%c] (%d/%d) %s",mode->Loop?'L':'.',mode->Shuffle?'S':'.',mode->Num,mode->MaxNum,*TitleArtist(mode->Title,mode->Artist)),mode->Filename[0]?mode->Filename:0,true);
      }

    #ifdef HAVE_MUSIC_LIBRARY
    if(visible && modern) {
      index/=framesPerSecond; total/=framesPerSecond;
      DrawModern(*mode,index,total,changed);
      lastIndex=index; lastTotal=total;
      delete lastMode; lastMode=mode;
      return;
    }
    #endif
    if(visible) { // refresh the OSD progress display
      bool flush=false;

      if(UseSkin()) {
        if(!statusActive) {
          if(total>0) disp->SetProgress(index,total);
          disp->SetCurrent(IndexToHMSF(index));
          disp->SetTotal(IndexToHMSF(total));
          bool Play, Forward;
          int Speed;
          if(GetReplayMode(Play,Forward,Speed)) 
            disp->SetMode(Play, Forward, Speed);
          flush=true;
          }
        }
      else {
        if(!selecting && changed && !statusActive) {
          Write(0,-2,CTAB,cString::sprintf("(%d/%d)",mode->Num,mode->MaxNum));
          flush=true;
          }

        if(!lastMode || mode->Loop!=lastMode->Loop) {
          if(mode->Loop) Write(-4,-1,0,"L",clrBlack,clrYellow);
          else Fill(-4,-1,2,1,clrGray50);
          flush=true;
          }
        if(!lastMode || mode->Shuffle!=lastMode->Shuffle) {
          if(mode->Shuffle) Write(-2,-1,0,"S",clrWhite,clrRed);
          else Fill(-2,-1,2,1,clrGray50);
          flush=true;
          }

        index/=framesPerSecond; total/=framesPerSecond;
        if(index!=lastIndex || total!=lastTotal) {
          if(total>0) {
            cProgressBar ProgressBar(bw-(CTAB+CTAB2)*fw,fh,index,total);
            osd->DrawBitmap(CTAB*fw,bh-fh,ProgressBar);
            }
          Write(0,-1,11,cString::sprintf(total?"%02d:%02d/%02d:%02d":"%02d:%02d",index/60,index%60,total/60,total%60));
          flush=true;
          }
        }

      if(!jumpactive) {
        bool doflip=false;
        if(UseSkin() && (!lastMode || mode->Loop!=lastMode->Loop || mode->Shuffle!=lastMode->Shuffle))
          doflip=true;
        if(!valid || changed) {
          fliptime=time(0); flip=0;
	  doflip=true;
	  }
        else if(time(0)>fliptime+flipint) {
	  fliptime=time(0);
	  flip++; if(flip>=MP3Setup.DisplayMode) flip=0;
          doflip=true;
	  }
        if(doflip) {
          cString buff;
          switch(flip) {
	    default:
	      flip=0;
	      // fall through
	    case 0:
	      buff=TitleArtist(mode->Title,mode->Artist);
	      flipint=6;
	      break;
	    case 1:
              if(mode->Album[0]) {
      	        buff=cString::sprintf(mode->Year>0?"from: %s (%d)":"from: %s",mode->Album,mode->Year);
	        flipint=4;
	        break;
	        }
              flip++;
              // fall through
	    case 2:
              if(mode->MaxBitrate>0)
                buff=cString::sprintf("%.1f kHz, %d-%d kbps, %s",mode->SampleFreq/1000.0,mode->Bitrate/1000,mode->MaxBitrate/1000,mode->SMode);
              else
                buff=cString::sprintf("%.1f kHz, %d kbps, %s",mode->SampleFreq/1000.0,mode->Bitrate/1000,mode->SMode);
	      flipint=3;
	      break;
	    }
          if(UseSkin()) {
            disp->SetTitle(cString::sprintf("[%c%c] (%d/%d) %s",mode->Loop?'L':'.',mode->Shuffle?'S':'.',mode->Num,mode->MaxNum,*buff));
            flush=true;
            }
          else {
            if(!statusActive) {
              DisplayInfo(buff);
              flush=true;
              }
            else { d(printf("mp3-ctrl: display info skip due to status active\n")) }
            }
          }
        }

      if(bigwin) {
        bool all=(top!=lastTop || changed);
        if(all || time(0)>listtime+2) {
          int num=(top>0 && mode->Num==lastMode->Num) ? top : mode->Num - rows/2;
          if(num+rows>mode->MaxNum) num=mode->MaxNum-rows+1;
          if(num<1) num=1;
          top=num;
          for(int i=0 ; i<rows && i<MAXROWS && num<=mode->MaxNum ; i++,num++) {
            cMP3PlayInfo pi;
            mgr->Info(num,&pi); if(!pi.Title[0]) break;
            cString buff=cString::sprintf("%d.\t%s",num,*TitleArtist(pi.Title,pi.Artist));
            int fg=clrWhite, bg=clrGray50;
            int hash=MakeHash(buff);
            if(num==mode->Num) { fg=clrBlack; bg=clrCyan; hash=(hash^77) + 23; }
            if(all || hash!=hashlist[i]) {
              const char *s=rindex(buff,'\t');
              if(s) {
                Write(5,i,bwc-5,s,fg,bg);
                buff.Truncate(s-buff);
                Write(0,i,5,buff,fg,bg);
                }
              else
                Write(0,i,bwc,buff,fg,bg);
              flush=true;
              hashlist[i]=hash;
              }
            }
          listtime=time(0); lastTop=top;
          }
        }

      if(flush) Flush();
      }

    lastIndex=index; lastTotal=total;
    delete lastMode; lastMode=mode;
    }
}

void cMP3Control::DisplayInfo(const char *s)
{
  if(s) Write(CTAB,-2,bwc-CTAB,s);
  else Fill(CTAB,-2,bwc-CTAB,1,clrGray50);
}

void cMP3Control::JumpDisplay(void)
{
  char buf[64];
  const char *j=trVDR("Jump: "), u=jumpsecs?'s':'m';
  if(!jumpmm) sprintf(buf,"%s- %c",  j,u);
  else        sprintf(buf,"%s%d- %c",j,jumpmm,u);
  if(UseSkin()) {
    disp->SetJump(buf);
    }
  else {
    DisplayInfo(buf);
    }
}

void cMP3Control::JumpProcess(eKeys Key)
{
 int n=Key-k0, d=jumpsecs?1:60;
  switch (Key) {
    case k0 ... k9:
      if(jumpmm*10+n <= lastTotal/d) jumpmm=jumpmm*10+n;
      JumpDisplay();
      break;
    case kBlue:
      jumpsecs=!jumpsecs;
      JumpDisplay();
      break;
    case kPlay:
    case kUp:
      jumpmm-=lastIndex/d;
      // fall through
    case kFastRew:
    case kFastFwd:
    case kLeft:
    case kRight:
      player->SkipSeconds(jumpmm*d * ((Key==kLeft || Key==kFastRew) ? -1:1));
      // fall through
    default:
      jumpactive=false;
      break;
    }

  if(!jumpactive) {
    if(jumphide) Hide();
    else if(UseSkin()) disp->SetJump(0);
    if(modern && lastMode) lastMode->Hash=-1;
    }
}

void cMP3Control::Jump(void)
{
  jumpmm=0; jumphide=jumpsecs=false;
  if(!visible) {
    ShowTimed(); if(!visible) return;
    jumphide=true;
    }
  JumpDisplay();
  jumpactive=true; fliptime=0; flip=-1;
}

eOSState cMP3Control::ProcessKey(eKeys Key)
{
  if(!player->Active()) return osEnd;

  if(timeoutShow && time(0)>timeoutShow) Hide();
#ifdef HAVE_MUSIC_LIBRARY
  if(coverHint && (coverHintTime.TimedOut() || !player->ModernArtwork()))
    HideCoverHint();
  // Remember whether the controls were hidden when this key arrived.
  // Automatic OSD reopening below must not turn a reveal key into an action.
  const bool coverWasHidden=replayView==2 && !coverHint && !visible;
  if(modern && !player->ModernArtwork()) Hide();
  if(!shown && player->ModernArtwork() && !visible && !Skins.IsOpen() && !cOsd::IsOpen()) {
    if(replayView!=2) ShowTimed();
    else ShowCoverHint();
    shown=replayView==2 || visible;
  }
#endif
  ShowProgress();
  ShowStatus(Key==kNone && !Skins.IsOpen());

  if(jumpactive && Key!=kNone) { JumpProcess(Key); return osContinue; }
#ifdef HAVE_MUSIC_LIBRARY
  DrawCoverControls();
  if(player->ModernArtwork() && !selecting && !jumpactive && !bigwin) {
    const int raw=static_cast<int>(Key);
    const int key=raw&~(k_Repeat|k_Release);
    const bool arrow=key==kLeft || key==kRight || key==kUp || key==kDown;
    if(arrow || key==kOk) {
      // Modern replay owns these keys even while its OSD is being rebuilt.
      // Releases and repeated OK must never execute a transport action.
      if((raw&k_Release) || (key==kOk && (raw&k_Repeat)))return osContinue;
      if(replayView==2 && coverWasHidden) {
        if(!coverHint)ShowCoverHint();
        if(coverHint)return osContinue;
      }
      if(modern || coverHint) {
        if(lyricScrollFocus) {
          if(key==kUp || key==kDown)ScrollLyrics(key==kUp?-1:1);
          else lyricScrollFocus=false; // OK/Left/Right returns to the saved button
          lastLyricRow=-1;controlsDirty=true;
        } else if(key==kUp && modern && lyricsView && controlFocus<6 && lastLyrics &&
                  lastLyrics->lyrics.kind==mp3lyrics::Kind::Plain) {
          // A third focus target above the transport row for plain lyrics.
          lyricScrollFocus=true;lastLyricRow=-1;controlsDirty=true;
        } else if(arrow) {
          controlFocus=mp3library::MoveReplayFocus(controlFocus,key==kLeft?-1:key==kRight?1:0,
            key==kUp?-1:key==kDown?1:0,MP3Setup.LyricsEnabled!=0,player->IsStream());
          controlsDirty=true;
        } else ActivateControl(controlFocus);
        if(coverHint){coverHintTime.Set(8000);DrawCoverControls();}
        else if(modern && visible)ShowProgress();
      } else if(key==kOk) {
        // Only unsupported graphical output uses the native action menu.
        if(RequestReplayMenu(ReplayMenuRequest::Actions))Hide();
      }
      return osContinue;
    }
  }
#endif

  // VDR key events combine the eKeys value with repeat/release bits.
  // Dispatch the combined integer code without discarding either flag.
  switch(static_cast<int>(Key)) {
    case kUp:
    case kUp|k_Repeat:
    case kNext:
    case kNext|k_Repeat:    
      mgr->Next(); player->Play();
      break;
    case kDown:
    case kDown|k_Repeat:
    case kPrev:
    case kPrev|k_Repeat:
      if(!player->PrevCheck()) mgr->Prev();
      player->Play();
      break;
    case kLeft:
    case kLeft|k_Repeat:
      if(bigwin) {
        if(top>0) { top-=rows; if(top<1) top=1; }
        break;
        }
      // fall through
    case kFastRew:
    case kFastRew|k_Repeat:
      if(!player->IsStream()) player->SkipSeconds(-JUMPSIZE);
      break;
    case kRight:
    case kRight|k_Repeat:
      if(bigwin) {
        if(top>0) top+=rows;
        break;
        }
      // fall through
    case kFastFwd:
    case kFastFwd|k_Repeat:
      if(!player->IsStream()) player->SkipSeconds(JUMPSIZE);
      break;
    case kRed:
      if(!player->IsStream()) Jump();
      break;
    case kGreen:
      if(lastMode) {
        if(time(0)>greentime) {
          if(lastMode->Loop || (!lastMode->Loop && !lastMode->Shuffle)) mgr->ToggleLoop();
          if(lastMode->Shuffle) mgr->ToggleShuffle();
          }
        else {
          if(!lastMode->Loop) mgr->ToggleLoop();
          else if(!lastMode->Shuffle) mgr->ToggleShuffle();
          else mgr->ToggleLoop();
          }
        greentime=time(0)+MULTI_TIMEOUT;
        }
      break;
    case kPlay:
      player->Play();
      break;
    case kPause:
    case kYellow:
      if(!player->IsStream()) player->Pause();
      break;
    case kStop:
#ifdef HAVE_MUSIC_LIBRARY
      if(player->ModernArtwork()) {
        ActivateControl(mp3library::Stop);
        return osContinue;
      }
#endif
      // fall through
    case kBlue:
      Hide();
      Stop();
      return osEnd;
    case kBack:
#ifdef HAVE_MUSIC_LIBRARY
      if(player->ModernArtwork()) {
        if(RequestReplayMenu(ReplayMenuRequest::Library))Hide();
        // osBack here would cause VDR to destroy the active control.
        return osContinue;
      }
#endif
      Hide();
      cRemote::CallPlugin(plugin_name);
      return osBack;

    case k0 ... k9:
      number=number*10+Key-k0;
      if(lastMode && number>0 && number<=lastMode->MaxNum) {
        if(!visible) ShowTimed(SELECTHIDE_TIMEOUT);
        else if(timeoutShow>0) timeoutShow=time(0)+SELECTHIDE_TIMEOUT;
        selecting=true; lastkeytime.Set(SELECT_TIMEOUT);
        char buf[32];
        if(UseSkin()) {
          snprintf(buf,sizeof(buf),"%s%d-/%d",trVDR("Jump: "),number,lastMode->MaxNum);
          disp->SetJump(buf);
          }
        else {
          snprintf(buf,sizeof(buf),"(%d-/%d)",number,lastMode->MaxNum);
          Write(0,-2,CTAB,buf);
          }
        Flush();
        break;
        }
      number=0; lastkeytime.Set();
      // fall through
    case kNone:
      if(selecting && lastkeytime.TimedOut()) {
        if(number>0) { mgr->Goto(number); player->Play();  }
        if(lastMode) lastMode->Hash=-1;
        number=0; selecting=false;
        if(UseSkin() && disp) disp->SetJump(0);
        }
      break;
#ifdef HAVE_MUSIC_LIBRARY
    case kInfo:
      if(!player->ModernArtwork() || selecting) return osUnknown;
      CycleReplayView();break;
    case kChanUp:
    case kChanUp|k_Repeat:
    case kChanDn:
    case kChanDn|k_Repeat:
      if(!modern || !lyricsView || !lastLyrics ||
         lastLyrics->lyrics.kind!=mp3lyrics::Kind::Plain) return osUnknown;
      ScrollLyrics((static_cast<int>(Key)&~k_Repeat)==kChanUp?-1:1);
      ShowProgress();break;
#endif
    case kOk:
#ifdef HAVE_MUSIC_LIBRARY
      if(player->ModernArtwork() && !selecting && !jumpactive) {
        if(RequestReplayMenu(ReplayMenuRequest::Actions))Hide();
        return osContinue;
      }
#endif
      if(time(0)>oktime || UseSkin()) {
        visible ? Hide() : ShowTimed();
        }
      else {
        if(visible && !bigwin) { Hide(); ShowProgress(true,true); }
        else { Hide(); ShowTimed(); }
        }
      oktime=time(0)+MULTI_TIMEOUT;
      ShowStatus(true);
      break;
    default:
      return osUnknown;
    }
  return osContinue;
}

// --- cMenuID3Info ------------------------------------------------------------

class cMenuID3Info : public cOsdMenu {
private:
  cOsdItem *Item(const char *name, const char *text);
  cOsdItem *Item(const char *name, const char *format, const float num);
  void Build(cSongInfo *info, const char *name);
public:
  cMenuID3Info(cSong *song);
  cMenuID3Info(cSongInfo *si, const char *name);
  virtual eOSState ProcessKey(eKeys Key);
  };

cMenuID3Info::cMenuID3Info(cSong *song)
:cOsdMenu(tr("ID3 information"),12)
{
  Build(song->Info(),song->Name());
}

cMenuID3Info::cMenuID3Info(cSongInfo *si, const char *name)
:cOsdMenu(tr("ID3 information"),12)
{
  Build(si,name);
}

void cMenuID3Info::Build(cSongInfo *si, const char *name)
{
  if(si) {
    Item(tr("Filename"),name);
    if(si->HasInfo() && si->Total>0) {
      char *buf=aprintf("%02d:%02d",si->Total/60,si->Total%60);
      Item(tr("Length"),buf);
      free(buf);
      Item(tr("Title"),si->Title);
      Item(tr("Artist"),si->Artist);
      Item(tr("Album"),si->Album);
      Item(tr("Year"),0,(float)si->Year);
      Item(tr("Samplerate"),"%.1f kHz",si->SampleFreq/1000.0);
      Item(tr("Bitrate"),"%.f kbit/s",si->Bitrate/1000.0);
      Item(trVDR("Channels"),0,(float)si->Channels);
      }
    Display();
    }
}

cOsdItem *cMenuID3Info::Item(const char *name, const char *format, const float num)
{
  cOsdItem *item;
  if(num>=0.0) {
    char *buf=aprintf(format?format:"%.f",num);
    item=Item(name,buf);
    free(buf);
    }
  else item=Item(name,"");
  return item;
}

cOsdItem *cMenuID3Info::Item(const char *name, const char *text)
{
  char *buf=aprintf("%s:\t%s",name,text?text:"");
  cOsdItem *item = new cOsdItem(buf,osBack);
  item->SetSelectable(false);
  free(buf);
  Add(item); return item;
}

eOSState cMenuID3Info::ProcessKey(eKeys Key)
{
  eOSState state = cOsdMenu::ProcessKey(Key);

  if(state==osUnknown) {
     switch(Key) {
       case kRed:
       case kGreen:
       case kYellow:
       case kBlue:   return osContinue;
       case kMenu:   return osEnd;
       default: break;
       }
     }
  return state;
}

// --- cMenuInstantBrowse -------------------------------------------------------

class cMenuInstantBrowse : public cMenuBrowse {
private:
  const char *selecttext, *alltext;
  virtual void SetButtons(void);
  virtual eOSState ID3Info(void);
public:
  cMenuInstantBrowse(cFileSource *Source, const char *Selecttext, const char *Alltext);
  virtual eOSState ProcessKey(eKeys Key);
  };

cMenuInstantBrowse::cMenuInstantBrowse(cFileSource *Source, const char *Selecttext, const char *Alltext)
:cMenuBrowse(Source,true,true,tr("Directory browser"),excl_br)
{
  selecttext=Selecttext; alltext=Alltext;
  SetButtons();
}

void cMenuInstantBrowse::SetButtons(void)
{
  SetHelp(selecttext, currentdir?tr("Parent"):0, currentdir?0:alltext, tr("ID3 info"));
  Display();
}

eOSState cMenuInstantBrowse::ID3Info(void)
{
  cFileObj *item=CurrentItem();
  if(item && item->Type()==otFile) {
    cSong *song=new cSong(item);
    cSongInfo *si;
    if(song && (si=song->Info())) {
      AddSubMenu(new cMenuID3Info(si,item->Path()));
      }
    delete song;
    }
  return osContinue;
}

eOSState cMenuInstantBrowse::ProcessKey(eKeys Key)
{
  eOSState state=cOsdMenu::ProcessKey(Key);
  if(state==osUnknown) {
     switch (Key) {
       case kYellow: lastselect=new cFileObj(source,0,0,otBase);
                     return osBack;
       default: break;
       }
     }
  if(state==osUnknown) state=cMenuBrowse::ProcessStdKey(Key,state);
  return state;
}

// --- cMenuPlayListItem -------------------------------------------------------

class cMenuPlayListItem : public cOsdItem {
  private:
  bool showID3;
  cSong *song;
public:
  cMenuPlayListItem(cSong *Song, bool showid3);
  cSong *Song(void) { return song; }
  virtual void Set(void);
  void Set(bool showid3);
  };

cMenuPlayListItem::cMenuPlayListItem(cSong *Song, bool showid3)
{
  song=Song;
  Set(showid3);
}

void cMenuPlayListItem::Set(bool showid3)
{
  showID3=showid3;
  Set();
}

void cMenuPlayListItem::Set(void)
{
  char *buffer;
  cSongInfo *si=showID3 ? song->Info() : 0;
  if(showID3 && si && si->Title)
    buffer=aprintf("%d.\t%s",song->Index()+1,*TitleArtist(si->Title,si->Artist));
  else
    buffer=aprintf("%d.\t<%s>",song->Index()+1,song->Name());
  SetText(buffer,false);
}

// --- cMenuPlayList ------------------------------------------------------

class cMenuPlayList : public cOsdMenu {
private:
  cPlayList *playlist;
  bool browsing, showid3;
  void Buttons(void);
  void Refresh(bool all = false);
  void Add(void);
  virtual void Move(int From, int To);
  eOSState Remove(void);
  eOSState ShowID3(void);
  eOSState ID3Info(void);
public:
  cMenuPlayList(cPlayList *Playlist);
  virtual eOSState ProcessKey(eKeys Key);
  };

cMenuPlayList::cMenuPlayList(cPlayList *Playlist)
:cOsdMenu(tr("Playlist editor"),4)
{
  browsing=showid3=false;
  playlist=Playlist;
  if(MP3Setup.EditorMode) showid3=true;

  cSong *mp3 = playlist->First();
  while(mp3) {
    cOsdMenu::Add(new cMenuPlayListItem(mp3,showid3));
    mp3 = playlist->cList<cSong>::Next(mp3);
    }
  Buttons(); Display();
}

void cMenuPlayList::Buttons(void)
{
  SetHelp(tr("Add"), showid3?tr("Filenames"):tr("ID3 names"), tr("Remove"), trVDR("Button$Mark"));
}

void cMenuPlayList::Refresh(bool all)
{
  cMenuPlayListItem *cur=(cMenuPlayListItem *)((all || Count()<2) ? First() : Get(Current()));
  while(cur) {
    cur->Set(showid3);
    cur=(cMenuPlayListItem *)Next(cur);
    }
}

void cMenuPlayList::Add(void)
{
  cFileObj *item=cMenuInstantBrowse::GetSelected();
  if(item) {
    Status(tr("Scanning directory..."));
    cInstantPlayList *newpl=new cInstantPlayList(item);
    if(newpl->Load()) {
      if(newpl->Count()) {
        if(newpl->Count()==1 || Interface->Confirm(tr("Add recursivly?"))) {
          cSong *mp3=newpl->First();
          while(mp3) {
            cSong *n=new cSong(mp3);
            if(Count()>0) {
              cMenuPlayListItem *current=(cMenuPlayListItem *)Get(Current());
              playlist->Add(n,current->Song());
              cOsdMenu::Add(new cMenuPlayListItem(n,showid3),true,current);
              }
            else {
              playlist->Add(n);
              cOsdMenu::Add(new cMenuPlayListItem(n,showid3),true);
              }
            mp3=newpl->cList<cSong>::Next(mp3);
            }
          playlist->Save();
          Refresh(); Display();
          }
        }
      else Error(tr("Empty directory!"));
      }
    else Error(tr("Error scanning directory!"));
    delete newpl;
    Status(0);
    }
}

void cMenuPlayList::Move(int From, int To)
{
  playlist->Move(From,To); playlist->Save();
  cOsdMenu::Move(From,To);
  Refresh(true); Display();
}

eOSState cMenuPlayList::ShowID3(void)
{
  showid3=!showid3;
  Buttons(); Refresh(true); Display();
  return osContinue;
}

eOSState cMenuPlayList::ID3Info(void)
{
  if(Count()>0) {
    cMenuPlayListItem *current = (cMenuPlayListItem *)Get(Current());
    AddSubMenu(new cMenuID3Info(current->Song()));
    }
  return osContinue;
}

eOSState cMenuPlayList::Remove(void)
{
  if(Count()>0) {
    cMenuPlayListItem *current = (cMenuPlayListItem *)Get(Current());
    if(Interface->Confirm(tr("Remove entry?"))) {
      playlist->Del(current->Song()); playlist->Save();
      cOsdMenu::Del(Current());
      Refresh(); Display();
      }
    }
  return osContinue;
}

eOSState cMenuPlayList::ProcessKey(eKeys Key)
{
  eOSState state = cOsdMenu::ProcessKey(Key);

  if(browsing && !HasSubMenu() && state==osContinue) { Add(); browsing=false; }

  if(state==osUnknown) {
     switch(Key) {
       case kOk:     return ID3Info();
       case kRed:    browsing=true;
                     return AddSubMenu(new cMenuInstantBrowse(MP3Sources.GetSource(),tr("Add"),tr("Add all")));
       case kGreen:  return ShowID3();
       case kYellow: return Remove();
       case kBlue:   Mark(); return osContinue;
       case kMenu:   return osEnd;
       default: break;
       }
     }
  return state;
}

// --- cPlaylistRename --------------------------------------------------------

class cPlaylistRename : public cOsdMenu {
private:
  static char *newname;
  const char *oldname;
  char data[64];
public:
  cPlaylistRename(const char *Oldname);
  virtual eOSState ProcessKey(eKeys Key);
  static const char *GetNewname(void) { return newname; }
  };

char *cPlaylistRename::newname = NULL;

cPlaylistRename::cPlaylistRename(const char *Oldname)
:cOsdMenu(tr("Rename playlist"), 15)
{
  free(newname); newname=0;

  oldname=Oldname;
  char *buf=aprintf("%s\t%s",tr("Old name:"),oldname);
  cOsdItem *old = new cOsdItem(buf,osContinue);
  old->SetSelectable(false);
  Add(old);
  free(buf);

  data[0]=0;
  Add(new cMenuEditStrItem( tr("New name"), data, sizeof(data)-1, tr(FileNameChars)),true);
}

eOSState cPlaylistRename::ProcessKey(eKeys Key)
{
  eOSState state = cOsdMenu::ProcessKey(Key);

  if (state == osUnknown) {
     switch (Key) {
       case kOk:     if(data[0] && strcmp(data,oldname)) newname=strdup(data);
                     return osBack;
       case kRed:
       case kGreen:
       case kYellow:
       case kBlue:   return osContinue;
       default: break;
       }
     }
  return state;
}

// --- cMenuMP3Item -----------------------------------------------------

class cMenuMP3Item : public cOsdItem {
  private:
  cPlayList *playlist;
  virtual void Set(void);
public:
  cMenuMP3Item(cPlayList *PlayList);
  cPlayList *List(void) { return playlist; }
  };

cMenuMP3Item::cMenuMP3Item(cPlayList *PlayList)
{
  playlist=PlayList;
  Set();
}

void cMenuMP3Item::Set(void)
{
  char *buffer=aprintf(" %s",playlist->BaseName());
  SetText(buffer,false);
}

// --- cMenuMP3 --------------------------------------------------------

class cMenuMP3 : public cOsdMenu {
private:
  cPlayLists *lists;
  bool renaming, sourcing, instanting;
  int buttonnum;
  eOSState Play(void);
  eOSState Edit(void);
  eOSState New(void);
  eOSState Delete(void);
  eOSState Rename(bool second);
  eOSState Source(bool second);
  eOSState Instant(bool second);
  void ScanLists(void);
  eOSState SetButtons(int num);
public:
  cMenuMP3(void);
  ~cMenuMP3(void);
  virtual eOSState ProcessKey(eKeys Key);
  };

cMenuMP3::cMenuMP3(void)
:cOsdMenu(tr("MP3"))
{
  renaming=sourcing=instanting=false;
  lists=new cPlayLists;
  ScanLists(); SetButtons(1);
  if(MP3Setup.MenuMode) Instant(false);
}

cMenuMP3::~cMenuMP3(void)
{
  delete lists;
}

eOSState cMenuMP3::SetButtons(int num)
{
  switch(num) {
    case 1:
      SetHelp(trVDR("Button$Edit"), tr("Source"), tr("Browse"), ">>");
      break;
    case 2:
      SetHelp("<<", trVDR("Button$New"), trVDR("Button$Delete"), tr("Rename"));
      break;
    }
  buttonnum=num; Display();
  return osContinue;
}

void cMenuMP3::ScanLists(void)
{
  Clear();
  Status(tr("Scanning playlists..."));
  bool res=lists->Load(MP3Sources.GetSource());
  Status(0);
  if(res) {
    cPlayList *plist=lists->First();
    while(plist) {
      Add(new cMenuMP3Item(plist));
      plist=lists->Next(plist);
      }
    }
  else Error(tr("Error scanning playlists!"));
}

eOSState cMenuMP3::Delete(void)
{
  if(Count()>0) {
    if(Interface->Confirm(tr("Delete playlist?")) &&
       Interface->Confirm(tr("Are you sure?")) ) {
      cPlayList *plist = ((cMenuMP3Item *)Get(Current()))->List();
      if(plist->Delete()) {
        lists->Del(plist);
        cOsdMenu::Del(Current());
        Display();
        }
      else Error(tr("Error deleting playlist!"));
      }
    }
  return osContinue;
}

eOSState cMenuMP3::New(void)
{
  cPlayList *plist=new cPlayList(MP3Sources.GetSource(),0,0);
  char name[32];
  int i=0;
  do {
    if(i) sprintf(name,"%s%d",tr("unnamed"),i++);
    else { strcpy(name,tr("unnamed")); i++; }
    } while(plist->TestName(name));

  if(plist->Create(name)) {
    lists->Add(plist);
    Add(new cMenuMP3Item(plist), true);

    isyslog("MP3: playlist %s added", plist->Name());
    return AddSubMenu(new cMenuPlayList(plist));
    }
  Error(tr("Error creating playlist!"));
  delete plist;
  return osContinue;
}

eOSState cMenuMP3::Rename(bool second)
{
  if(HasSubMenu() || Count() == 0) return osContinue;

  cPlayList *plist = ((cMenuMP3Item *)Get(Current()))->List();
  if(!second) {
    renaming=true;
    return AddSubMenu(new cPlaylistRename(plist->BaseName()));
    }
  renaming=false;
  const char *newname=cPlaylistRename::GetNewname();
  if(newname) {
    if(plist->Rename(newname)) {
      RefreshCurrent();
      DisplayCurrent(true);
      }
    else Error(tr("Error renaming playlist!"));
    }
  return osContinue;
}

eOSState cMenuMP3::Edit(void)
{
  if(HasSubMenu() || Count() == 0) return osContinue;

  cPlayList *plist = ((cMenuMP3Item *)Get(Current()))->List();
  if(!plist->Load()) Error(tr("Error loading playlist!"));
  else if(!plist->IsWinAmp()) {
    isyslog("MP3: editing playlist %s", plist->Name());
    return AddSubMenu(new cMenuPlayList(plist));
    }
  else Error(tr("Can't edit a WinAmp playlist!"));
  return osContinue;
}

eOSState cMenuMP3::Play(void)
{
  if(HasSubMenu() || Count() == 0) return osContinue;

  Status(tr("Loading playlist..."));
  cPlayList *newpl=new cPlayList(((cMenuMP3Item *)Get(Current()))->List());
  if(newpl->Load() && newpl->Count()) {
    isyslog("mp3: playback started with playlist %s", newpl->Name());
    cMP3Control::SetPlayList(newpl);
    if(MP3Setup.KeepSelect) { Status(0); return osContinue; }
    return osEnd;
    }
  Status(0);
  delete newpl;
  Error(tr("Error loading playlist!"));
  return osContinue;
}

eOSState cMenuMP3::Source(bool second)
{
  if(HasSubMenu()) return osContinue;

  if(!second) {
    sourcing=true;
    return AddSubMenu(new cMenuSource(&MP3Sources,tr("MP3 source")));
    }
  sourcing=false;
  cFileSource *src=cMenuSource::GetSelected();
  if(src) {
    MP3Sources.SetSource(src);
    ScanLists();
    Display();
    }
  return osContinue;
}

eOSState cMenuMP3::Instant(bool second)
{
  if(HasSubMenu()) return osContinue;

  if(!second) {
    instanting=true;
    return AddSubMenu(new cMenuInstantBrowse(MP3Sources.GetSource(),trVDR("Button$Play"),tr("Play all")));
    }
  instanting=false;
  cFileObj *item=cMenuInstantBrowse::GetSelected();
  if(item) {
    Status(tr("Building playlist..."));
    cInstantPlayList *newpl = new cInstantPlayList(item);
    if(newpl->Load() && newpl->Count()) {
      isyslog("mp3: playback started with instant playlist %s", newpl->Name());
      cMP3Control::SetPlayList(newpl);
      if(MP3Setup.KeepSelect) { Status(0); return Instant(false); }
      return osEnd;
      }
    Status(0);
    delete newpl;
    Error(tr("Error building playlist!"));
    }
  return osContinue;
}

eOSState cMenuMP3::ProcessKey(eKeys Key)
{
  eOSState state = cOsdMenu::ProcessKey(Key);

  if(!HasSubMenu() && state==osContinue) { // eval the return value from submenus
    if(renaming) return Rename(true);
    if(sourcing) return Source(true);
    if(instanting) return Instant(true);
    }

  if(state == osUnknown) {
    switch(Key) {
      case kOk:     return Play();
      case kRed:    return (buttonnum==1 ? Edit() : SetButtons(1)); 
      case kGreen:  return (buttonnum==1 ? Source(false) : New());
      case kYellow: return (buttonnum==1 ? Instant(false) : Delete());
      case kBlue:   return (buttonnum==1 ? SetButtons(2) : Rename(false));
      case kMenu:   return osEnd;
      default:      break;
      }
    }
  return state;
}

// --- PropagateImage ----------------------------------------------------------

void PropagateImage(const char *image)
{
  cPlugin *graphtft=cPluginManager::GetPlugin("graphtft");
  if(graphtft) graphtft->SetupParse("CoverImage",image ? image:"");
}

#ifdef HAVE_MUSIC_LIBRARY
// Native catalog preview. All database reads are submitted to the plugin-owned
// worker. Only VDR's main thread creates or changes OSD objects.
static bool LibraryPlayTracks(const std::vector<mp3library::Track> &tracks,int enqueue=-1,bool fromMenu=false)
{
  // Only path construction and in-memory queue operations on the OSD thread.
  // Filesystem and decoder validation is deferred to the player/scan workers.
  std::unique_ptr<cPlayList> playlist;
  for(const auto &track : tracks) {
    cFileSource *source=0;
    for(cFileSource *src=MP3Sources.First();src;src=MP3Sources.Next(src))
      if(!src->NeedsMount() && track.source==src->BaseDir()) { source=src; break; }
    std::string dir,name;
    if(!source || !mp3library::SplitTrackPath(track.path,dir,name)) return false;
    const char *subdir=dir.empty()?0:dir.c_str();
    if(!playlist) playlist.reset(new cPlayList(source,subdir,name.c_str()));
    std::unique_ptr<cSong> song(new cSong(source,subdir,name.c_str(),true));
    song->SetReplayGain(track.replayGain);
    song->SetCatalogTrackId(track.id);
    song->SetCatalogDisplay(track.title,track.artist,track.album,track.genre,track.disc,track.number,track.year);
    // The decoder publishes authoritative replay metadata once it starts.
    playlist->Add(song.release());
  }
  if(!playlist || !playlist->Count()) return false;
  cMP3Control::SetPlayList(playlist.release(),enqueue);
  if(fromMenu && MP3Setup.ModernReplay) {
    // Existing control may have been hidden by VDR while browsing.
    // Resume its selected view rather than replacing the audio control.
    cMP3Control::ApplyReplayView(-1);
  }
  return true;
}

// One plugin-owned worker, independent of the decoder and query workers.
// It survives closing a menu, so no OSD destructor ever joins a worker.
static mp3library::ReplayArtworkWorker libraryPreview;
#ifdef HAVE_MUSIC_SKINDESIGNER
static skindesignerapi::cPluginStructure musicSkin;
static bool musicSkinRegistered=false;
enum MusicSkinMenu { skinAlbums=0,skinTrackDetails=1 };
enum MusicSkinToken { tokenText=0,tokenCover=1,tokenTitle=2,tokenArtist=3 };
static void RegisterMusicSkin() {
  if(musicSkinRegistered) return;
  musicSkin.name="mp3";
  musicSkin.libskindesignerAPIVersion=LIBSKINDESIGNERAPIVERSION;
  for(int menu:{skinAlbums,skinTrackDetails}) {
    auto *tk=new skindesignerapi::cTokenContainer();
    tk->DefineStringToken("{menuitemtext}",tokenText);
    tk->DefineStringToken("{coverpath}",tokenCover);
    tk->DefineStringToken("{title}",tokenTitle);
    tk->DefineStringToken("{artist}",tokenArtist);
    musicSkin.RegisterMenu(menu,skindesignerapi::mtList,
      menu==skinAlbums?"albums.xml":"trackdetails.xml",tk);
  }
  musicSkinRegistered=skindesignerapi::SkindesignerAPI::RegisterPlugin(&musicSkin);
}
class cMusicSkinItem : public cOsdItem {
  skindesignerapi::cTokenContainer tokens;
  std::string title,artist,cover;
public:
  cMusicSkinItem(int menu,const std::string &text,const std::string &title,
                 const std::string &artist,bool selectable)
    :cOsdItem(text.c_str(),osUnknown,selectable),
     tokens(*musicSkin.GetMenuTokenContainer(menu)),title(title),artist(artist) {
    tokens.CreateContainers();
  }
  void SetCover(const std::string &path) { cover=path; }
  virtual void SetMenuItem(cSkinDisplayMenu *display,int index,bool current,bool selectable) {
    auto *skin=dynamic_cast<skindesignerapi::ISDDisplayMenu*>(display);
    if(skin) {
      tokens.Clear();
      tokens.AddStringToken(tokenText,Text());
      tokens.AddStringToken(tokenTitle,title.c_str());
      tokens.AddStringToken(tokenArtist,artist.c_str());
      tokens.AddStringToken(tokenCover,cover.c_str());
      if(skin->SetItemPlugin(&tokens,index,current,selectable)) return;
    }
    cOsdItem::SetMenuItem(display,index,current,selectable);
  }
};
#endif
class cMusicArtworkMenu : public cOsdMenu {
  int skinMenu=-1;
  int previewIndex=-1;
  std::uint64_t previewRequest=0;
  std::string previewSource,previewTrack;
protected:
  explicit cMusicArtworkMenu(const char *title):cOsdMenu(title) {}
  void UseArtworkSkin(int menu) {
    skinMenu=menu;
#ifdef HAVE_MUSIC_SKINDESIGNER
    SetMenuCategory(musicSkinRegistered && menu>=0?mcPlugin:mcUnknown);
#endif
  }
  bool ArtworkSkinAvailable() {
#ifdef HAVE_MUSIC_SKINDESIGNER
    return musicSkinRegistered && skinMenu>=0 &&
      dynamic_cast<skindesignerapi::ISDDisplayMenu*>(DisplayMenu());
#else
    return false;
#endif
  }
  cOsdItem *ArtworkItem(const std::string &text,const std::string &title,
                        const std::string &artist,bool selectable=true) {
#ifdef HAVE_MUSIC_SKINDESIGNER
    if(musicSkinRegistered && skinMenu>=0)
      return new cMusicSkinItem(skinMenu,text,title,artist,selectable);
#else
    (void)title; (void)artist;
#endif
    return new cOsdItem(text.c_str(),osUnknown,selectable);
  }
  void ClearPreview() {
    libraryPreview.Cancel(previewRequest);
#ifdef HAVE_MUSIC_SKINDESIGNER
    if(previewIndex>=0)
      if(auto *item=dynamic_cast<cMusicSkinItem*>(Get(previewIndex))) item->SetCover("");
#endif
    previewRequest=0; previewIndex=-1; previewSource.clear(); previewTrack.clear();
  }
  void RequestPreview(int index,const std::string &source,const std::string &relative) {
    if(!ArtworkSkinAvailable() || index<0 || source.empty() || relative.empty()) {
      ClearPreview(); return;
    }
    if(previewIndex==index && previewSource==source && previewTrack==relative) return;
    ClearPreview();
    // Match an existing configured local source without performing filesystem I/O.
    for(cFileSource *src=MP3Sources.First();src;src=MP3Sources.Next(src)) {
      if(!src->NeedsMount() && source==src->BaseDir()) {
        std::string dir,name;
        if(!mp3library::SplitTrackPath(relative,dir,name)) return;
        previewIndex=index; previewSource=source; previewTrack=relative;
        previewRequest=libraryPreview.SubmitPreview(src->RealBaseDir(),relative,"",true,source);
        return;
      }
    }
  }
public:
  virtual ~cMusicArtworkMenu() { libraryPreview.Cancel(previewRequest); }
  void DeliverPreview() {
    if(!previewRequest) return;
    mp3library::ReplayArtworkResult result;
    if(!libraryPreview.Take(previewRequest,result)) return;
    previewRequest=0;
#ifdef HAVE_MUSIC_SKINDESIGNER
    if(!HasSubMenu() && previewIndex>=0 && ArtworkSkinAvailable()) {
      if(auto *item=dynamic_cast<cMusicSkinItem*>(Get(previewIndex))) {
        item->SetCover(result.previewPath);
        Display();
      }
    }
#endif
  }
  virtual void Display() {
#ifdef HAVE_MUSIC_SKINDESIGNER
    if(!HasSubMenu() && ArtworkSkinAvailable()) {
      auto *skin=dynamic_cast<skindesignerapi::ISDDisplayMenu*>(DisplayMenu());
      skin->SetMenuCategory(mcPlugin);
      skin->SetPluginMenu(musicSkin.id,skinMenu,skindesignerapi::mtList,true);
    }
#endif
    cOsdMenu::Display();
  }
};

class cMenuPlaylistName : public cOsdMenu {
public:
  cMenuPlaylistName(char (&name)[256],const char *title,const char *button)
    :cOsdMenu(title,18) {
    Add(new cMenuEditStrItem(tr("Playlist name"),name,sizeof(name)));
    Add(new cOsdItem(button,osUser2));
  }
};

#ifdef HAVE_MUSIC_ONLINE_METADATA
struct MusicOnlineActions {
  std::function<bool(sqlite3_int64,bool,const std::string&,std::uint64_t,bool)> start;
  mp3library::NativeIdentificationWorker *worker=nullptr;
  std::function<bool(sqlite3_int64,std::uint64_t)> remove;
};
class cMenuOnlineAlbum : public cOsdMenu {
  const sqlite3_int64 trackId;
  const MusicOnlineActions actions;
  std::uint64_t revision=0;
  bool initialized=false,canRemove=false;
  std::map<int,std::string> choices;
  void Field(const char *label,const std::string &value){
    if(value.empty())return;
    std::string safe=value;
    for(char &ch:safe)if(static_cast<unsigned char>(ch)<32||ch==127)ch=' ';
    Add(new cOsdItem((std::string(label)+": "+safe).c_str(),osUnknown,false));
  }
public:
  cMenuOnlineAlbum(sqlite3_int64 id,const MusicOnlineActions &online)
    :cOsdMenu(tr("Online album information")),trackId(id),actions(online){Refresh(false);}
  void Refresh(bool display=true){
    const auto next=actions.worker->Revision();
    if(initialized&&revision==next)return;
    const auto view=actions.worker->View();
    revision=view.revision;initialized=true;
    using State=mp3library::Worker::State;
    Clear();choices.clear();canRemove=false;
    const bool ours=view.trackId==trackId;
    if(view.state.state==State::Running){
      Add(new cOsdItem(ours?tr("Album identification running"):tr("Another album identification running")));
    }else if(ours&&view.state.state!=State::Idle){
      const char *state=view.state.state==State::Complete?tr("Album identification complete"):
        view.state.state==State::Cancelled?tr("Album identification cancelled"):tr("Album identification failed");
      Add(new cOsdItem(state));
      Field(tr("Result"),view.state.detail);
      const auto &result=view.result;
      Field(tr("MusicBrainz release"),result.assignment.releaseMbid);
      if(result.status==mp3library::IdentificationStatus::Cached||
         result.status==mp3library::IdentificationStatus::Matched||
         result.status==mp3library::IdentificationStatus::Manual)
        Field(tr("Assignment"),result.assignment.kind==mp3library::AssignmentKind::Manual?tr("Manual"):tr("Automatic"));
      canRemove=actions.remove&&!result.evidence.empty()&&!result.assignment.releaseMbid.empty()&&
        (result.status==mp3library::IdentificationStatus::Cached||
         result.status==mp3library::IdentificationStatus::Matched||
         result.status==mp3library::IdentificationStatus::Manual||
         result.status==mp3library::IdentificationStatus::StaleManual);
      if(canRemove)Add(new cOsdItem(tr("1: Remove saved album assignment"),osUnknown,false));
      const auto &m=result.metadata;
      if(!m.releaseMbid.empty()){
        Field(tr("Metadata source"),"MusicBrainz");
        Field(tr("Online album"),m.title);
        Field(tr("Online artist"),m.artist);
        Field(tr("Release date"),m.releaseDate);
        Field(tr("Original release date"),m.firstReleaseDate);
        Field(tr("Album type"),m.primaryType);
        Field(tr("Country"),m.country);
        Field(tr("Label"),m.labels);
        Field(tr("MusicBrainz release group"),m.releaseGroupMbid);
      }
      if(result.status==mp3library::IdentificationStatus::Ambiguous||
         result.status==mp3library::IdentificationStatus::Probable){
        Field(tr("Candidates"),std::to_string(result.match.candidates.size()));
        Add(new cOsdItem(tr("Select a release and press OK"),osUnknown,false));
        for(const auto &candidate:result.match.candidates){
          std::string label;
          const auto it=result.candidateInfo.find(candidate.releaseMbid);
          if(it!=result.candidateInfo.end()){
            const auto &info=it->second.metadata;
            label=info.title;
            if(!info.releaseDate.empty())label+=" | "+info.releaseDate;
            if(!info.country.empty())label+=" | "+info.country;
            if(!info.labels.empty())label+=" | "+info.labels;
          }
          if(!label.empty())label+=" | ";
          label+=candidate.releaseMbid+" ("+std::to_string(candidate.score)+")";
          for(char &ch:label)if(static_cast<unsigned char>(ch)<32||ch==127)ch=' ';
          choices.emplace(Count(),candidate.releaseMbid);
          Add(new cOsdItem(label.c_str()));
        }
      }
    }else{
      Add(new cOsdItem(tr("Identify this album online")));
      Field(tr("Metadata source"),"MusicBrainz");
      Add(new cOsdItem(tr("Album title and artist are sent to MusicBrainz"),osUnknown,false));
      Add(new cOsdItem(tr("Local music files remain unchanged"),osUnknown,false));
    }
    SetHelp(view.state.state!=State::Running?tr("Identify"):nullptr,
      view.state.state!=State::Running?tr("Review matches"):nullptr,
      ours&&view.state.state==State::Running?tr("Cancel"):nullptr,
      view.state.state!=State::Running?tr("Refresh metadata"):nullptr);
    if(display)Display();
  }
  virtual bool NeedsFastResponse() override{
    return actions.worker->Running()||actions.worker->Revision()!=revision;
  }
  virtual eOSState ProcessKey(eKeys Key){
    if(Key==k1){
      if(canRemove&&!actions.worker->Running()&&Interface->Confirm(tr("Remove saved album assignment?"))){
        if(!actions.remove(trackId,revision))SetStatus(tr("Identification not started"));
        else Refresh();
      }
      return osContinue;
    }
    if(Key==kRed||Key==kGreen||Key==kBlue){
      if(!actions.worker->Running()){
        if(!actions.start(trackId,Key==kGreen,"",0,Key==kBlue))SetStatus(tr("Identification not started"));
        else Refresh();
      }
      return osContinue;
    }
    if(Key==kOk){
      const auto chosen=choices.find(Current());
      if(chosen!=choices.end()&&!actions.worker->Running()){
        if(Interface->Confirm(tr("Use this MusicBrainz release?"))){
          if(!actions.start(trackId,false,chosen->second,revision,false))
            SetStatus(tr("Identification not started"));
          else Refresh();
        }
      }
      return osContinue;
    }
    if(Key==kYellow){
      if(actions.worker->View().trackId==trackId&&actions.worker->Running()){
        actions.worker->Cancel();SetStatus(tr("Cancellation requested"));
      }
      return osContinue;
    }
    return cOsdMenu::ProcessKey(Key);
  }
};
#endif

class cMenuMusicTrack : public cMusicArtworkMenu {
  mp3library::Track track;
  const bool favoritesSupported,playlistsSupported;
  const sqlite3_int64 playlistId;
#ifdef HAVE_MUSIC_ONLINE_METADATA
  MusicOnlineActions online;
  int onlineIndex=-1;
#endif
  char playlistName[256]={0};
  std::function<bool(mp3library::PlaylistEdit,sqlite3_int64,sqlite3_int64,const std::string&)> editPlaylist;
  std::function<bool(sqlite3_int64,bool)> editFavorite;
  void Buttons() {
    SetHelp(playlistsSupported?tr("Add to playlist"):0,favoritesSupported?(track.favorite?tr("Remove favorite"):tr("Add favorite")):0,
            playlistId?tr("Remove from playlist"):0,tr("Play"));
  }
  void Field(const char *label,const std::string &value) {
    if(!value.empty()) Add(ArtworkItem(std::string(label)+": "+value,track.title,track.artist,false));
  }
public:
  cMenuMusicTrack(const mp3library::Track &track,bool supports,bool playlists,sqlite3_int64 pid,
                   std::function<bool(sqlite3_int64,bool)> edit,
                   std::function<bool(mp3library::PlaylistEdit,sqlite3_int64,sqlite3_int64,const std::string&)> editList
#ifdef HAVE_MUSIC_ONLINE_METADATA
                   ,const MusicOnlineActions &onlineActions
#endif
                   )
    :cMusicArtworkMenu(tr("Track details")),track(track),favoritesSupported(supports),playlistsSupported(playlists),
     playlistId(pid),editPlaylist(editList),editFavorite(edit) {
#ifdef HAVE_MUSIC_ONLINE_METADATA
    online=onlineActions;
#endif
    UseArtworkSkin(1);
    const std::string title=track.title.empty()?track.path:track.title;
    Add(ArtworkItem(std::string(tr("Title"))+": "+title,title,track.artist));
    Field(tr("Artist"),track.artist);
    Field(tr("Album"),track.album);
    Field(tr("Album artist"),track.albumArtist);
    Field(tr("Genre"),track.genre);
    if(track.disc>0) Field(tr("Disc"),std::to_string(track.disc));
    if(track.number>0) Field(tr("Track"),std::to_string(track.number));
    if(track.year>0) Field(tr("Year"),std::to_string(track.year));
    if(track.durationMs>0) {
      const sqlite3_int64 seconds=track.durationMs/1000;
      Field(tr("Duration"),std::to_string(seconds/60)+":"+
            (seconds%60<10?"0":"")+std::to_string(seconds%60));
    }
    Field(tr("Source"),track.source);
    Field(tr("File"),track.path);
#ifdef HAVE_MUSIC_ONLINE_METADATA
    if(online.worker&&online.start){
      onlineIndex=Count();
      Add(ArtworkItem(tr("Online album information"),track.title,track.artist));
    }
#endif
    Buttons();
  }
  virtual void Display() {
    if(!HasSubMenu() && Count()) RequestPreview(0,track.source,track.path);
    cMusicArtworkMenu::Display();
  }
#ifdef HAVE_MUSIC_ONLINE_METADATA
  void DeliverIdentification(){
    if(HasSubMenu())
      if(auto *menu=dynamic_cast<cMenuOnlineAlbum*>(SubMenu()))menu->Refresh();
  }
  bool IdentificationFastResponse(){
    if(HasSubMenu())
      if(auto *menu=dynamic_cast<cMenuOnlineAlbum*>(SubMenu()))return menu->NeedsFastResponse();
    return false;
  }
#endif
  bool ApplyFavorite(const mp3library::FavoriteResult &result) {
    if(result.id!=track.id) return false;
    if(result.playlist) {
      SetStatus(result.ok?tr("Playlist saved"):result.error.c_str());
      return true;
    }
    if(result.ok) {
      track.favorite=result.favorite;
      Buttons();
      SetStatus(track.favorite?tr("Favorite saved"):tr("Favorite removed"));
    } else SetStatus(result.error.c_str());
    return true;
  }
  virtual eOSState ProcessKey(eKeys Key) {
    if(HasSubMenu()) {
      eOSState state=cOsdMenu::ProcessKey(Key);
      if(state==osUser2) {
        CloseSubMenu();
        SetStatus(editPlaylist(mp3library::PlaylistEdit::Append,0,track.id,playlistName)?
                  tr("Saving playlist..."):tr("Playlist edit busy"));
        return osContinue;
      }
      return state;
    }
#ifdef HAVE_MUSIC_ONLINE_METADATA
    if(onlineIndex>=0&&(Key==k0||(Key==kOk&&Current()==onlineIndex))){
      ClearPreview();
      return AddSubMenu(new cMenuOnlineAlbum(track.id,online));
    }
#endif
    if(Key==kRed && playlistsSupported)
      return AddSubMenu(new cMenuPlaylistName(playlistName,tr("Add to playlist"),tr("Save playlist")));
    if(Key==kYellow && playlistId) {
      SetStatus(editPlaylist(mp3library::PlaylistEdit::Remove,playlistId,track.id,"")?
                tr("Saving playlist..."):tr("Playlist edit busy"));
      return osContinue;
    }
    if(Key==kGreen && favoritesSupported) {
      SetStatus(editFavorite(track.id,!track.favorite)?tr("Saving favorite..."):tr("Favorite edit busy"));
      return osContinue;
    }
    if(Key==kBlue || Key==kOk) {
      if(LibraryPlayTracks({track},-1,true)) {
        if(MP3Setup.ModernReplay || !MP3Setup.KeepSelect) return osEnd;
        SetStatus(tr("Playback queued"));
      } else SetStatus(tr("Catalog source unavailable"));
      return osContinue;
    }
    return cOsdMenu::ProcessKey(Key);
  }
};

// Keep the input buffer alive for the whole edit menu. The actual query is
// submitted by the parent, never executed by the text editor.
class cMenuMusicSearch : public cOsdMenu {
  char (&term)[256];
public:
  explicit cMenuMusicSearch(char (&value)[256])
    :cOsdMenu(tr("Search music"),18),term(value) {
    Add(new cMenuEditStrItem(tr("Search term"),term,sizeof(term)));
    Add(new cOsdItem(tr("Start search"),osUser1));
  }
};

class cMenuMusicLibrary : public cMusicArtworkMenu {
  typedef mp3library::Query Query;
  typedef mp3library::QueryResult Result;
  typedef mp3library::Worker ScanWorker;
public:
  enum { PageSize=100 };
  struct View {
    Query query; std::string title;
    int cursor=0;
    sqlite3_int64 trackId=0;
    mp3library::Group group;
    bool groupSelected=false,cover=false;
  };
  struct ReturnContext {
    std::string db;
    View view;
    std::vector<View> history;
    bool valid=false;
  };
  static ReturnContext &PlaybackContext() {
    static ReturnContext context;
    return context;
  }
  static ReturnContext &BrowseContext() {
    static ReturnContext context;
    return context;
  }
  static bool RequestBrowse(const ReturnContext &context) {
    if(!RequestReplayMenu(ReplayMenuRequest::Browse))return false;
    BrowseContext()=context;
    return true;
  }
private:
  const std::string db;
  mp3library::QueryWorker &worker;
  cMenuMusicLibrary *&active;
  std::function<bool(bool)> startScan;
  ScanWorker &scanWorker;
  mp3library::FavoriteWorker &favoriteWorker;
#ifdef HAVE_MUSIC_ONLINE_METADATA
  MusicOnlineActions online;
#endif
  bool reloadFavorites=false;
  std::vector<View> history;
  View view;
  Result rows;
  std::uint64_t request=0;
  // Test-only opt-in: baseline retains VDR's original idle wait for A/B measurements.
  const char *const timingMode=getenv("VDR_MP3_TEST_OSD_TIMING");
  const bool traceTiming=timingMode && (!strcmp(timingMode,"baseline") || !strcmp(timingMode,"fast"));
  const bool baselineTiming=traceTiming && !strcmp(timingMode,"baseline");
  std::int64_t lastKeyNs=0,queryKeyNs=0,submitNs=0;
  bool home=true,hasNext=false,albumPlayback=false,closeAfterPlayback=false;
  char searchTerm[256]={0},playlistName[256]={0};
  sqlite3_int64 editPlaylistId=0,restoreTrackId=0;
  mp3library::PlaylistEdit playlistAction=mp3library::PlaylistEdit::Create;

  void RememberSelection() {
    view.cursor=std::max(0,Current());
    view.trackId=0;view.groupSelected=false;
    const auto index=static_cast<std::size_t>(view.cursor);
    if(view.query.kind==Query::Kind::Tracks && index<rows.tracks.size())
      view.trackId=rows.tracks[index].id;
    else if(index<rows.groups.size()) {
      view.group=rows.groups[index];view.groupSelected=true;
    }
  }
  ReturnContext Context() const {
    ReturnContext context;
    context.db=db;context.view=view;context.history=history;context.valid=!home;
    return context;
  }
  bool RequestCoverView(View next,std::vector<View> previous) {
    if(!MP3Setup.ModernReplay || !cOsdProvider::SupportsTrueColor())return false;
    next.cover=true;
    ReturnContext context;
    context.db=db;context.view=std::move(next);context.history=std::move(previous);context.valid=true;
    return RequestBrowse(context);
  }
  void RememberPlaybackContext() {
    if(home)return;
    RememberSelection();
    auto &context=PlaybackContext();
    context=Context();
  }
  void CancelQuery() {
    worker.Cancel(request);
    request=0; albumPlayback=false;
  }
  void Home(bool display=true) {
    CancelQuery(); ClearPreview(); UseArtworkSkin(-1);
    home=true; hasNext=false; reloadFavorites=false; restoreTrackId=0; history.clear(); rows=Result();
    Clear(); SetTitle(tr("Music library"));
    Add(new cOsdItem(tr("Artists")));
    Add(new cOsdItem(tr("Albums")));
    Add(new cOsdItem(tr("Genres")));
    Add(new cOsdItem(tr("All tracks")));
    Add(new cOsdItem(tr("Search music")));
    Add(new cOsdItem(tr("Favorites")));
    Add(new cOsdItem(tr("Music playlists")));
    if(cMP3Control::ModernReplayActive())Add(new cOsdItem(tr("Return to playback")));
    SetHelp(tr("Scan"),tr("Full scan"),tr("Cancel scan"),tr("Scan status"));
    if(display) Display();
  }
  void Load(bool display=true) {
    CancelQuery(); ClearPreview(); UseArtworkSkin(-1);
    home=false; hasNext=false; reloadFavorites=false; rows=Result();
    view.query.limit=PageSize+1;
    Clear(); SetTitle(view.title.c_str());
    view.query.traceTiming=traceTiming;
    queryKeyNs=lastKeyNs;
    submitNs=traceTiming?mp3library::QueryMonotonicNs():0;
    request=worker.Submit(db,view.query);
    Add(new cOsdItem(request?tr("Loading music library..."):tr("Cannot start library query"),osUnknown,false));
    SetHelp(0,0,tr("Refresh"),0);
    if(display)Display();
  }
  void Open(Query::Kind kind,const char *title) {
    view=View(); view.query.kind=kind; view.title=title; Load();
  }
  void Search() {
    std::string term=searchTerm;
    const auto first=term.find_first_not_of(" \t\r\n");
    if(first==std::string::npos) {
      SetStatus(tr("Enter a search term"));
      return;
    }
    term=term.substr(first,term.find_last_not_of(" \t\r\n")-first+1);
    view=View(); view.query.kind=Query::Kind::Tracks; view.query.search=term;
    view.title=std::string(tr("Search results"))+": "+term;
    Load();
  }
  void OpenGroup(const mp3library::Group &group) {
    Query next;
    switch(view.query.kind) {
      case Query::Kind::Playlists: next.playlistId=group.id; break;
      case Query::Kind::Artists: next.artist=group.name; break;
      case Query::Kind::Genres: next.genre=group.name; break;
      case Query::Kind::Albums:
        next.source=group.source; next.album=group.name;
        next.albumArtist=group.artist; next.exactAlbumArtist=true; break;
      default: return;
    }
    RememberSelection();
    history.push_back(view);
    view=View(); view.query=next; view.title=group.name; Load();
  }
  void PlayAlbum(const mp3library::Group &group) {
    CancelQuery();
    Query query;
    query.kind=view.query.kind==Query::Kind::Playlists?Query::Kind::PlaylistPlayback:Query::Kind::AlbumPlayback;
    query.playlistId=group.id;
    query.source=group.source; query.album=group.name;
    query.albumArtist=group.artist; query.exactAlbumArtist=true;
    request=worker.Submit(db,query);
    albumPlayback=request!=0;
    SetStatus(albumPlayback?(query.playlistId?tr("Preparing playlist..."):tr("Preparing album...")):tr("Cannot start library query"));
  }
  void ShowScanStatus() {
    const ScanWorker::Snapshot state=scanWorker.Status();
    const char *label=tr("Scan idle");
    switch(state.state) {
      case ScanWorker::State::Idle: break;
      case ScanWorker::State::Running: label=tr("Scan running"); break;
      case ScanWorker::State::Complete: label=tr("Scan complete"); break;
      case ScanWorker::State::Cancelled: label=tr("Scan cancelled"); break;
      case ScanWorker::State::Failed: label=tr("Scan incomplete"); break;
    }
    std::string message=label;
    if(!state.detail.empty()) message+=": "+state.detail;
    SetStatus(message.c_str());
  }
public:
  cMenuMusicLibrary(const std::string &path,mp3library::QueryWorker &reader,
                    cMenuMusicLibrary *&menu,std::function<bool(bool)> scan,ScanWorker &scanner,
                    mp3library::FavoriteWorker &favorites
#ifdef HAVE_MUSIC_ONLINE_METADATA
                    ,const MusicOnlineActions &onlineActions
#endif
                    ,const ReturnContext *restore=nullptr
                    )
    :cMusicArtworkMenu(tr("Music library")),db(path),worker(reader),active(menu),startScan(scan),scanWorker(scanner),favoriteWorker(favorites) {
    active=this;
#ifdef HAVE_MUSIC_ONLINE_METADATA
    online=onlineActions;
#endif
    if(restore && restore->valid && restore->db==db) {
      view=restore->view;view.cover=false;history=restore->history;Load(false);
    } else Home(false);
  }
  virtual ~cMenuMusicLibrary() {
    CancelQuery();
    if(active==this) active=nullptr;
  }
  // VDR's native menu response hint shortens its input wait only while an
  // asynchronous query is outstanding. Results are still delivered by the
  // existing main-thread completion dispatcher, never by querying SQLite here.
  virtual bool NeedsFastResponse() override {
#ifdef HAVE_MUSIC_ONLINE_METADATA
    if(HasSubMenu())
      if(auto *detail=dynamic_cast<cMenuMusicTrack*>(SubMenu()))
        if(detail->IdentificationFastResponse())return true;
#endif
    return closeAfterPlayback || cMusicArtworkMenu::NeedsFastResponse() || (!baselineTiming && request!=0 && !HasSubMenu());
  }
  void FavoriteChanged(const mp3library::FavoriteResult &result) {
    if(result.playlist) {
      if(result.ok && !home && (view.query.kind==Query::Kind::Playlists || view.query.playlistId))
        reloadFavorites=true;
      if(HasSubMenu()) {
        auto *detail=dynamic_cast<cMenuMusicTrack*>(SubMenu());
        if(detail) detail->ApplyFavorite(result);
      } else if(reloadFavorites) Load();
      else SetStatus(result.ok?tr("Playlist saved"):result.error.c_str());
      return;
    }
    if(result.ok) {
      for(auto &track:rows.tracks) if(track.id==result.id) track.favorite=result.favorite;
      if(!home && (view.query.favoritesOnly || (request && !albumPlayback)))
        reloadFavorites=true;
    }
    if(HasSubMenu()) {
      auto *detail=dynamic_cast<cMenuMusicTrack*>(SubMenu());
      if(detail) detail->ApplyFavorite(result);
    } else if(reloadFavorites) Load();
  }
  // Called on the VDR main thread for a completed worker event only.
  void Deliver() {
    if(!request) return;
    if(albumPlayback) {
      Result album;
      if(!worker.Take(request,album)) return;
      request=0; albumPlayback=false;
      if(album.ok && LibraryPlayTracks(album.tracks,-1,true)) {
        if(MP3Setup.ModernReplay) {RememberPlaybackContext();closeAfterPlayback=true;}
        else SetStatus(view.query.kind==Query::Kind::Playlists?tr("Playlist queued"):tr("Album queued"));
      }
      else SetStatus(album.error.empty()?tr("Catalog source unavailable"):album.error.c_str());
      return;
    }
    if(!worker.Take(request,rows)) return;
    const auto received=traceTiming?mp3library::QueryMonotonicNs():0;
    request=0;
    ClearPreview();
    UseArtworkSkin(rows.ok && view.query.kind==Query::Kind::Albums?0:-1);
    Clear();
    const bool restoringPlaylistTrack=restoreTrackId>0;
    if(!rows.ok) {
      Add(new cOsdItem(tr("Music library unavailable; scan first"),osUnknown,false));
      if(!rows.error.empty()) Add(new cOsdItem(rows.error.c_str(),osUnknown,false));
    } else if(view.query.kind==Query::Kind::Tracks) {
      hasNext=rows.tracks.size()>PageSize;
      for(std::size_t i=0;i<rows.tracks.size() && i<PageSize;++i) {
        const auto &track=rows.tracks[i];
        std::string text=track.title.empty()?track.path:track.title;
        if(!track.artist.empty()) text+=" - "+track.artist;
        Add(new cOsdItem(text.c_str()),restoreTrackId>0 && restoreTrackId==track.id);
      }
      restoreTrackId=0;
    } else {
      hasNext=rows.groups.size()>PageSize;
      for(std::size_t i=0;i<rows.groups.size() && i<PageSize;++i) {
        const auto &group=rows.groups[i];
        std::string text=group.name;
        if(!group.artist.empty()) text+=" - "+group.artist;
        text+=" ("+std::to_string(group.count)+")";
        Add(ArtworkItem(text,group.name,group.artist));
      }
    }
    if(!Count()) Add(new cOsdItem(tr("No entries"),osUnknown,false));
    if(rows.ok && Count()>0 && !restoringPlaylistTrack && (view.trackId>0 || view.groupSelected)) {
      int selected=std::min(view.cursor,Count()-1);
      if(view.trackId>0) {
        for(int i=0;i<Count() && static_cast<std::size_t>(i)<rows.tracks.size();++i)
          if(rows.tracks[i].id==view.trackId){selected=i;break;}
      } else if(view.groupSelected) {
        for(int i=0;i<Count() && static_cast<std::size_t>(i)<rows.groups.size();++i) {
          const auto &g=rows.groups[i],&saved=view.group;
          if(g.id==saved.id && g.name==saved.name && g.artist==saved.artist && g.source==saved.source){selected=i;break;}
        }
      }
      SetCurrent(Get(selected));
    }
    view.trackId=0;view.groupSelected=false;
    const char *play=0;
    if(rows.ok && view.query.kind==Query::Kind::Tracks && !rows.tracks.empty()) play=tr("Play");
    if(rows.ok && view.query.kind==Query::Kind::Albums && !rows.groups.empty()) play=tr("Play album");
    if(rows.ok && view.query.kind==Query::Kind::Playlists && !rows.groups.empty()) play=tr("Play playlist");
    if(rows.ok && view.query.kind==Query::Kind::Playlists) SetStatus(tr("0: Playlist options"));
    if(rows.ok && view.query.playlistId) SetStatus(tr("0: Track options"));
    SetHelp(view.query.offset>0?tr("Previous page"):0,hasNext?tr("Next page"):0,tr("Refresh"),play);
    Display();
    if(traceTiming) {
      const auto displayed=mp3library::QueryMonotonicNs();
      fprintf(stderr,"MP3_OSD_TIMING %llu %lld %lld %lld %lld %lld %lld %lld\n",
              (unsigned long long)rows.id,(long long)queryKeyNs,(long long)submitNs,
              (long long)rows.startedNs,(long long)rows.finishedNs,(long long)rows.publishedNs,
              (long long)received,(long long)displayed);
    }
  }
  void UpdateAlbumPreview() {
    if(!home && rows.ok && view.query.kind==Query::Kind::Albums && Current()>=0 &&
       Current()<PageSize && static_cast<std::size_t>(Current())<rows.groups.size()) {
      const auto &album=rows.groups[Current()];
      RequestPreview(Current(),album.source,album.artworkTrack);
    } else ClearPreview();
  }
  virtual void Display() {
    cMusicArtworkMenu::Display();
    if(!HasSubMenu()) UpdateAlbumPreview();
  }
#ifdef HAVE_MUSIC_ONLINE_METADATA
  void DeliverIdentification(){
    if(HasSubMenu())
      if(auto *detail=dynamic_cast<cMenuMusicTrack*>(SubMenu()))detail->DeliverIdentification();
  }
#endif
  void DeliverArtwork() {
    if(HasSubMenu()) {
      if(auto *detail=dynamic_cast<cMenuMusicTrack*>(SubMenu())) detail->DeliverPreview();
    } else DeliverPreview();
  }
  virtual eOSState ProcessKey(eKeys Key) {
    // Worker completion cannot delete VDR's current menu. Propagate
    // osEnd through its parent at the next ordinary VDR dispatch.
    if(closeAfterPlayback)return osEnd;
    if(traceTiming && Key!=kNone) lastKeyNs=mp3library::QueryMonotonicNs();
    if(HasSubMenu()) {
      const eOSState state=cOsdMenu::ProcessKey(Key);
      if(state==osEnd && MP3Setup.ModernReplay)RememberPlaybackContext();
      if(state==osUser3 || state==osUser4) {
        CloseSubMenu();
        playlistAction=state==osUser3?mp3library::PlaylistEdit::Create:mp3library::PlaylistEdit::Rename;
        if(state==osUser3) { playlistName[0]=0; editPlaylistId=0; }
        return AddSubMenu(new cMenuPlaylistName(playlistName,tr("Playlist name"),tr("Save playlist")));
      }
      if(state==osUser5 || state==osUser6 || state==osUser7) {
        CloseSubMenu();
        bool accepted=false;
        if(state==osUser5) {
          if(Interface->Confirm(tr("Delete playlist?")))
            accepted=favoriteWorker.SubmitPlaylist(db,mp3library::PlaylistEdit::Delete,editPlaylistId,0,"");
          else return osContinue;
        } else if(Current()>=0 && static_cast<std::size_t>(Current())<rows.tracks.size()) {
          const int index=Current();
          accepted=favoriteWorker.SubmitPlaylist(db,state==osUser6?mp3library::PlaylistEdit::MoveUp:
            mp3library::PlaylistEdit::MoveDown,view.query.playlistId,rows.tracks[index].id,"");
          if(accepted) {
            restoreTrackId=rows.tracks[index].id;
            if(state==osUser6 && index==0 && view.query.offset>0) view.query.offset-=PageSize;
            if(state==osUser7 && index==PageSize-1 && hasNext) view.query.offset+=PageSize;
          }
        }
        SetStatus(accepted?tr("Saving playlist..."):tr("Playlist edit busy"));
        return osContinue;
      }
      if(state==osUser2) {
        CloseSubMenu();
        SetStatus(favoriteWorker.SubmitPlaylist(db,playlistAction,editPlaylistId,0,playlistName)?tr("Saving playlist..."):tr("Playlist edit busy"));
        return osContinue;
      }
      if(state==osUser1) {
        CloseSubMenu();
        Search();
        return osContinue;
      }
      if(!HasSubMenu() && reloadFavorites) { Load(); return osContinue; }
      return state;
    }
    if(Key==kBack && !home) {
      if(history.empty()) Home();
      else {
        const auto previous=history.back();
        auto parents=history;parents.pop_back();
        if(previous.cover && RequestCoverView(previous,parents))return osEnd;
        view=previous;view.cover=false;history=std::move(parents);Load();
      }
      return osContinue;
    }
    const int previous=Current();
    eOSState state=cOsdMenu::ProcessKey(Key);
    if(Current()!=previous) UpdateAlbumPreview();
    if(state!=osUnknown) return state;
    if(home) {
      switch(Key) {
        case kOk:
          switch(Current()) {
            case 0: Open(Query::Kind::Artists,tr("Artists")); break;
            case 1: {
              View albums;albums.query.kind=Query::Kind::Albums;albums.title=tr("Albums");
              if(RequestCoverView(albums,{}))return osEnd;
              Open(Query::Kind::Albums,tr("Albums")); break;
            }
            case 2: Open(Query::Kind::Genres,tr("Genres")); break;
            case 3: Open(Query::Kind::Tracks,tr("All tracks")); break;
            case 4: return AddSubMenu(new cMenuMusicSearch(searchTerm));
            case 5: view=View(); view.query.favoritesOnly=true; view.title=tr("Favorites"); Load(); break;
            case 6: Open(Query::Kind::Playlists,tr("Music playlists")); break;
            case 7: cMP3Control::ApplyReplayView(-1);return osEnd;
            default: break;
          }
          return osContinue;
        case kRed:
        case kGreen:
          if(startScan(Key==kGreen)) SetStatus(tr("Scan started"));
          else SetStatus(tr("Scan not started"));
          return osContinue;
        case kYellow: scanWorker.Cancel(); SetStatus(tr("Cancellation requested")); return osContinue;
        case kBlue: ShowScanStatus(); return osContinue;
        default: return state;
      }
    }
    switch(Key) {
      case k0:
        if(rows.ok && view.query.kind==Query::Kind::Albums) {
          RememberSelection();
          if(RequestCoverView(view,history))return osEnd;
        }
        if(rows.ok && rows.supportsPlaylists && view.query.kind==Query::Kind::Playlists) {
          cOsdMenu *options=new cOsdMenu(tr("Playlist options"));
          options->Add(new cOsdItem(tr("New playlist"),osUser3));
          if(Current()>=0 && static_cast<std::size_t>(Current())<rows.groups.size()) {
            editPlaylistId=rows.groups[Current()].id;
            strn0cpy(playlistName,rows.groups[Current()].name.c_str(),sizeof(playlistName));
            options->Add(new cOsdItem(tr("Rename playlist"),osUser4));
            options->Add(new cOsdItem(tr("Delete playlist"),osUser5));
          }
          return AddSubMenu(options);
        }
        if(rows.ok && view.query.playlistId && Current()>=0 && static_cast<std::size_t>(Current())<rows.tracks.size()) {
          cOsdMenu *options=new cOsdMenu(tr("Track options"));
          options->Add(new cOsdItem(tr("Move up"),osUser6));
          options->Add(new cOsdItem(tr("Move down"),osUser7));
          return AddSubMenu(options);
        }
        return osContinue;
      case kRed:
        if(view.query.offset>0) { view.query.offset-=PageSize; view.trackId=0;view.groupSelected=false;Load(); }
        return osContinue;
      case kGreen:
        if(hasNext && view.query.offset<=INT_MAX-PageSize) { view.query.offset+=PageSize; view.trackId=0;view.groupSelected=false;Load(); }
        return osContinue;
      case kYellow: Load(); return osContinue;
      case kBlue:
        if(rows.ok && Current()>=0 && Current()<PageSize) {
          const std::size_t i=static_cast<std::size_t>(Current());
          if(view.query.kind==Query::Kind::Tracks && i<rows.tracks.size()) {
            if(LibraryPlayTracks({rows.tracks[i]},-1,true)) {
              if(MP3Setup.ModernReplay)RememberPlaybackContext();
              if(MP3Setup.ModernReplay || !MP3Setup.KeepSelect) return osEnd;
              SetStatus(tr("Playback queued"));
            } else SetStatus(tr("Catalog source unavailable"));
          } else if((view.query.kind==Query::Kind::Albums || view.query.kind==Query::Kind::Playlists) && i<rows.groups.size())
            PlayAlbum(rows.groups[i]);
        }
        return osContinue;
      case kOk:
        if(rows.ok && Current()>=0 && Current()<PageSize) {
          const std::size_t i=static_cast<std::size_t>(Current());
          if(view.query.kind==Query::Kind::Tracks && i<rows.tracks.size()) {
            ClearPreview();
            return AddSubMenu(new cMenuMusicTrack(rows.tracks[i],rows.supportsFavorites,rows.supportsPlaylists,view.query.playlistId,
              [this](sqlite3_int64 id,bool favorite){return favoriteWorker.Submit(db,id,favorite);},
              [this](mp3library::PlaylistEdit action,sqlite3_int64 pid,sqlite3_int64 tid,const std::string &name){
                return favoriteWorker.SubmitPlaylist(db,action,pid,tid,name);
              }
#ifdef HAVE_MUSIC_ONLINE_METADATA
              ,online
#endif
              ));
          }
          if(view.query.kind!=Query::Kind::Tracks && i<rows.groups.size()) {
            if(view.query.kind==Query::Kind::Artists) {
              View albums;albums.query.kind=Query::Kind::Albums;albums.query.artist=rows.groups[i].name;
              albums.title=rows.groups[i].name;
              RememberSelection();
              auto parents=history;parents.push_back(view);
              if(RequestCoverView(albums,std::move(parents)))return osEnd;
            }
            OpenGroup(rows.groups[i]);
          }
        }
        return osContinue;
      default: return state;
    }
  }
};

// The native cover browser owns the OSD only as a top-level VDR object.
// The ordinary cOsdMenu is closed first by the deferred plugin request.
// Reuse the same library query and focused artwork workers; no additional
// database connection, image dependency, background thread or periodic polling.
class cAlbumCoverBrowser : public cOsdObject {
  using View=cMenuMusicLibrary::View;
  using Context=cMenuMusicLibrary::ReturnContext;
  using Query=mp3library::Query;
  using Result=mp3library::QueryResult;
  Context context;
  mp3library::QueryWorker &worker;
  cAlbumCoverBrowser *&active;
  Result rows;
  std::uint64_t queryId=0,artId=0;
  bool preparing=false,closeAfterPlayback=false,hasNext=false;
  int width=0,height=0,margin=0,lineHeight=0,coverSize=0;
  std::unique_ptr<cOsd> osd;
  std::unique_ptr<cFont> body,title;
  std::unique_ptr<cImage> cover;
  std::string message;
  int Count() const { return std::min(int(rows.groups.size()),int(cMenuMusicLibrary::PageSize)); }
  const mp3library::Group *Selected() const {
    return context.view.cursor>=0 && context.view.cursor<Count()?&rows.groups[context.view.cursor]:nullptr;
  }
  void Remember() {
    if(const auto *album=Selected()) {
      context.view.group=*album;context.view.groupSelected=true;
    }
  }
  void CancelArtwork() {
    libraryPreview.Cancel(artId);artId=0;cover.reset();
  }
  void RequestArtwork() {
    CancelArtwork();
    if(const auto *album=Selected()) {
      for(cFileSource *src=MP3Sources.First();src;src=MP3Sources.Next(src)) {
        if(!src->NeedsMount() && album->source==src->BaseDir()) {
          artId=libraryPreview.SubmitPixels(src->RealBaseDir(),album->artworkTrack,album->source);
          break;
        }
      }
    }
  }
  void Load() {
    worker.Cancel(queryId);CancelArtwork();
    rows=Result();preparing=false;hasNext=false;
    context.view.query.limit=cMenuMusicLibrary::PageSize+1;
    queryId=worker.Submit(context.db,context.view.query);
    message=queryId?tr("Loading music library..."):tr("Cannot start library query");
    Draw();
  }
  void Text(int x,int y,int w,int h,const std::string &value,tColor color,const cFont *font,int align=taLeft) {
    if(w<=0 || h<=0)return;
    const auto fit=mp3library::FitReplayText(value,w,[&](const std::string &s){return font->Width(s.c_str());});
    osd->DrawText(x,y,fit.c_str(),color,clrTransparent,font,w,h,align);
  }
  void Draw() {
    if(!osd)return;
    const tColor bg=0xFF13232C,accent=0xFF80F5EF,muted=0xFFC1C8CE;
    osd->DrawRectangle(0,0,width-1,height-1,bg);
    const int top=margin+title->Height()+margin;
    Text(margin,margin,width-2*margin,title->Height(),context.view.title,clrWhite,title.get());
    const int x=margin+coverSize+margin*2,available=width-x-margin;
    osd->DrawRectangle(margin,top,margin+coverSize-1,top+coverSize-1,0xFF233B45);
    if(cover)osd->DrawImage(cPoint(margin,top),*cover);
    else Text(margin,top+coverSize/2-lineHeight/2,coverSize,lineHeight,
      artId?tr("Loading cover..."):tr("No cover available"),muted,body.get(),taCenter);
    if(const auto *album=Selected()) {
      Text(margin,top+coverSize+margin,coverSize,lineHeight,album->name,clrWhite,body.get());
      Text(margin,top+coverSize+margin+lineHeight,coverSize,lineHeight,album->artist,muted,body.get());
      Text(margin,top+coverSize+margin+2*lineHeight,coverSize,lineHeight,
           std::string(tr("Tracks"))+": "+std::to_string(album->count),muted,body.get());
    }
    const int visible=std::max(1,(height-top-3*lineHeight-margin)/lineHeight);
    const int first=std::max(0,std::min(context.view.cursor-visible/2,std::max(0,Count()-visible)));
    cStatus::MsgOsdClear();cStatus::MsgOsdTitle(context.view.title.c_str());
    for(int i=first;i<Count() && i<first+visible;++i) {
      const auto &album=rows.groups[i];
      std::string label=album.name;
      if(!album.artist.empty())label+=" - "+album.artist;
      const int y=top+(i-first)*lineHeight;
      const bool selected=i==context.view.cursor;
      if(selected) {
        osd->DrawRectangle(x,y,width-margin-1,y+lineHeight-2,0xFF174741);
        osd->DrawRectangle(x,y,x+std::max(2,margin/5),y+lineHeight-2,accent);
      }
      Text(x+margin/2,y,available-margin/2,lineHeight,label,selected?accent:clrWhite,body.get());
      cStatus::MsgOsdItem(label.c_str(),i-first);
      if(selected)cStatus::MsgOsdCurrentItem(label.c_str());
    }
    if(!message.empty())Text(x,top+visible*lineHeight,available,lineHeight,message,muted,body.get());
    const std::string footer=std::string("OK: ")+tr("Tracks")+"   /   "+tr("Blue")+": "+tr("Play album")+"   /   0: "+
      (context.view.query.artist.empty()?tr("Albums"):tr("All tracks"));
    Text(margin,height-2*lineHeight-margin,width-2*margin,lineHeight,footer,muted,body.get());
    std::string pages=std::string(tr("Red"))+": "+tr("Previous page")+"   /   "+tr("Green")+": "+tr("Next page")+"   /   "+tr("Yellow")+": "+tr("Refresh");
    Text(margin,height-lineHeight-margin,width-2*margin,lineHeight,pages,muted,body.get());
    cStatus::MsgOsdHelpKeys(context.view.query.offset>0?tr("Previous page"):nullptr,hasNext?tr("Next page"):nullptr,tr("Refresh"),tr("Play album"));
    osd->Flush();
  }
  bool OpenList(bool tracks) {
    Context next=context;
    if(tracks) {
      Remember();next=context;
      if(const auto *album=Selected()) {
        next.history.push_back(context.view);
        next.view=View();
        next.view.query.source=album->source;next.view.query.album=album->name;
        next.view.query.albumArtist=album->artist;next.view.query.exactAlbumArtist=true;
        next.view.title=album->name;
      } else return false;
    } else {
      Remember();next=context;next.view.cover=false;
      if(!next.view.query.artist.empty()) {
        next.view.query.kind=Query::Kind::Tracks;
        next.view.query.offset=0;next.view.cursor=0;next.view.groupSelected=false;
      }
    }
    return cMenuMusicLibrary::RequestBrowse(next);
  }
public:
  cAlbumCoverBrowser(const Context &saved,mp3library::QueryWorker &reader,cAlbumCoverBrowser *&owner)
    :context(saved),worker(reader),active(owner) {}
  ~cAlbumCoverBrowser() override {
    worker.Cancel(queryId);CancelArtwork();
    if(active==this){active=nullptr;cStatus::MsgOsdClear();}
  }
  bool Open() {
    int w=0,h=0;double aspect=1;
    cDevice::PrimaryDevice()->GetOsdSize(w,h,aspect);
    const int left=std::max(0,Setup.OSDLeft),top=std::max(0,Setup.OSDTop);
    width=std::min(Setup.OSDWidth,w-left)&~7;height=std::min(Setup.OSDHeight,h-top);
    if(width<320 || height<240)return false;
    margin=std::max(8,height/32);
    body.reset(cFont::CreateFont("DejaVu Sans:Book",std::max(12,height/29)));
    title.reset(cFont::CreateFont("DejaVu Sans:Bold",std::max(16,height/19)));
    if(!body || !title)return false;
    lineHeight=std::max(body->Height()+margin/2,16);
    coverSize=std::min({512,width*2/5,height-title->Height()-4*margin-5*lineHeight});
    if(coverSize<100 || width-coverSize-4*margin<100)return false;
    osd.reset(cOsdProvider::NewOsd(left,top));
    tArea area={0,0,width-1,height-1,32};
    if(!osd || osd->CanHandleAreas(&area,1)!=oeOk || osd->SetAreas(&area,1)!=oeOk || !osd->IsTrueColor()){
      osd.reset();return false;
    }
    active=this;
    return true;
  }
  void Show() override { Load(); }
  bool NeedsFastResponse() override { return closeAfterPlayback || queryId!=0 || artId!=0; }
  void Deliver() {
    if(!queryId)return;
    Result result;
    if(!worker.Take(queryId,result))return;
    queryId=0;
    if(preparing) {
      preparing=false;
      if(result.ok && LibraryPlayTracks(result.tracks,-1,true)) {
        Remember();cMenuMusicLibrary::PlaybackContext()=context;
        closeAfterPlayback=true;return;
      }
      message=result.error.empty()?tr("Catalog source unavailable"):result.error;Draw();return;
    }
    rows=std::move(result);
    hasNext=rows.ok && rows.groups.size()>cMenuMusicLibrary::PageSize;
    context.view.cursor=std::max(0,std::min(context.view.cursor,Count()-1));
    if(context.view.groupSelected) {
      const auto &saved=context.view.group;
      for(int i=0;i<Count();++i) {
        const auto &g=rows.groups[i];
        if(g.name==saved.name && g.artist==saved.artist && g.source==saved.source){context.view.cursor=i;break;}
      }
    }
    message=rows.ok?(Count()?"":tr("No entries")):tr("Music library unavailable; scan first");
    RequestArtwork();Draw();
  }
  void DeliverArtwork() {
    if(!artId)return;
    mp3library::ReplayArtworkResult result;
    if(!libraryPreview.Take(artId,result))return;
    artId=0;cover.reset();
    if(result.pixels.size()==512u*512u*4u) {
      // VDR 2.6.0 has DrawImage but not DrawScaledImage. Resample the
      // already decoded bounded buffer once at delivery; never on key ticks.
      std::vector<tColor> pixels(std::size_t(coverSize)*coverSize);
      for(int y=0;y<coverSize;++y)for(int x=0;x<coverSize;++x) {
        const auto *p=&result.pixels[4*((y*512/coverSize)*512+x*512/coverSize)];
        pixels[std::size_t(y)*coverSize+x]=(tColor(p[3])<<24)|(tColor(p[2])<<16)|(tColor(p[1])<<8)|tColor(p[0]);
      }
      cover.reset(new cImage(cSize(coverSize,coverSize),pixels.data()));
    }
    Draw();
  }
  eOSState ProcessKey(eKeys Key) override {
    if(closeAfterPlayback)return osEnd;
    const int raw=static_cast<int>(Key),key=raw&~(k_Repeat|k_Release);
    if(raw&k_Release)return osContinue;
    if(key==kNone)return osContinue;
    if(key==kBack) {
      Context next=context;
      if(next.history.empty())next.valid=false;
      else {next.view=next.history.back();next.history.pop_back();}
      return cMenuMusicLibrary::RequestBrowse(next)?osEnd:osContinue;
    }
    if(queryId)return osContinue;
    if(key==k0 && !(raw&k_Repeat))return OpenList(false)?osEnd:osContinue;
    if(key==kOk && !(raw&k_Repeat))return OpenList(true)?osEnd:osContinue;
    if(key==kUp || key==kDown || key==kLeft || key==kRight) {
      const int next=context.view.cursor+(key==kUp||key==kLeft?-1:1);
      if(next>=0 && next<Count()){context.view.cursor=next;Remember();RequestArtwork();Draw();}
      return osContinue;
    }
    if(key==kRed && context.view.query.offset>0) {
      context.view.query.offset-=cMenuMusicLibrary::PageSize;context.view.cursor=0;context.view.groupSelected=false;Load();
    } else if(key==kGreen && hasNext && context.view.query.offset<=INT_MAX-cMenuMusicLibrary::PageSize) {
      context.view.query.offset+=cMenuMusicLibrary::PageSize;context.view.cursor=0;context.view.groupSelected=false;Load();
    } else if(key==kYellow) {Remember();Load();}
    else if(key==kBlue && !(raw&k_Repeat)) {
      if(const auto *album=Selected()) {
        Query play;play.kind=Query::Kind::AlbumPlayback;
        play.source=album->source;play.album=album->name;play.albumArtist=album->artist;play.exactAlbumArtist=true;
        queryId=worker.Submit(context.db,play);preparing=queryId!=0;
        message=preparing?tr("Preparing album..."):tr("Cannot start library query");Draw();
      }
    }
    return osContinue;
  }
};

// A real native cursor/OK menu, rather than a key hint pretending to be
// navigation. No replay control is destroyed when a menu closes.
class cMenuReplayActions : public cOsdMenu {
  std::vector<int> actions;
  void Choice(const char *label,int action) {
    actions.push_back(action);Add(new cOsdItem(label));
  }
public:
  cMenuReplayActions():cOsdMenu(tr("Playback menu")) {
    Choice(tr("Previous track"),mp3library::Previous);Choice(tr("Rewind"),mp3library::SeekBack);
    Choice(tr("Play / Pause"),mp3library::PlayPause);Choice(tr("Stop"),mp3library::Stop);
    Choice(tr("Forward"),mp3library::SeekForward);Choice(tr("Next track"),mp3library::Next);
    Choice(tr("Now Playing"),mp3library::ViewPlayer);
    if(MP3Setup.LyricsEnabled)Choice(tr("Lyrics"),mp3library::ViewLyrics);
    Choice(tr("Cover only"),mp3library::ViewCover);Choice(tr("Choose music"),mp3library::Music);
    Choice(tr("Repeat"),mp3library::Repeat);Choice(tr("Shuffle"),mp3library::Shuffle);
    Choice(tr("Return to playback"),-1);
  }
  eOSState ProcessKey(eKeys Key) override {
    const auto state=cOsdMenu::ProcessKey(Key);
    if(state!=osUnknown || Key!=kOk)return state;
    const int row=Current();
    if(row<0 || static_cast<std::size_t>(row)>=actions.size())return osContinue;
    const int action=actions[row];
    if(action<0)cMP3Control::ApplyReplayView(-1);
    else cMP3Control::ApplyReplayControl(action);
    return osEnd;
  }
};

class cMenuMP3Root : public cOsdMenu {
  const std::string db;
  mp3library::QueryWorker &reader;
  cMenuMusicLibrary *&active;
  std::function<bool(bool)> startScan;
  mp3library::Worker &scanner;
  mp3library::FavoriteWorker &favorites;
#ifdef HAVE_MUSIC_ONLINE_METADATA
  MusicOnlineActions online;
#endif
public:
  cMenuMP3Root(const std::string &path,mp3library::QueryWorker &query,
               cMenuMusicLibrary *&menu,std::function<bool(bool)> scan,mp3library::Worker &worker,
               mp3library::FavoriteWorker &edits
#ifdef HAVE_MUSIC_ONLINE_METADATA
               ,const MusicOnlineActions &onlineActions
#endif
               )
    :cOsdMenu(tr("MP3")),db(path),reader(query),active(menu),startScan(scan),scanner(worker),favorites(edits) {
    #ifdef HAVE_MUSIC_ONLINE_METADATA
    online=onlineActions;
    #endif
    Add(new cOsdItem(tr("Music library")));
    Add(new cOsdItem(tr("Classic browser and playlists")));
  }
  virtual eOSState ProcessKey(eKeys Key) {
    if(HasSubMenu()) return cOsdMenu::ProcessKey(Key);
    eOSState state=cOsdMenu::ProcessKey(Key);
    if(state==osUnknown && Key==kOk) {
      if(Current()==0) return AddSubMenu(new cMenuMusicLibrary(db,reader,active,startScan,scanner,favorites
#ifdef HAVE_MUSIC_ONLINE_METADATA
        ,online
#endif
        ));
      if(Current()==1) return AddSubMenu(new cMenuMP3);
    }
    return state;
  }
};
#endif // HAVE_MUSIC_LIBRARY

// --- cPluginMP3 --------------------------------------------------------------

static const char *DESCRIPTION    = trNOOP("A versatile audio player");
static const char *MAINMENUENTRY  = "MP3";

class cPluginMp3 : public cPlugin {
private:
#ifdef HAVE_MUSIC_LIBRARY
  std::string libraryDb;
#ifdef HAVE_MUSIC_ONLINE_COVERS
  std::string onlineCoverCache;
  mp3library::Worker coverMaintenance;
  bool OnlineConfigured() const;
  void ApplyOnlineSettings();
  bool ClearOnlineCovers();
#endif
  mp3library::Worker libraryWorker;
#ifdef HAVE_MUSIC_ONLINE_METADATA
  std::string enrichmentDb;
  mp3library::NativeIdentificationWorker identificationWorker;
  bool StartAlbumIdentification(sqlite3_int64 id,bool review=false,const std::string &selection="",std::uint64_t revision=0,bool refresh=false,bool remove=false);
#endif
  mp3library::QueryWorker libraryQuery;
  mp3library::ServiceCatalog serviceCatalog;
  mp3library::QueryWorker servicePlay;
  mp3library::ServiceArtwork serviceArtwork;
  std::uint64_t servicePlayId=0,serviceEditId=0,serviceEditNext=0;
  bool serviceEnqueue=false;
  void CatalogPlay(MP3CatalogPlayV1 &data);
  void CatalogEdit(MP3CatalogEditV1 &data);
  mp3library::FavoriteWorker libraryFavorites;
  cMenuMusicLibrary *libraryMenu=nullptr; // owner-thread only
  cAlbumCoverBrowser *coverBrowser=nullptr; // same owner thread and workers
  bool StartLibraryScan(bool force);
#endif
  bool ExternalPlay(const char *path, bool test);
public:
  cPluginMp3(void);
  virtual ~cPluginMp3();
  virtual const char *Version(void) { return PluginVersion; }
  virtual const char *Description(void) { return tr(DESCRIPTION); }
  virtual const char *CommandLineHelp(void);
  virtual bool ProcessArgs(int argc, char *argv[]);
  virtual bool Initialize(void);
#ifdef HAVE_MUSIC_LIBRARY
  virtual bool Start(void);
  virtual void Stop(void);
  #endif
  virtual void MainThreadHook(void);
  virtual void Housekeeping(void);
  virtual const char *MainMenuEntry(void);
  virtual cOsdObject *MainMenuAction(void);
  virtual cMenuSetupPage *SetupMenu(void);
  virtual bool SetupParse(const char *Name, const char *Value);
  virtual bool Service(const char *Id, void *Data);
  virtual const char **SVDRPHelpPages(void);
  virtual cString SVDRPCommand(const char *Command, const char *Option, int &ReplyCode);
  };

cPluginMp3::cPluginMp3(void)
{
  // Initialize any member varaiables here.
  // DON'T DO ANYTHING ELSE THAT MAY HAVE SIDE EFFECTS, REQUIRE GLOBAL
  // VDR OBJECTS TO EXIST OR PRODUCE ANY OUTPUT!
}

cPluginMp3::~cPluginMp3()
{
#ifdef HAVE_MUSIC_LIBRARY
  serviceArtwork.Stop();
  servicePlay.Stop();
  serviceCatalog.Stop();
  libraryQuery.Stop();
  libraryWorker.Stop();
#ifdef HAVE_MUSIC_ONLINE_COVERS
  coverMaintenance.Stop();
#endif
#ifdef HAVE_MUSIC_ONLINE_METADATA
  identificationWorker.Stop();
#endif
  libraryFavorites.Stop();
  libraryPreview.Stop();
  StopReplayArtwork();
#endif
  delete mgr;
  mgr=0;
  InfoCache.Shutdown();
}

const char *cPluginMp3::CommandLineHelp(void)
{
  static char *help_str=0;
  
  free(help_str);    //                                     for easier orientation, this is column 80|
  help_str=aprintf(  "  -m CMD,   --mount=CMD    use CMD to mount/unmount/eject mp3 sources\n"
                     "                           (default: %s)\n"
                     "  -n CMD,   --network=CMD  execute CMD before & after network access\n"
                     "                           (default: %s)\n"
                     "  -C DIR,   --cache=DIR    store ID3 cache file in DIR\n"
                     "                           (default: %s)\n"
                     "  -B DIR,   --cddb=DIR     search CDDB files in DIR\n"
                     "                           (default: %s)\n"
                     "  -D DEV,   --dsp=DEV      device for OSS output\n"
                     "                           (default: %s)\n"
                     "  -i CMD,   --iconv=CMD    use CMD to convert background images\n"
                     "                           (default: %s)\n"
                     "  -I IMG,   --defimage=IMG use IMG as default background image\n"
                     "                           (default: none)\n"
                     "  -c DIR,   --icache=DIR   cache converted images in DIR\n"
                     "                           (default: %s)\n"
                     "  -S SUB,   --sources=SUB  search sources config in SUB subdirectory\n"
                     "                           (default: %s)\n"
#ifdef HAVE_MUSIC_LIBRARY
                     "      --library-db=FILE   enable manual music catalog scans (absolute local path)\n"
#ifdef HAVE_MUSIC_ONLINE_COVERS
                     "      --online-cover-cache=FILE  opt in to online release covers (separate local cache)\n"
#ifdef HAVE_MUSIC_ONLINE_METADATA
                     "      --online-enrichment-db=FILE  opt in to explicit MusicBrainz album identification\n"
#endif
#endif
#endif
                     ,
                     mountscript,
                     netscript ? netscript:"none",
                     cachedir ? cachedir:"video dir",
#ifdef HAVE_SNDFILE
                     cddbpath,
#else
                     "none",
#endif
#ifdef WITH_OSS
                     dspdevice,
#else
                     "none",
#endif
                     imageconv,
                     imagecache,
                     sourcesSub ? sourcesSub:"empty"
                     );
  return help_str;
}

bool cPluginMp3::ProcessArgs(int argc, char *argv[])
{
  static struct option long_options[] = {
      { "mount",    required_argument, NULL, 'm' },
      { "network",  required_argument, NULL, 'n' },
      { "cddb",     required_argument, NULL, 'B' },
      { "dsp",      required_argument, NULL, 'D' },
      { "cache",    required_argument, NULL, 'C' },
      { "icache",   required_argument, NULL, 'c' },
      { "iconv",    required_argument, NULL, 'i' },
      { "defimage", required_argument, NULL, 'I' },
      { "sources",  required_argument, NULL, 'S' },
#ifdef HAVE_MUSIC_LIBRARY
      { "library-db", required_argument, NULL, 1000 },
#ifdef HAVE_MUSIC_ONLINE_COVERS
      { "online-cover-cache", required_argument, NULL, 1001 },
#ifdef HAVE_MUSIC_ONLINE_METADATA
      { "online-enrichment-db", required_argument, NULL, 1002 },
#endif
#endif
#endif
      { NULL }
    };

  int c, option_index = 0;
  while((c=getopt_long(argc,argv,"c:i:m:n:B:C:D:S:",long_options,&option_index))!=-1) {
    switch (c) {
      case 'i': imageconv=optarg; break;
      case 'c': imagecache=optarg; break;
      case 'm': mountscript=optarg; break;
      case 'n': netscript=optarg; break;
      case 'C': cachedir=optarg; break;
      case 'I': def_usr_img=optarg; break;
      case 'S': sourcesSub=optarg; break;
#ifdef HAVE_MUSIC_LIBRARY
      case 1000:
        if(!optarg || optarg[0]!='/' || !optarg[1]) return false;
        libraryDb=optarg; break;
#ifdef HAVE_MUSIC_ONLINE_COVERS
      case 1001:
        if(!optarg || optarg[0]!='/' || !optarg[1]) return false;
        onlineCoverCache=optarg; break;
#ifdef HAVE_MUSIC_ONLINE_METADATA
      case 1002:
        if(!optarg || optarg[0]!='/' || !optarg[1]) return false;
        enrichmentDb=optarg; break;
#endif
#endif
#endif
      case 'B':
#ifdef HAVE_SNDFILE
                cddbpath=optarg; break;
#else
                fprintf(stderr, "mp3: libsndfile support has not been compiled in!\n"); return false;
#endif
      case 'D':
#ifdef WITH_OSS
                dspdevice=optarg; break;
#else
                fprintf(stderr, "mp3: OSS output has not been compiled in!\n"); return false;
#endif
      default:  return false;
      }
    }
  return true;
}

bool cPluginMp3::Initialize(void)
{
  if(!CheckVDRVersion(1,4,5,"mp3")) return false;
  plugin_name="mp3";
#if APIVERSNUM < 10507
  i18n_name="mp3";
#else
  i18n_name="vdr-mp3";
#endif
  MP3Sources.Load(AddDirectory(ConfigDirectory(sourcesSub),"mp3sources.conf"));
  if(MP3Sources.Count()<1) {
     esyslog("ERROR: you should have defined at least one source in mp3sources.conf");
     fprintf(stderr,"No source(s) defined in mp3sources.conf\n");
     return false;
     }
  InfoCache.Load();
#if APIVERSNUM < 10507
  RegisterI18n(Phrases);
#endif
#if APIVERSNUM < 10503
  cCharSetConv::SetSystemCharacterTableX(I18nCharSets()[Setup.OSDLanguage]);
#endif
  mgr=new cPlayManager;
  if(!mgr) {
    esyslog("ERROR: creating playmanager failed");
    fprintf(stderr,"Creating playmanager failed\n");
    return false;
    }
  d(printf("mp3: using %s\n",mad_version))
  d(printf("mp3: compiled with %s\n",MAD_VERSION))
  return true;
}

#ifdef HAVE_MUSIC_LIBRARY
// Scan only configured, non-mountable sources. Source definitions are loaded
// once at Initialize and outlive the worker. No cSong (source use count) or
// playback manager access from this thread. Classic browsing is unchanged.
static mp3library::ProbeResult LibraryProbe(cFileSource *source, const std::string &root,
                                             const std::string &path, mp3library::Track &track)
{
  using mp3library::ProbeResult;
  if(path.compare(0,root.size()+1,root+"/")!=0) return ProbeResult::Error;
  std::string relative=path.substr(root.size()+1);
  std::string::size_type slash=relative.rfind('/');
  std::string dir=slash==std::string::npos ? "" : relative.substr(0,slash);
  std::string name=slash==std::string::npos ? relative : relative.substr(slash+1);
  if(name.empty() || name[0]=='.') return ProbeResult::Skip;
  const char *ext=strrchr(name.c_str(),'.');
  static const char *extensions[]={".mp3",".mp2",".ogg",".oga",".opus",".flac",".wav",".aif",".aiff",".au",
#ifdef HAVE_MUSIC_AVDECODER
    ".m4a",".aac",".alac",".wma",".ape",
#endif
    0};
  bool known=false;
  for(const char **e=extensions; ext && *e; ++e)
    if(!strcasecmp(ext,*e)) { known=true; break; }
  if(!known) return ProbeResult::Skip;
  const char * const *patterns=source->Include();
  if(patterns) {
    bool match=false;
    for(; *patterns; ++patterns)
      if(fnmatch(*patterns,name.c_str(),FNM_CASEFOLD)==0) { match=true; break; }
    if(!match) return ProbeResult::Skip;
  }
  // CDDB lookups are not part of a local catalog scan.
  struct statfs fs;
  if(statfs(path.c_str(),&fs)!=0) return ProbeResult::Error;
  if(fs.f_type==0xCDDA) return ProbeResult::Skip;
  cFileObj item(source,dir.empty()?0:dir.c_str(),name.c_str(),otFile);
  std::unique_ptr<cDecoder> decoder(cDecoders::FindDecoder(&item,true));
  if(!decoder || decoder->IsStream()) return ProbeResult::Skip;
  cSongInfo *info=decoder->SongInfo(true);
  if(!info) return ProbeResult::Error;
  if(info->Channels<1 || info->Channels>2 || info->Total<0) return ProbeResult::Skip;
  track.title=info->Title ? info->Title : name;
  track.artist=info->Artist ? info->Artist : "";
  track.album=info->Album ? info->Album : "";
  track.year=info->Year>0 ? info->Year : 0;
  track.durationMs=(sqlite3_int64)info->Total*1000;
#ifdef HAVE_MUSIC_TAGLIB
  // Playback support/duration remain the responsibility of the selected decoder.
  mp3library::ReadMusicTags(path,track);
#endif
  return ProbeResult::Track;
}

bool cPluginMp3::StartLibraryScan(bool force)
{
  using namespace mp3library;
  if(libraryDb.empty() || cCharSetConv::SystemCharacterTable()) return false;
  std::vector<cFileSource*> sources;
  for(cFileSource *src=MP3Sources.First(); src; src=MP3Sources.Next(src))
    if(!src->NeedsMount() && src->BaseDir() && src->BaseDir()[0]=='/' &&
       src->BaseDir()[1]) sources.push_back(src);
  if(sources.empty()) return false;
  std::string db=libraryDb;
  return libraryWorker.Start([db,sources,force](const std::atomic<bool> &cancel) {
    Worker::Snapshot result;
    Catalog catalog;
    if(!catalog.Open(db)) {
      result.state=Worker::State::Failed; result.detail=catalog.Error(); return result;
    }
    Scanner scanner(catalog);
    sqlite3_int64 indexed=0, unchanged=0;
    unsigned failed=0;
    for(cFileSource *src: sources) {
      std::string root=src->BaseDir();
      // Bump this revision when the metadata extraction contract changes.
      std::string revision="native-probe-5";
#ifdef HAVE_MUSIC_TAGLIB
      revision+=";taglib";
#endif
#ifdef HAVE_SNDFILE
      revision+=";sndfile";
#endif
#ifdef HAVE_VORBISFILE
      revision+=";vorbis";
#endif
#ifdef HAVE_MUSIC_AVDECODER
      revision+=";av-local-aac-alac-wma-ape-2";
#endif
      for(const char * const *pattern=src->Include(); pattern && *pattern; ++pattern)
        revision+=";"+std::to_string(strlen(*pattern))+":"+*pattern;
      ScanResult status=scanner.Scan(root,root,
        [src,root](const std::string &path,Track &track){return LibraryProbe(src,root,path,track);},
        [&cancel]{return cancel.load();},revision,force);
      indexed+=scanner.Stats().indexed;
      unchanged+=scanner.Stats().unchanged;
      if(status==ScanResult::Cancelled || cancel.load()) {
        result.state=Worker::State::Cancelled; result.detail="scan cancelled"; return result;
      }
      if(status!=ScanResult::Complete) {
        ++failed;
        esyslog("mp3: library scan incomplete for %s: %s",root.c_str(),scanner.Error().c_str());
      }
    }
    result.state=failed ? Worker::State::Failed : Worker::State::Complete;
    result.detail=std::to_string(indexed)+" indexed; "+std::to_string(unchanged)+" unchanged; "+std::to_string(failed)+" incomplete sources";
    isyslog("mp3: library scan: %s",result.detail.c_str());
    return result;
  },[](const Worker::Snapshot &snapshot) {
    unsigned state=MP3_SCAN_IDLE;
    switch(snapshot.state) {
      case Worker::State::Idle: break;
      case Worker::State::Running: state=MP3_SCAN_RUNNING; break;
      case Worker::State::Complete: state=MP3_SCAN_COMPLETE; break;
      case Worker::State::Cancelled: state=MP3_SCAN_CANCELLED; break;
      case Worker::State::Failed: state=MP3_SCAN_FAILED; break;
    }
    mp3audio::playbackEvents.Scan(state);
  });
}

#ifdef HAVE_MUSIC_ONLINE_METADATA
bool cPluginMp3::StartAlbumIdentification(sqlite3_int64 id,bool review,const std::string &selection,std::uint64_t revision,bool refresh,bool remove)
{
  if(!MP3Setup.OnlineEnabled||id<=0||libraryDb.empty()||enrichmentDb.empty()||enrichmentDb==libraryDb||
     enrichmentDb==onlineCoverCache||cCharSetConv::SystemCharacterTable()) return false;
  std::vector<std::string> sources;
  for(cFileSource *src=MP3Sources.First();src;src=MP3Sources.Next(src))
    if(!src->NeedsMount()&&src->BaseDir()&&src->BaseDir()[0]=='/'&&src->BaseDir()[1])
      sources.push_back(src->BaseDir());
  const auto catalogPath=libraryDb, assignmentPath=enrichmentDb;
  return identificationWorker.Start(catalogPath,assignmentPath,sources,id,review,selection,revision,refresh,remove);
}
#endif

#ifdef HAVE_MUSIC_ONLINE_COVERS
bool cPluginMp3::OnlineConfigured() const
{
  if(libraryDb.empty())return false;
  if(!onlineCoverCache.empty()&&onlineCoverCache!=libraryDb)return true;
#ifdef HAVE_MUSIC_ONLINE_METADATA
  if(!enrichmentDb.empty()&&enrichmentDb!=libraryDb&&enrichmentDb!=onlineCoverCache)return true;
#endif
  return false;
}
void cPluginMp3::ApplyOnlineSettings()
{
  const bool enabled=MP3Setup.OnlineEnabled&&OnlineConfigured();
  const std::string covers=enabled&&onlineCoverCache!=libraryDb?onlineCoverCache:"";
  libraryPreview.ConfigureOnlineCache(covers);
  serviceArtwork.ConfigureOnlineCache(covers);
  ConfigureReplayOnlineCache(covers);
#ifdef HAVE_MUSIC_ONLINE_METADATA
  const std::string assignments=enabled&&!covers.empty()&&enrichmentDb!=libraryDb&&
    enrichmentDb!=onlineCoverCache?enrichmentDb:"";
  libraryPreview.ConfigureAssignments(libraryDb,assignments);
  serviceArtwork.ConfigureAssignments(libraryDb,assignments);
  ConfigureReplayAssignments(libraryDb,assignments,!assignments.empty()&&MP3Setup.AutoCoverDownload&&!cCharSetConv::SystemCharacterTable());
  if(!enabled)identificationWorker.Invalidate();
  // Global online opt-out also revokes lyrics; lyrics do not need cover paths.
  ConfigureReplayLyrics(!libraryDb.empty() && MP3Setup.OnlineLyricsAllowed());
#endif
}
bool cPluginMp3::ClearOnlineCovers()
{
  if(onlineCoverCache.empty()||onlineCoverCache==libraryDb)return false;
#ifdef HAVE_MUSIC_ONLINE_METADATA
  if(onlineCoverCache==enrichmentDb)return false;
#endif
  const auto path=onlineCoverCache;
  return coverMaintenance.Start([path](const std::atomic<bool> &cancel){
    mp3library::Worker::Snapshot state;
    if(cancel.load()){state.state=mp3library::Worker::State::Cancelled;return state;}
    const bool ok=mp3library::OnlineCoverCache::ClearExisting(path);
    state.state=ok?mp3library::Worker::State::Complete:mp3library::Worker::State::Failed;
    state.detail=ok?"online cover entries cleared":"cache missing, busy or invalid";
    return state;
  });
}
#endif

bool cPluginMp3::Start(void)
{
  // MP3Sources is loaded during Initialize and remains configuration-owned.
  // Never mount or traverse VDR source objects from the socket worker.
  std::map<std::string,std::string> roots;
  for(cFileSource *src=MP3Sources.First();src;src=MP3Sources.Next(src))
    if(!src->NeedsMount() && src->BaseDir() && src->RealBaseDir())
      roots.emplace(src->BaseDir(),src->RealBaseDir());
  serviceCatalog.SetSources(roots);
  serviceArtwork.SetSources(std::move(roots));
  // Reuse the configured native image-cache root; all I/O stays on the artwork worker.
  if(imagecache)serviceArtwork.ConfigurePreparedCache(imagecache);
#ifdef HAVE_MUSIC_ONLINE_COVERS
  ApplyOnlineSettings();
#endif
#ifdef HAVE_MUSIC_SKINDESIGNER
  if(!libraryDb.empty()) RegisterMusicSkin();
#endif
  return true;
}

void cPluginMp3::Stop(void)
{
  serviceArtwork.Stop();
  servicePlay.Stop();
  serviceCatalog.Stop();
  libraryQuery.Stop();
  libraryWorker.Stop();
#ifdef HAVE_MUSIC_ONLINE_COVERS
  coverMaintenance.Stop();
#endif
#ifdef HAVE_MUSIC_ONLINE_METADATA
  identificationWorker.Stop();
#endif
  libraryFavorites.Stop();
  libraryPreview.Stop();
  StopReplayArtwork();
}
#endif

#ifdef HAVE_MUSIC_LIBRARY
void cPluginMp3::CatalogPlay(MP3CatalogPlayV1 &data)
{
  data.status=MP3_CATALOG_INVALID;
  if(libraryDb.empty() || cCharSetConv::SystemCharacterTable()) { data.status=MP3_CATALOG_DISABLED; return; }
  if(servicePlayId) { data.status=MP3_CATALOG_BUSY; return; }
  if(data.enqueue>1 || !memchr(data.source,0,sizeof(data.source)) ||
     !memchr(data.album,0,sizeof(data.album)) || !memchr(data.albumArtist,0,sizeof(data.albumArtist))) return;
  mp3library::Query q;
  switch(data.kind) {
    case MP3_PLAY_TRACK:
    case MP3_PLAY_PLAYLIST:
      if(data.id<=0 || data.source[0] || data.album[0] || data.albumArtist[0]) return;
      if(data.kind==MP3_PLAY_TRACK) { q.trackId=data.id; q.limit=1; }
      else { q.kind=mp3library::Query::Kind::PlaylistPlayback; q.playlistId=data.id; }
      break;
    case MP3_PLAY_ALBUM:
    case MP3_PLAY_ALBUM_ALIAS:
      if(data.id || !data.source[0] || !data.album[0]) return;
      q.kind=mp3library::Query::Kind::AlbumPlayback;
      q.source=data.source; q.album=data.album; q.albumArtist=data.albumArtist; q.exactAlbumArtist=true;
      if(data.kind==MP3_PLAY_ALBUM_ALIAS) {
        if(!mp3library::ValidAlbumSourceAlias(q.source)) return;
        q.opaqueAlbumSource=true;
      }
      break;
    default: return;
  }
  servicePlayId=servicePlay.Submit(libraryDb,q);
  if(!servicePlayId) { data.status=MP3_CATALOG_FAILED; return; }
  serviceEnqueue=data.enqueue!=0;
  data.requestId=servicePlayId; data.status=MP3_CATALOG_ACCEPTED;
}

void cPluginMp3::CatalogEdit(MP3CatalogEditV1 &data)
{
  using mp3library::PlaylistEdit;
  data.status=MP3_CATALOG_INVALID;
  if(libraryDb.empty() || cCharSetConv::SystemCharacterTable()) { data.status=MP3_CATALOG_DISABLED; return; }
  if(serviceEditId) { data.status=MP3_CATALOG_BUSY; return; }
  if(!memchr(data.name,0,sizeof(data.name)) || data.trackId<0 || data.playlistId<0 || data.favorite>1) return;
  bool accepted=false;
  if(data.kind==MP3_EDIT_FAVORITE) {
    if(!data.trackId || data.playlistId || data.name[0]) return;
    accepted=libraryFavorites.Submit(libraryDb,data.trackId,data.favorite!=0);
  } else {
    PlaylistEdit action;
    switch(data.kind) {
      case MP3_EDIT_CREATE_PLAYLIST:
        if(data.trackId || data.playlistId || !data.name[0]) return;
        action=PlaylistEdit::Create; break;
      case MP3_EDIT_APPEND_BY_NAME:
        if(!data.trackId || data.playlistId || !data.name[0]) return;
        action=PlaylistEdit::Append; break;
      case MP3_EDIT_RENAME_PLAYLIST:
        if(!data.playlistId || data.trackId || !data.name[0]) return;
        action=PlaylistEdit::Rename; break;
      case MP3_EDIT_DELETE_PLAYLIST:
        if(!data.playlistId || data.trackId || data.name[0]) return;
        action=PlaylistEdit::Delete; break;
      case MP3_EDIT_REMOVE_TRACK:
      case MP3_EDIT_MOVE_UP:
      case MP3_EDIT_MOVE_DOWN:
        if(!data.playlistId || !data.trackId || data.name[0]) return;
        action=data.kind==MP3_EDIT_REMOVE_TRACK?PlaylistEdit::Remove:
          data.kind==MP3_EDIT_MOVE_UP?PlaylistEdit::MoveUp:PlaylistEdit::MoveDown; break;
      default: return;
    }
    accepted=libraryFavorites.SubmitPlaylist(libraryDb,action,data.playlistId,data.trackId,data.name);
  }
  if(!accepted) { data.status=MP3_CATALOG_BUSY; return; }
  if(++serviceEditNext==0) ++serviceEditNext;
  data.requestId=serviceEditId=serviceEditNext; data.status=MP3_CATALOG_ACCEPTED;
}
#endif

void cPluginMp3::MainThreadHook(void)
{
#ifdef HAVE_MUSIC_LIBRARY
  // VDR supplies the owner-thread dispatch point. No timer, scanner or SQL
  // polling here: only consume a worker completion event when present.
  if(libraryFavorites.HasCompletion()) {
    mp3library::FavoriteResult result;
    if(libraryFavorites.Take(result)) {
      if(!result.ok) esyslog("mp3: favorite edit failed: %s",result.error.c_str());
      else mp3audio::playbackEvents.LibraryChanged();
      const auto requestId=serviceEditId;
      serviceEditId=0;
      if(libraryMenu) libraryMenu->FavoriteChanged(result);
      if(requestId) {
        MP3CatalogEditResultV1 event{}; event.size=sizeof(event); event.requestId=requestId;
        event.status=result.ok?MP3_CATALOG_ACCEPTED:MP3_CATALOG_FAILED;
        strn0cpy(event.error,result.error.c_str(),sizeof(event.error));
        cPluginManager::CallAllServices("MP3-CatalogEditResult-v1",&event);
      }
    }
  }
  if(libraryQuery.HasCompletion()) {
    if(coverBrowser)coverBrowser->Deliver();
    else if(libraryMenu)libraryMenu->Deliver();
  }
  if(libraryPreview.HasCompletion()) {
    if(coverBrowser)coverBrowser->DeliverArtwork();
    else if(libraryMenu)libraryMenu->DeliverArtwork();
  }
#ifdef HAVE_MUSIC_ONLINE_METADATA
  if(libraryMenu) libraryMenu->DeliverIdentification();
#endif
  if(servicePlayId && servicePlay.HasCompletion()) {
    mp3library::QueryResult result;
    if(servicePlay.Take(servicePlayId,result)) {
      MP3CatalogPlayResultV1 event{}; event.size=sizeof(event); event.requestId=servicePlayId;
      servicePlayId=0;
      const bool ok=result.ok && LibraryPlayTracks(result.tracks,serviceEnqueue?1:0);
      event.status=ok?MP3_CATALOG_ACCEPTED:MP3_CATALOG_FAILED;
      event.count=ok?static_cast<uint32_t>(result.tracks.size()):0;
      if(!ok) strn0cpy(event.error,result.error.empty()?"Catalog track or source unavailable":result.error.c_str(),sizeof(event.error));
      cPluginManager::CallAllServices("MP3-CatalogPlayResult-v1",&event);
    }
  }
  {
    MP3CatalogArtworkResultV1 event{};
    std::vector<unsigned char> bytes;
    if(serviceArtwork.TakeLegacy(event,bytes))
      cPluginManager::CallAllServices("MP3-CatalogArtworkResult-v1",&event);
  }
  if(serviceCatalog.HasCompletion()) {
    MP3CatalogResultV1 result{};
    std::vector<MP3CatalogRowV1> rows;
    if(serviceCatalog.Take(result,rows)) {
      if(result.kind==MP3_CATALOG_TRACK_BY_ID || result.kind==MP3_CATALOG_TRACK_AUDIO) {
        // Match the native configured source, never mount or open on this thread.
        for(auto &row:rows) {
          for(cFileSource *src=MP3Sources.First(); row.source[0] && row.path[0] && src; src=MP3Sources.Next(src)) {
            if(src->NeedsMount() || strcmp(row.source,src->BaseDir())) continue;
            const char *root=src->RealBaseDir();
            if(root && root[0]=='/' && strlen(root)<sizeof(row.source)) {
              strn0cpy(row.source,root,sizeof(row.source));
              row.flags|=MP3_CATALOG_LOCAL_SOURCE;
              result.flags|=MP3_CATALOG_LOCAL_SOURCE;
            }
            break;
          }
          if(!(row.flags&MP3_CATALOG_LOCAL_SOURCE)) { row.source[0]=0; row.path[0]=0; }
        }
      }
      cPluginManager::CallAllServices("MP3-CatalogResult-v1",&result);
    }
  }
#endif
  // Bounded owner-thread event dispatch, independent of menu visibility.
  // No plugin callback executes while any event/queue/player lock is held.
  if(mp3audio::playbackEvents.HasEvents()) {
    MP3EventV1 event;
    for(unsigned i=0;i<32 && mp3audio::playbackEvents.Take(event);++i)
      cPluginManager::CallAllServices("MP3-Event-v1",&event);
  }
}

void cPluginMp3::Housekeeping(void)
{
  InfoCache.Save();
}

const char *cPluginMp3::MainMenuEntry(void)
{
  return MP3Setup.HideMainMenu ? 0 : tr(MAINMENUENTRY);
}

cOsdObject *cPluginMp3::MainMenuAction(void)
{
#ifdef HAVE_MUSIC_LIBRARY
  const auto target=replayMenuRequest;
  replayMenuRequest=ReplayMenuRequest::Normal;
  if(!libraryDb.empty() && !cCharSetConv::SystemCharacterTable()){
    if(target==ReplayMenuRequest::Actions && cMP3Control::ModernReplayActive())
      return new cMenuReplayActions;
#ifdef HAVE_MUSIC_ONLINE_METADATA
    MusicOnlineActions online;
    if(MP3Setup.OnlineEnabled&&!enrichmentDb.empty()&&enrichmentDb!=libraryDb&&enrichmentDb!=onlineCoverCache){
      online.worker=&identificationWorker;
      online.start=[this](sqlite3_int64 id,bool review,const std::string &selection,std::uint64_t revision,bool refresh){return StartAlbumIdentification(id,review,selection,revision,refresh);};
      online.remove=[this](sqlite3_int64 id,std::uint64_t revision){return StartAlbumIdentification(id,false,"",revision,false,true);};
    }
#endif
    const auto *restore=target==ReplayMenuRequest::StopLibrary?&cMenuMusicLibrary::PlaybackContext():
      target==ReplayMenuRequest::Browse?&cMenuMusicLibrary::BrowseContext():nullptr;
    if(restore && restore->valid && restore->db==libraryDb && restore->view.cover &&
       MP3Setup.ModernReplay && cOsdProvider::SupportsTrueColor()) {
      std::unique_ptr<cAlbumCoverBrowser> browser(new cAlbumCoverBrowser(*restore,libraryQuery,coverBrowser));
      if(browser->Open())return browser.release();
    }
    if(target==ReplayMenuRequest::Library || target==ReplayMenuRequest::StopLibrary || target==ReplayMenuRequest::Browse)
      return new cMenuMusicLibrary(libraryDb,libraryQuery,libraryMenu,
        [this](bool force){return StartLibraryScan(force);},libraryWorker,libraryFavorites
#ifdef HAVE_MUSIC_ONLINE_METADATA
        ,online
#endif
        ,restore
        );
    return new cMenuMP3Root(libraryDb,libraryQuery,libraryMenu,
      [this](bool force){return StartLibraryScan(force);},libraryWorker,libraryFavorites
#ifdef HAVE_MUSIC_ONLINE_METADATA
      ,online
#endif
      );
  }
#endif
  return new cMenuMP3;
}

cMenuSetupPage *cPluginMp3::SetupMenu(void)
{
  return new cMenuSetupMP3(
#ifdef HAVE_MUSIC_ONLINE_COVERS
    OnlineConfigured(),[this]{ApplyOnlineSettings();},
    !onlineCoverCache.empty()&&onlineCoverCache!=libraryDb?
      std::function<bool()>([this]{return ClearOnlineCovers();}):std::function<bool()>(),
    !onlineCoverCache.empty()&&onlineCoverCache!=libraryDb?
      std::function<mp3library::Worker::Snapshot()>([this]{return coverMaintenance.Status();}):std::function<mp3library::Worker::Snapshot()>()
#endif
    );
}

bool cPluginMp3::SetupParse(const char *Name, const char *Value)
{
  if      (!strcasecmp(Name, "InitLoopMode"))     MP3Setup.InitLoopMode    = atoi(Value);
  else if (!strcasecmp(Name, "InitShuffleMode"))  MP3Setup.InitShuffleMode = atoi(Value);
  else if (!strcasecmp(Name, "AudioMode"))        MP3Setup.AudioMode       = atoi(Value);
  else if (!strcasecmp(Name, "BgrScan"))          MP3Setup.BgrScan         = atoi(Value);
  else if (!strcasecmp(Name, "EditorMode"))       MP3Setup.EditorMode      = atoi(Value);
  else if (!strcasecmp(Name, "DisplayMode"))      MP3Setup.DisplayMode     = atoi(Value);
  else if (!strcasecmp(Name, "BackgrMode"))       MP3Setup.BackgrMode      = atoi(Value);
#ifdef HAVE_MUSIC_LIBRARY
  else if (!strcasecmp(Name, "CoverMode")) {
    const int mode=atoi(Value);
    MP3Setup.CoverMode=(mode>=0 && mode<=2)?mode:2;
  }
  else if (!strcasecmp(Name, "ModernReplay")) MP3Setup.ModernReplay=atoi(Value)!=0;
  else if (!strcasecmp(Name, "AmbientReplay")) MP3Setup.AmbientReplay=atoi(Value)!=0;
  else if (!strcasecmp(Name, "LyricsEnabled")) MP3Setup.LyricsEnabled=atoi(Value)!=0;
  else if (!strcasecmp(Name, "PreferTimedLyrics")) MP3Setup.PreferTimedLyrics=atoi(Value)!=0;
#ifdef HAVE_MUSIC_ONLINE_METADATA
  else if (!strcasecmp(Name, "OnlineLyrics")) MP3Setup.OnlineLyrics=atoi(Value)!=0;
#endif
  else if (!strcasecmp(Name, "DefaultReplayView")) MP3Setup.DefaultReplayView=std::max(0,std::min(2,atoi(Value)));
  else if (!strcasecmp(Name, "RememberReplayView")) MP3Setup.RememberReplayView=atoi(Value)!=0;
  else if (!strcasecmp(Name, "LastReplayView")) MP3Setup.LastReplayView=std::max(-1,std::min(2,atoi(Value)));
  else if (!strcasecmp(Name, "ReplayAudioInfo")) MP3Setup.ReplayAudioInfo=atoi(Value)!=0;
  else if (!strcasecmp(Name, "ReplayNextTrack")) MP3Setup.ReplayNextTrack=atoi(Value)!=0;
  #ifdef HAVE_MUSIC_ONLINE_COVERS
  else if (!strcasecmp(Name, "OnlineEnabled")) MP3Setup.OnlineEnabled=atoi(Value)!=0;
  #ifdef HAVE_MUSIC_ONLINE_METADATA
  else if (!strcasecmp(Name, "AutoCoverDownload")) MP3Setup.AutoCoverDownload=atoi(Value)!=0;
  #endif
  #endif
  else if (!strcasecmp(Name, "ReplayGainMode")) {
    const int mode=atoi(Value);
    MP3Setup.ReplayGainMode=(mode>=0 && mode<=3)?mode:0;
  }
#endif
  else if (!strcasecmp(Name, "MenuMode"))         MP3Setup.MenuMode        = atoi(Value);
  else if (!strcasecmp(Name, "TargetLevel"))      MP3Setup.TargetLevel     = atoi(Value);
  else if (!strcasecmp(Name, "LimiterLevel"))     MP3Setup.LimiterLevel    = atoi(Value);
  else if (!strcasecmp(Name, "Only48kHz"))        MP3Setup.Only48kHz       = atoi(Value);
  else if (!strcasecmp(Name, "UseProxy"))         MP3Setup.UseProxy        = atoi(Value);
  else if (!strcasecmp(Name, "ProxyHost"))        strn0cpy(MP3Setup.ProxyHost,Value,MAX_HOSTNAME);
  else if (!strcasecmp(Name, "ProxyPort"))        MP3Setup.ProxyPort       = atoi(Value);
  else if (!strcasecmp(Name, "UseCddb"))          MP3Setup.UseCddb         = atoi(Value);
  else if (!strcasecmp(Name, "CddbHost"))         strn0cpy(MP3Setup.CddbHost,Value,MAX_HOSTNAME);
  else if (!strcasecmp(Name, "CddbPort"))         MP3Setup.CddbPort        = atoi(Value);
  else if (!strcasecmp(Name, "AbortAtEOL"))       MP3Setup.AbortAtEOL      = atoi(Value);
  else if (!strcasecmp(Name, "AudioOutMode")) {
    MP3Setup.AudioOutMode = atoi(Value);
#ifndef WITH_OSS
    if(MP3Setup.AudioOutMode==AUDIOOUTMODE_OSS) {
      esyslog("WARNING: AudioOutMode OSS not supported, falling back to DVB");
      MP3Setup.AudioOutMode=AUDIOOUTMODE_DVB;
      }
#endif
    }
  else if (!strcasecmp(Name, "ReplayDisplay"))      MP3Setup.ReplayDisplay = atoi(Value);
  else if (!strcasecmp(Name, "HideMainMenu"))       MP3Setup.HideMainMenu  = atoi(Value);
  else if (!strcasecmp(Name, "KeepSelect"))         MP3Setup.KeepSelect    = atoi(Value);
  else if (!strcasecmp(Name, "TitleArtistOrder"))   MP3Setup.TitleArtistOrder = atoi(Value);
  else if (!strcasecmp(Name, "EnqueueSongs"))       MP3Setup.EnqueueSongs    = atoi(Value)!=0;
  else return false;
  return true;
}

bool cPluginMp3::ExternalPlay(const char *path, bool test)
{
  char real[PATH_MAX+1];
  if(realpath(path,real)) {
    cFileSource *src=MP3Sources.FindSource(real);
    if(src) {
      cFileObj *item=new cFileObj(src,0,0,otFile);
      if(item) {
        item->SplitAndSet(real);
        if(item->GuessType()) {
          if(item->Exists()) {
            cInstantPlayList *pl=new cInstantPlayList(item);
            if(pl && pl->Load() && pl->Count()) {
              if(!test) cMP3Control::SetPlayList(pl);
              else delete pl;
              delete item;
              return true;
              }
            else dsyslog("MP3 service: error building playlist");
            delete pl;
            }
          else dsyslog("MP3 service: cannot play '%s'",path);
          }
        else dsyslog("MP3 service: GuessType() failed for '%s'",path);
        delete item;
        }
      }
    else dsyslog("MP3 service: cannot find source for '%s', real '%s'",path,real);
    }
  else if(errno!=ENOENT && errno!=ENOTDIR)
    esyslog("ERROR: realpath: %s: %s",path,strerror(errno));
  return false;
}

bool cPluginMp3::Service(const char *Id, void *Data)
{
  if(!strcasecmp(Id,"MP3-Capabilities-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3CapabilitiesV1*>(Data);
      if(data.size!=sizeof(data)) return false;
      data.flags=MP3_CAP_PLAYBACK_STATE|MP3_CAP_PLAYBACK_CONTROL|MP3_CAP_EVENTS;
#ifdef HAVE_MUSIC_LIBRARY
      if(!libraryDb.empty() && !cCharSetConv::SystemCharacterTable()) data.flags|=MP3_CAP_LIBRARY_ENABLED|MP3_CAP_CATALOG_QUERY|MP3_CAP_CATALOG_PLAY|MP3_CAP_CATALOG_EDIT|MP3_CAP_ARTWORK|MP3_CAP_SCAN_CONTROL|MP3_CAP_FILTERED_ALBUMS|MP3_CAP_ALBUM_ARTWORK_ID|MP3_CAP_ALBUM_SOURCE_ALIAS|MP3_CAP_ALBUM_ALIAS_PLAY|MP3_CAP_QUEUE_PAGE|MP3_CAP_EXACT_TRACK_QUERY|MP3_CAP_TRACK_AUDIO_QUERY|MP3_CAP_GROUP_GENRE|MP3_CAP_RANDOM_ALBUMS|MP3_CAP_TRACK_HISTORY|MP3_CAP_TRACK_HISTORY_BATCH;
      if((data.flags&MP3_CAP_LIBRARY_ENABLED) && MP3Setup.LyricsEnabled) data.flags|=MP3_CAP_LYRICS_PAGE;
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-CatalogArtworkReadSubmit-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3CatalogArtworkV1*>(Data);
      if(data.size!=sizeof(data))return false;
      data.requestId=0;data.status=MP3_CATALOG_DISABLED;
#ifdef HAVE_MUSIC_LIBRARY
      if(!cCharSetConv::SystemCharacterTable())serviceArtwork.Submit(libraryDb,data,true);
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-CatalogArtworkReadTake-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3CatalogArtworkReadTakeV1*>(Data);
      if(data.size!=sizeof(data))return false;
      data.ready=2;
#ifdef HAVE_MUSIC_LIBRARY
      serviceArtwork.TakeDirect(data);
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-CatalogArtworkReadCancel-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3CatalogArtworkReadCancelV1*>(Data);
      if(data.size!=sizeof(data))return false;
#ifdef HAVE_MUSIC_LIBRARY
      serviceArtwork.CancelDirect(data.requestId);
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-CatalogArtwork-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3CatalogArtworkV1*>(Data);
      if(data.size!=sizeof(data)) return false;
      data.requestId=0;
      if(!cThread::IsMainThread()) { data.status=MP3_CATALOG_WRONG_THREAD; return true; }
#ifdef HAVE_MUSIC_LIBRARY
      serviceArtwork.Submit(cCharSetConv::SystemCharacterTable()?"":libraryDb,data);
#else
      data.status=MP3_CATALOG_DISABLED;
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-CatalogScan-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3CatalogScanV1*>(Data);
      if(data.size!=sizeof(data)) return false;
      if(!cThread::IsMainThread()) { data.status=MP3_CATALOG_WRONG_THREAD; return true; }
      data.status=MP3_CATALOG_DISABLED;
#ifdef HAVE_MUSIC_LIBRARY
      if(!libraryDb.empty() && !cCharSetConv::SystemCharacterTable()) {
        if(data.action==MP3_SCAN_CANCEL) {
          libraryWorker.Cancel(); data.status=MP3_CATALOG_ACCEPTED;
        } else if(data.action==MP3_SCAN_INCREMENTAL || data.action==MP3_SCAN_FULL) {
          data.status=StartLibraryScan(data.action==MP3_SCAN_FULL)?MP3_CATALOG_ACCEPTED:MP3_CATALOG_BUSY;
        } else data.status=MP3_CATALOG_INVALID;
      }
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-CatalogPlay-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3CatalogPlayV1*>(Data);
      if(data.size!=sizeof(data)) return false;
      data.requestId=0;
      if(!cThread::IsMainThread()) { data.status=MP3_CATALOG_WRONG_THREAD; return true; }
#ifdef HAVE_MUSIC_LIBRARY
      CatalogPlay(data);
#else
      data.status=MP3_CATALOG_DISABLED;
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-CatalogEdit-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3CatalogEditV1*>(Data);
      if(data.size!=sizeof(data)) return false;
      data.requestId=0;
      if(!cThread::IsMainThread()) { data.status=MP3_CATALOG_WRONG_THREAD; return true; }
#ifdef HAVE_MUSIC_LIBRARY
      CatalogEdit(data);
#else
      data.status=MP3_CATALOG_DISABLED;
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-CatalogReadSubmit-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3CatalogQueryV1*>(Data);
      if(data.size!=sizeof(data)) return false;
      data.requestId=0; data.status=MP3_CATALOG_DISABLED;
#ifdef HAVE_MUSIC_LIBRARY
      if(!cCharSetConv::SystemCharacterTable()) serviceCatalog.SubmitDirect(libraryDb,data);
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-CatalogSourceReadSubmit-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3CatalogQueryV1*>(Data);
      if(data.size!=sizeof(data)) return false;
      data.requestId=0; data.status=MP3_CATALOG_DISABLED;
#ifdef HAVE_MUSIC_LIBRARY
      if(!cCharSetConv::SystemCharacterTable()) serviceCatalog.SubmitSourceDirect(libraryDb,data);
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-CatalogHistoryReadSubmit-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3CatalogHistoryBatchV1*>(Data);
      if(data.size!=sizeof(data))return false;
      data.requestId=0;data.status=MP3_CATALOG_DISABLED;
#ifdef HAVE_MUSIC_LIBRARY
      if(!cCharSetConv::SystemCharacterTable())serviceCatalog.SubmitHistoryDirect(libraryDb,data);
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-CatalogReadTake-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3CatalogReadTakeV1*>(Data);
      if(data.size!=sizeof(data)) return false;
      data.ready=2;
#ifdef HAVE_MUSIC_LIBRARY
      serviceCatalog.TakeDirect(data);
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-CatalogReadCancel-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3CatalogReadCancelV1*>(Data);
      if(data.size!=sizeof(data)) return false;
#ifdef HAVE_MUSIC_LIBRARY
      serviceCatalog.CancelDirect(data.requestId);
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-CatalogQuery-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3CatalogQueryV1*>(Data);
      if(data.size!=sizeof(data)) return false;
      data.requestId=0;
      if(!cThread::IsMainThread()) { data.status=MP3_CATALOG_WRONG_THREAD; return true; }
#ifdef HAVE_MUSIC_LIBRARY
      if(!cCharSetConv::SystemCharacterTable()) serviceCatalog.Submit(libraryDb,data);
      else data.status=MP3_CATALOG_DISABLED;
#else
      data.status=MP3_CATALOG_DISABLED;
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-LyricsPage-v1")) {
    if(Data) {
      auto &page=*static_cast<MP3LyricsPageV1*>(Data);
      if(page.size!=sizeof(page)) return false;
      page.revision=0;page.state=page.kind=page.origin=page.total=page.count=0;
      memset(page.lines,0,sizeof(page.lines));
      page.status=MP3_CATALOG_INVALID;
      if(page.trackId<=0 || !page.limit || page.limit>MP3_LYRICS_PAGE_MAX) return true;
      if(!cThread::IsMainThread()) {page.status=MP3_CATALOG_WRONG_THREAD;return true;}
      page.status=MP3_CATALOG_DISABLED;
#ifdef HAVE_MUSIC_LIBRARY
      if(!libraryDb.empty() && !cCharSetConv::SystemCharacterTable() && MP3Setup.LyricsEnabled) {
        page.status=MP3_CATALOG_ACCEPTED;ReadReplayLyrics(page);
      }
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-QueuePage-v1")) {
    if(Data) {
      auto &page=*static_cast<MP3QueuePageV1*>(Data);
      if(page.size!=sizeof(page)) return false;
      page.revision=0; page.selected=page.total=page.count=0;
      memset(page.rows,0,sizeof(page.rows));
      page.status=MP3_CATALOG_INVALID;
      if(!page.limit || page.limit>MP3_QUEUE_PAGE_MAX) return true;
      if(!cThread::IsMainThread()) { page.status=MP3_CATALOG_WRONG_THREAD; return true; }
      page.status=MP3_CATALOG_DISABLED;
#ifdef HAVE_MUSIC_LIBRARY
      if(mgr && !libraryDb.empty() && !cCharSetConv::SystemCharacterTable()) {
        mgr->QueuePage(page); page.status=MP3_CATALOG_ACCEPTED;
      }
#endif
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-PlaybackState-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3PlaybackStateV1*>(Data);
      if(data.size!=sizeof(data)) return false;
      data=mp3audio::playbackEvents.Snapshot();
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-PlaybackControl-v1")) {
    if(Data) {
      auto &data=*static_cast<MP3PlaybackControlV1*>(Data);
      if(data.size!=sizeof(data)) return false;
      if(!cThread::IsMainThread()) { data.result=MP3_CONTROL_WRONG_THREAD; return true; }
      data.result=MP3_CONTROL_INACTIVE;
#if APIVERSNUM > 20402
      cMutexLock ControlMutexLock;
      cControl *control=cControl::Control(ControlMutexLock);
#else
      cControl *control=cControl::Control();
#endif
      if(control && typeid(*control)==typeid(cMP3Control))
        data.result=static_cast<cMP3Control*>(control)->ControlRequest(data.action,data.seconds);
    }
    return true;
  }
  if(!strcasecmp(Id,"MP3-Play-v1")) {
    if(Data) {
      struct MP3ServiceData *msd=(struct MP3ServiceData *)Data;
      msd->result=ExternalPlay(msd->data.filename,false);
      }
    return true;
    }
  else if(!strcasecmp(Id,"MP3-Test-v1")) {
    if(Data) {
      struct MP3ServiceData *msd=(struct MP3ServiceData *)Data;
      msd->result=ExternalPlay(msd->data.filename,true);
      }
    return true;
    }
  return false;
}

const char **cPluginMp3::SVDRPHelpPages(void)
{
  static const char *HelpPages[] = {
    "PLAY <filename>\n"
    "    Triggers playback of file 'filename'.",
    "TEST <filename>\n"
    "    Tests is playback of file 'filename' is possible.",
    "CURR\n"
    "    Returns filename of song currently being replayed.",
#ifdef HAVE_MUSIC_LIBRARY
    "LIBSCAN [FULL]\n"
    "    Start an incremental music catalog scan (FULL rechecks every file).",
    "LIBSTATUS\n"
    "    Show the current catalog scan state.",
    "LIBCANCEL\n"
    "    Request cancellation of the current catalog scan.",
#ifdef HAVE_MUSIC_ONLINE_COVERS
    "LIBONLINE [ON|OFF]\n"
    "    Show or change the runtime online opt-in (configured paths required).",
    "LIBCOVERCLEAR\n"
    "    Clear existing online cover cache entries asynchronously.",
    "LIBCOVERSTATUS\n"
    "    Show the cover cache maintenance state.",
#endif
#ifdef HAVE_MUSIC_ONLINE_METADATA
    "LIBIDENTIFY <track-id>\n"
    "    Start explicit online album identification for a catalog track.",
    "LIBIDENTREFRESH <track-id>\n"
    "    Refresh metadata of a tagged or already assigned release.",
    "LIBIDENTSTATUS\n"
    "    Show the album identification state.",
    "LIBIDENTCANCEL\n"
    "    Request cancellation of album identification.",
#endif
#endif
    NULL
    };
  return HelpPages;
}

cString cPluginMp3::SVDRPCommand(const char *Command, const char *Option, int &ReplyCode)
{
#ifdef HAVE_MUSIC_LIBRARY
#ifdef HAVE_MUSIC_ONLINE_COVERS
  if(!strcasecmp(Command,"LIBONLINE")){
    if(!OnlineConfigured()){ReplyCode=550;return "Online services not configured";}
    if(Option&&*Option){
      if(strcasecmp(Option,"ON")&&strcasecmp(Option,"OFF")){ReplyCode=501;return "Expected ON or OFF";}
      MP3Setup.OnlineEnabled=!strcasecmp(Option,"ON");
      SetupStore("OnlineEnabled",MP3Setup.OnlineEnabled);
      ApplyOnlineSettings();
    }
    return MP3Setup.OnlineEnabled?"enabled":"disabled";
  }
  if(!strcasecmp(Command,"LIBCOVERCLEAR")||!strcasecmp(Command,"LIBCOVERSTATUS")){
    if(Option&&*Option){ReplyCode=501;return "Unexpected arguments";}
    if(onlineCoverCache.empty()||onlineCoverCache==libraryDb){ReplyCode=550;return "Online cover cache not configured";}
    if(!strcasecmp(Command,"LIBCOVERCLEAR")){
      if(ClearOnlineCovers())return "Cover cache clear started";
      ReplyCode=550;return "Cover cache clear not started";
    }
    const auto status=coverMaintenance.Status();
    const char *state="unknown";
    switch(status.state){
      case mp3library::Worker::State::Idle:state="idle";break;
      case mp3library::Worker::State::Running:state="running";break;
      case mp3library::Worker::State::Complete:state="complete";break;
      case mp3library::Worker::State::Cancelled:state="cancelled";break;
      case mp3library::Worker::State::Failed:state="failed";break;
    }
    return cString::sprintf("%s: %s",state,status.detail.c_str());
  }
#endif
#ifdef HAVE_MUSIC_ONLINE_METADATA
  if(!strcasecmp(Command,"LIBIDENTIFY")||!strcasecmp(Command,"LIBIDENTREFRESH")||!strcasecmp(Command,"LIBIDENTSTATUS")||!strcasecmp(Command,"LIBIDENTCANCEL")){
    if(!MP3Setup.OnlineEnabled||enrichmentDb.empty()||libraryDb.empty()||enrichmentDb==libraryDb||enrichmentDb==onlineCoverCache){
      ReplyCode=550;return "Online album identification not enabled";
    }
    if(!strcasecmp(Command,"LIBIDENTIFY")||!strcasecmp(Command,"LIBIDENTREFRESH")){
      if(!Option||!*Option){ReplyCode=501;return "Missing track ID";}
      for(const char *p=Option;*p;++p)if(*p<'0'||*p>'9'){ReplyCode=501;return "Invalid track ID";}
      errno=0;
      const long long id=strtoll(Option,nullptr,10);
      if(errno||id<=0){ReplyCode=501;return "Invalid track ID";}
      if(StartAlbumIdentification(id,false,"",0,!strcasecmp(Command,"LIBIDENTREFRESH")))return "Album identification started";
      ReplyCode=550;return "Identification not started";
    }
    if(Option&&*Option){ReplyCode=501;return "Unexpected arguments";}
    if(!strcasecmp(Command,"LIBIDENTCANCEL")){identificationWorker.Cancel();return "Cancellation requested";}
    auto snapshot=identificationWorker.Status();
    const char *state="unknown";
    switch(snapshot.state){
      case mp3library::Worker::State::Idle:state="idle";break;
      case mp3library::Worker::State::Running:state="running";break;
      case mp3library::Worker::State::Complete:state="complete";break;
      case mp3library::Worker::State::Cancelled:state="cancelled";break;
      case mp3library::Worker::State::Failed:state="failed";break;
    }
    for(char &ch:snapshot.detail)if(ch=='\r'||ch=='\n')ch=' ';
    return cString::sprintf("%s: %s",state,snapshot.detail.c_str());
  }
#endif
  if(!strcasecmp(Command,"LIBSCAN") || !strcasecmp(Command,"LIBSTATUS") || !strcasecmp(Command,"LIBCANCEL")) {
    bool scan=!strcasecmp(Command,"LIBSCAN");
    bool full=scan && !strcasecmp(Option,"FULL");
    if(*Option && !full) { ReplyCode=501; return "Unexpected arguments"; }
    if(libraryDb.empty()) { ReplyCode=550; return "Music library not enabled"; }
    if(!strcasecmp(Command,"LIBSCAN")) {
      if(StartLibraryScan(full)) return full ? "Full music library scan started" : "Incremental music library scan started";
      ReplyCode=550; return "Scan not started (busy, no eligible sources or non-UTF-8 locale)";
    }
    if(!strcasecmp(Command,"LIBCANCEL")) { libraryWorker.Cancel(); return "Cancellation requested"; }
    mp3library::Worker::Snapshot status=libraryWorker.Status();
    const char *state="unknown";
    switch(status.state) {
      case mp3library::Worker::State::Idle: state="idle"; break;
      case mp3library::Worker::State::Running: state="running"; break;
      case mp3library::Worker::State::Complete: state="complete"; break;
      case mp3library::Worker::State::Cancelled: state="cancelled"; break;
      case mp3library::Worker::State::Failed: state="failed"; break;
    }
    for(char &ch:status.detail) if(ch=='\r' || ch=='\n') ch=' ';
    return cString::sprintf("%s: %s",state,status.detail.c_str());
  }
#endif
  if(!strcasecmp(Command,"PLAY")) {
    if(*Option) {
      if(ExternalPlay(Option,false)) return "Playback triggered";
      else { ReplyCode=550; return "Playback failed"; }
      }
    else { ReplyCode=501; return "Missing filename"; }
    }
  else if(!strcasecmp(Command,"TEST")) {
    if(*Option) {
      if(ExternalPlay(Option,true)) return "Playback possible";
      else { ReplyCode=550; return "Playback not possible"; }
      }
    else { ReplyCode=501; return "Missing filename"; }
    }
  else if(!strcasecmp(Command,"CURR")) {
#if APIVERSNUM > 20402
    cMutexLock ControlMutexLock;
    cControl *control=cControl::Control(ControlMutexLock);
#else
    cControl *control=cControl::Control();
#endif
    if(control && typeid(*control)==typeid(cMP3Control) &&
       static_cast<cMP3Control*>(control)->Active()) {
      cMP3PlayInfo mode;
      if(mgr->Info(-1,&mode)) return mode.Filename;
      else return "<unknown>";
      }
    else { ReplyCode=550; return "No running playback"; }
    }
  return NULL;
}

VDRPLUGINCREATOR(cPluginMp3); // Don't touch this!
