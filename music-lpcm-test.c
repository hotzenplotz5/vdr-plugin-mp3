// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-lpcm.h"
#include <cassert>
#include <cstdio>
#include <vector>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
}
int main() {
  const std::int32_t pair[4]={-8388608,8388607,0x123456,-0x123456};
  unsigned char group[12]={};
  mp3audio::PackLpcm24Pair(group,pair);
  const unsigned char expected[]={0x80,0x00,0x7f,0xff,0x12,0x34,0xed,0xcb,0x00,0xff,0x56,0xaa};
  assert(std::equal(group,group+12,expected));
  assert(mp3audio::Lpcm24Frames(1,2048)==0);
  assert(mp3audio::Lpcm24Frames(3,2048)==2);
  assert(mp3audio::Lpcm24Frames(1000,2048)==340);
  const AVCodec *codec=avcodec_find_decoder(AV_CODEC_ID_PCM_DVD);
  assert(codec);
  AVCodecContext *ctx=avcodec_alloc_context3(codec);
  AVFrame *frame=av_frame_alloc();
  AVPacket *pkt=av_packet_alloc();
  assert(ctx && frame && pkt && avcodec_open2(ctx,codec,nullptr)==0);
  for(unsigned rateCode=0;rateCode<4;++rateCode) {
    const int rates[]={48000,96000,44100,32000};
    for(unsigned pass=0;pass<3;++pass) {
      const bool wide=pass!=1;
      assert(av_new_packet(pkt,wide?15:7)==0);
      pkt->data[0]=0;
      pkt->data[1]=static_cast<unsigned char>((wide?0x80:0)|(rateCode<<4)|1);
      pkt->data[2]=0x80;
      if(wide) std::copy(group,group+12,pkt->data+3);
      else {
        pkt->data[3]=0x12;pkt->data[4]=0x34;
        pkt->data[5]=0xed;pkt->data[6]=0xcb;
      }
      assert(avcodec_send_packet(ctx,pkt)==0);
      assert(avcodec_receive_frame(ctx,frame)==0);
      assert(frame->sample_rate==rates[rateCode] && frame->ch_layout.nb_channels==2);
      assert(frame->nb_samples==(wide?2:1));
      if(wide) {
        assert(frame->format==AV_SAMPLE_FMT_S32);
        const auto *pcm=reinterpret_cast<const std::int32_t *>(frame->data[0]);
        for(unsigned i=0;i<4;++i) assert(pcm[i]==static_cast<std::int64_t>(pair[i])*256);
      } else {
        assert(frame->format==AV_SAMPLE_FMT_S16);
        const auto *pcm=reinterpret_cast<const std::int16_t *>(frame->data[0]);
        assert(pcm[0]==0x1234 && pcm[1]==-0x1235);
      }
      av_frame_unref(frame);av_packet_unref(pkt);
    }
  }
  av_packet_free(&pkt);av_frame_free(&frame);avcodec_free_context(&ctx);
  std::puts("MP3_LPCM24_FFMPEG_ROUNDTRIP=PASS");
}
