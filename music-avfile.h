// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_AVFILE_H
#define VDR_MP3_MUSIC_AVFILE_H
#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <strings.h>
#include <limits>
#include <vector>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/channel_layout.h>
#include <libavutil/mathematics.h>
#include <libavutil/mem.h>
#include <libswresample/swresample.h>
}

namespace mp3audio {
// Local, seekable audio only. Own the input descriptor and refuse secondary
// AVIO opens (including external MOV data references and network protocols).
inline bool AvMusicExtension(const char *path) {
  const char *ext=path?strrchr(path,'.'):nullptr;
  return ext && (!strcasecmp(ext,".m4a") || !strcasecmp(ext,".aac") ||
                 !strcasecmp(ext,".alac") || !strcasecmp(ext,".wma") ||
                 !strcasecmp(ext,".ape"));
}
class LocalAvFile {
  int fd=-1, stream=-1;
  AVIOContext *io=nullptr;
  AVFormatContext *format=nullptr;
  AVCodecContext *codec=nullptr;
  AVPacket *packet=nullptr;
  AVFrame *frame=nullptr;
  SwrContext *swr=nullptr;
  AVSampleFormat inputFormat=AV_SAMPLE_FMT_NONE;
  AVChannelLayout inputLayout{};
  bool draining=false, ended=false, failed=false;
  std::vector<int32_t> pending;
  size_t offset=0;
  int64_t seekTarget=-1;
  static int ReadInput(void *opaque,uint8_t *buf,int bytes) {
    auto &self=*static_cast<LocalAvFile *>(opaque);
    ssize_t n;
    do {n=read(self.fd,buf,static_cast<size_t>(bytes));} while(n<0 && errno==EINTR);
    return n>0?static_cast<int>(n):n==0?AVERROR_EOF:AVERROR(errno);
  }
  static int64_t SeekInput(void *opaque,int64_t pos,int whence) {
    auto &self=*static_cast<LocalAvFile *>(opaque);
    whence &= ~AVSEEK_FORCE;
    if(whence==AVSEEK_SIZE) {
      struct stat st{};
      return fstat(self.fd,&st)==0?st.st_size:AVERROR(errno);
    }
    const auto n=lseek(self.fd,pos,whence);
    return n<0?AVERROR(errno):n;
  }
  static int RejectSecondary(AVFormatContext *,AVIOContext **,const char *,int,AVDictionary **) {
    return AVERROR(EACCES);
  }
  void ResetConversion() {
    swr_free(&swr);
    av_channel_layout_uninit(&inputLayout);
    inputFormat=AV_SAMPLE_FMT_NONE;
  }
  int Fail() {failed=true;return -1;}
  int NextFrame() {
    if(ended) return 0;
    for(;;) {
      const int got=avcodec_receive_frame(codec,frame);
      if(got==AVERROR_EOF) {ended=true;return 0;}
      if(got==0) break;
      if(got!=AVERROR(EAGAIN) || draining) return Fail();
      int readResult;
      do {
        av_packet_unref(packet);
        readResult=av_read_frame(format,packet);
      } while(readResult>=0 && packet->stream_index!=stream);
      if(readResult==AVERROR_EOF) {
        draining=true;
        if(avcodec_send_packet(codec,nullptr)<0) return Fail();
      } else {
        if(readResult<0 || avcodec_send_packet(codec,packet)<0) return Fail();
        av_packet_unref(packet);
      }
    }
    if(frame->sample_rate!=rate || frame->ch_layout.nb_channels!=channels ||
       frame->nb_samples<=0 || frame->nb_samples>65536) return Fail();
    const auto fmt=static_cast<AVSampleFormat>(frame->format);
    if(!swr || inputFormat!=fmt || av_channel_layout_compare(&inputLayout,&frame->ch_layout)!=0) {
      ResetConversion();
      AVChannelLayout out{};
      av_channel_layout_default(&out,channels);
      const int rc=swr_alloc_set_opts2(&swr,&out,AV_SAMPLE_FMT_S32,rate,
                                      &frame->ch_layout,fmt,rate,0,nullptr);
      av_channel_layout_uninit(&out);
      if(rc<0 || !swr || swr_init(swr)<0 || av_channel_layout_copy(&inputLayout,&frame->ch_layout)<0)
        return Fail();
      inputFormat=fmt;
    }
    pending.resize(static_cast<size_t>(frame->nb_samples)*channels);
    uint8_t *dest[]={reinterpret_cast<uint8_t *>(pending.data())};
    // libswresample's C signature requires const input planes; use a
    // local pointer array rather than casting away pointer-level const.
    const uint8_t *source[2]={frame->extended_data[0],nullptr};
    if(av_sample_fmt_is_planar(fmt) && channels==2) source[1]=frame->extended_data[1];
    const int count=swr_convert(swr,dest,frame->nb_samples,source,frame->nb_samples);
    if(count!=frame->nb_samples || swr_get_delay(swr,rate)!=0) return Fail();
    offset=0;
    if(seekTarget>=0) {
      const auto *s=format->streams[stream];
      const int64_t pts=frame->best_effort_timestamp;
      if(pts==AV_NOPTS_VALUE) return Fail();
      const int64_t start=s->start_time==AV_NOPTS_VALUE?0:s->start_time;
      const int64_t at=av_rescale_q(pts-start,s->time_base,AVRational{1,rate});
      if(at>seekTarget) return Fail(); // never claim an overshot seek
      const int64_t discard=std::min<int64_t>(count,seekTarget-at);
      offset=static_cast<size_t>(discard)*channels;
      if(discard<count) seekTarget=-1;
    }
    av_frame_unref(frame);
    return count;
  }
public:
  int rate=0,channels=0,bitrate=0;
  int64_t durationSamples=-1;
  LocalAvFile()=default;
  LocalAvFile(const LocalAvFile&)=delete;
  LocalAvFile& operator=(const LocalAvFile&)=delete;
  ~LocalAvFile(){Close();}
  void Close() {
    ResetConversion();
    av_frame_free(&frame);av_packet_free(&packet);avcodec_free_context(&codec);
    if(format) avformat_close_input(&format);
    if(io){av_freep(&io->buffer);avio_context_free(&io);}
    if(fd>=0){close(fd);fd=-1;}
    pending.clear();offset=0;stream=-1;seekTarget=-1;
    draining=ended=failed=false;rate=channels=bitrate=0;durationSamples=-1;
  }
  bool Open(const char *path) {
    Close();
    if(!AvMusicExtension(path)) return false;
    fd=open(path,O_RDONLY|O_CLOEXEC|O_NONBLOCK);
    struct stat st{};
    if(fd<0 || fstat(fd,&st)<0 || !S_ISREG(st.st_mode)) {Close();return false;}
    auto *buffer=static_cast<uint8_t *>(av_malloc(32768));
    if(!buffer){Close();return false;}
    io=avio_alloc_context(buffer,32768,0,this,ReadInput,nullptr,SeekInput);
    if(!io){av_free(buffer);Close();return false;}
    format=avformat_alloc_context();
    if(!format){Close();return false;}
    format->pb=io;
    format->flags|=AVFMT_FLAG_CUSTOM_IO;
    format->io_open=RejectSecondary;
    format->probesize=1024*1024;
    format->max_analyze_duration=2*AV_TIME_BASE;
    AVDictionary *options=nullptr;
    av_dict_set(&options,"format_whitelist","mov,aac,asf,ape",0);
    const int opened=avformat_open_input(&format,nullptr,nullptr,&options);
    av_dict_free(&options);
    if(opened<0 || avformat_find_stream_info(format,nullptr)<0){Close();return false;}
    for(unsigned i=0;i<format->nb_streams;++i) {
      const auto *s=format->streams[i];
      if(s->codecpar->codec_type==AVMEDIA_TYPE_VIDEO && !(s->disposition&AV_DISPOSITION_ATTACHED_PIC)) {
        Close();return false;
      }
    }
    const AVCodec *decoder=nullptr;
    stream=av_find_best_stream(format,AVMEDIA_TYPE_AUDIO,-1,-1,&decoder,0);
    if(stream<0 || !decoder || (decoder->id!=AV_CODEC_ID_AAC && decoder->id!=AV_CODEC_ID_ALAC &&
       decoder->id!=AV_CODEC_ID_WMAV1 && decoder->id!=AV_CODEC_ID_WMAV2 &&
       decoder->id!=AV_CODEC_ID_WMAPRO && decoder->id!=AV_CODEC_ID_WMALOSSLESS &&
       decoder->id!=AV_CODEC_ID_APE)) {
      Close();return false;
    }
    const auto *s=format->streams[stream];
    codec=avcodec_alloc_context3(decoder);
    if(!codec || avcodec_parameters_to_context(codec,s->codecpar)<0 || avcodec_open2(codec,decoder,nullptr)<0) {
      Close();return false;
    }
    rate=codec->sample_rate;channels=codec->ch_layout.nb_channels;
    if(rate<8000 || rate>288000 || channels<1 || channels>2){Close();return false;}
    if(s->duration!=AV_NOPTS_VALUE && s->duration>=0)
      durationSamples=av_rescale_q(s->duration,s->time_base,AVRational{1,rate});
    else if(format->duration!=AV_NOPTS_VALUE && format->duration>=0)
      durationSamples=av_rescale_q(format->duration,AVRational{1,AV_TIME_BASE},AVRational{1,rate});
    bitrate=static_cast<int>(std::min<int64_t>(std::numeric_limits<int>::max(),std::max<int64_t>(0,format->bit_rate)));
    packet=av_packet_alloc();frame=av_frame_alloc();
    if(!packet || !frame || durationSamples<0){Close();return false;}
    return true;
  }
  const char *Tag(const char *key) const {
    if(!format) return nullptr;
    auto *entry=av_dict_get(format->streams[stream]->metadata,key,nullptr,0);
    if(!entry) entry=av_dict_get(format->metadata,key,nullptr,0);
    return entry?entry->value:nullptr;
  }
  // Returns interleaved full-scale S32 sample frames (not bytes).
  int Read(int32_t *out,unsigned frames) {
    if(!codec || failed || !out || !frames) return -1;
    unsigned done=0;
    while(done<frames) {
      if(offset==pending.size()) {
        const int next=NextFrame();
        if(next<=0) return done?static_cast<int>(done):next;
        if(offset==pending.size()) continue;
      }
      const unsigned take=std::min<unsigned>(frames-done,static_cast<unsigned>((pending.size()-offset)/channels));
      std::copy_n(pending.data()+offset,static_cast<size_t>(take)*channels,out+static_cast<size_t>(done)*channels);
      offset+=static_cast<size_t>(take)*channels;done+=take;
    }
    return static_cast<int>(done);
  }
  // The caller opens a fresh candidate before seeking, so failed/unsupported
  // seeks never destroy the current decoder. Decode and discard from a
  // one-second preroll; reject a missing/overshot timestamp.
  bool Seek(int64_t target) {
    if(!codec || target<0 || target>=durationSamples) return false;
    if(target==0) return true; // newly opened input
    const auto *s=format->streams[stream];
    const int64_t start=s->start_time==AV_NOPTS_VALUE?0:s->start_time;
    const int64_t early=std::max<int64_t>(0,target-rate);
    const int64_t ts=start+av_rescale_q(early,AVRational{1,rate},s->time_base);
    if(av_seek_frame(format,stream,ts,AVSEEK_FLAG_BACKWARD)<0) return false;
    avcodec_flush_buffers(codec);ResetConversion();
    av_packet_unref(packet);av_frame_unref(frame);
    pending.clear();offset=0;ended=draining=failed=false;seekTarget=target;
    while(seekTarget>=0) {
      if(NextFrame()<=0) return false;
    }
    return true;
  }
};
}
#endif
