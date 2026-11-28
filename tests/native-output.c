/*
 * Test-only VDR audio sink. GPL-2.0-or-later.
 * Not built, installed or loaded by the normal plugin.
 */
#include <atomic>
#include <vdr/device.h>
#include <vdr/plugin.h>

static std::atomic<unsigned long long> pcmBytes{0};
static std::atomic<unsigned long long> nonZeroPcmBytes{0};

class cTestAudioDevice : public cDevice {
public:
  bool HasDecoder(void) const override { return true; }
  bool SetPlayMode(ePlayMode) override { return true; }
  bool Poll(cPoller &,int) override { return true; }
  bool Flush(int) override { return true; }
  int PlayVideo(const uchar *,int length) override { return length; }
  int PlayAudio(const uchar *data,int length,uchar id) override {
    if(id==0xA0 && length>9) {
      const int offset=9+data[8]+7; // PES and DVD LPCM headers
      if(offset<length) {
        pcmBytes.fetch_add(length-offset);
        unsigned long long nonzero=0;
        for(int i=offset;i<length;++i) if(data[i]) ++nonzero;
        nonZeroPcmBytes.fetch_add(nonzero);
      }
    }
    return length;
  }
};

class cPluginTestOutput : public cPlugin {
public:
  const char *Version(void) override { return "0.1"; }
  const char *Description(void) override { return "CI audio sink, not a real output plugin"; }
  bool Initialize(void) override {
    new cTestAudioDevice; // owned by VDR's device registry
    return true;
  }
  cString SVDRPCommand(const char *command,const char *,int &) override {
    if(!strcasecmp(command,"BYTES"))
      return cString::sprintf("%llu %llu",pcmBytes.load(),nonZeroPcmBytes.load());
    return NULL;
  }
};

VDRPLUGINCREATOR(cPluginTestOutput);
