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
#include <stdio.h>
#include <sys/ioctl.h>
#include <math.h>
#ifdef WITH_OSS
#include <sys/soundcard.h>
#endif

#include <mad.h>
#include <id3tag.h>

#include <vdr/player.h>
#include <vdr/plugin.h>
#include <vdr/ringbuffer.h>
#include <vdr/thread.h>
#include <vdr/tools.h>

#ifdef HAVE_MUSIC_LIBRARY
#include "music-replay-artwork.h"
#include "music-prefetch.h"
#include "music-lyrics-worker.h"
#include "music-replay-view.h"
static mp3library::ReplayArtworkWorker replayArtwork;
static mp3lyrics::Session replayLyrics;
#ifdef HAVE_MUSIC_ONLINE_METADATA
void ConfigureReplayLyrics(bool enabled) {replayLyrics.ConfigureOnline(enabled);}
#endif
void StopReplayArtwork(void) { replayArtwork.Stop(); replayLyrics.Stop(); }
#ifdef HAVE_MUSIC_ONLINE_COVERS
void ConfigureReplayOnlineCache(const std::string &path) { replayArtwork.ConfigureOnlineCache(path); }
#ifdef HAVE_MUSIC_ONLINE_METADATA
void ConfigureReplayAssignments(const std::string &catalog,const std::string &assignments,bool automatic) { replayArtwork.ConfigureAssignments(catalog,assignments,automatic); }
#endif
#endif
#endif
#include "music-resample.h"
#include "music-lpcm.h"
#include "lpcm-output-service.h"
#include "music-events.h"
mp3audio::EventBus mp3audio::playbackEvents;
#include "common.h"
#include "setup-mp3.h"
#include "player-mp3.h"
#include "data-mp3.h"
#include "decoder.h"
#include "decoder-core.h"

#ifndef NO_DEBUG
//#define DEBUG_MODE      // debug playmode changes
#define DEBUG_BGR       // debug backround scan thread
#define DEBUG_DELAY 300 // debug write/decode delays
//#define ACC_DUMP        // dump limiter lookup table to /tmp/limiter
#endif

#if !defined(NO_DEBUG) && defined(DEBUG_MODE)
#define dm(x) { (x); }
#else
#define dm(x) ; 
#endif

#if !defined(NO_DEBUG) && defined(DEBUG_BGR)
#define db(x) { (x); }
#else
#define db(x) ; 
#endif

// ----------------------------------------------------------------

#define MP3BUFSIZE (1024*1024)                               // output ringbuffer size
#define OUT_BITS 16                                          // output 16 bit samples to DVB driver
#define OUT_FACT (OUT_BITS/8*2)                              // output factor is 16 bit & 2 channels -> 4 bytes
// cResample
#define MAX_NSAMPLES (1152*7)                                // max. buffer for resampled frame
// cNormalize
#define MIN_GAIN   0.03                                      // min. gain required to launch the normalizer
#define MAX_GAIN   3.0                                       // max. allowed gain
#define USE_FAST_LIMITER
#define LIM_ACC    12                                        // bit, accuracy for lookup table
#define F_LIM_MAX  (mad_fixed_t)((1<<(MAD_F_FRACBITS+2))-1)  // max. value covered by lookup table
#define LIM_SHIFT  (MAD_F_FRACBITS-LIM_ACC)                  // shift value for table lookup
#define F_LIM_JMP  (mad_fixed_t)(1<<LIM_SHIFT)               // lookup table jump between values
// cLevel
#define POW_WIN 100                                          // window width for smoothing power values
#define EPSILON 0.00000000001                                // anything less than EPSILON is considered zero

// --- cResample ------------------------------------------------------------

// The resample code has been adapted from the madplay project
// (resample.c) found in the libmad distribution
   
using cResample = mp3audio::QualityResampler<mad_fixed_t,MAX_NSAMPLES>;

// --- cLevel ----------------------------------------------------------------

// The normalize algorithm and parts of the code has been adapted from the
// Normalize 0.7 project. (C) 1999-2002, Chris Vaill <cvaill@cs.columbia.edu>

// A little background on how normalize computes the volume
// of a wav file, in case you want to know just how your
// files are being munged:
//
// The volumes calculated are RMS amplitudes, which corre­
// spond (roughly) to perceived volume. Taking the RMS ampli­
// tude of an entire file would not give us quite the measure
// we want, though, because a quiet song punctuated by short
// loud parts would average out to a quiet song, and the
// adjustment we would compute would make the loud parts
// excessively loud.
//
// What we want is to consider the maximum volume of the
// file, and normalize according to that. We break up the
// signal into 100 chunks per second, and get the signal
// power of each chunk, in order to get an estimation of
// "instantaneous power" over time. This "instantaneous
// power" signal varies too much to get a good measure of the
// original signal's maximum sustained power, so we run a
// smoothing algorithm over the power signal (specifically, a
// mean filter with a window width of 100 elements). The max­
// imum point of the smoothed power signal turns out to be a
// good measure of the maximum sustained power of the file.
// We can then take the square root of the power to get maxi­
// mum sustained RMS amplitude.

class cLevel {
private:
  double maxpow;
  mad_fixed_t peak;
  struct Power {
    // smooth
    int npow, wpow;
    double powsum, pows[POW_WIN];
    // sum
    unsigned int nsum;
    double sum;
    } power[2];
  //
  inline void AddPower(struct Power *p, double pow);
public:
  void Init(void);
  void GetPower(struct mad_pcm *pcm);
  double GetLevel(void);
  double GetPeak(void);
  };

void cLevel::Init(void)
{
  for(int l=0 ; l<2 ; l++) {
    struct Power *p=&power[l];
    p->sum=p->powsum=0.0; p->wpow=p->npow=p->nsum=0;
    for(int i=POW_WIN-1 ; i>=0 ; i--) p->pows[i]=0.0;
    }
  maxpow=0.0; peak=0;
}

void cLevel::GetPower(struct mad_pcm *pcm)
{
  for(int i=0 ; i<pcm->channels ; i++) {
    struct Power *p=&power[i];
    mad_fixed_t *data=pcm->samples[i];
    for(int n=pcm->length ; n>0 ; n--) {
      if(*data < -peak) peak = -*data;
      if(*data >  peak) peak =  *data;
      double s=mad_f_todouble(*data++);
      p->sum+=(s*s);
      if(++(p->nsum)>=pcm->samplerate/100) {
        AddPower(p,p->sum/(double)p->nsum);
        p->sum=0.0; p->nsum=0;
        }
      }
    }
}

void cLevel::AddPower(struct Power *p, double pow)
{
  p->powsum+=pow;
  if(p->npow>=POW_WIN) {
    if(p->powsum>maxpow) maxpow=p->powsum;
    p->powsum-=p->pows[p->wpow];
    }
  else p->npow++;
  p->pows[p->wpow]=pow;
  p->wpow=(p->wpow+1) % POW_WIN;
}

double cLevel::GetLevel(void)
{
  if(maxpow<EPSILON) {
    // Either this whole file has zero power, or was too short to ever
    // fill the smoothing buffer.  In the latter case, we need to just
    // get maxpow from whatever data we did collect.

    if(power[0].powsum>maxpow) maxpow=power[0].powsum;
    if(power[1].powsum>maxpow) maxpow=power[1].powsum;
    }
  double level=sqrt(maxpow/(double)POW_WIN);     // adjust for the smoothing window size and root
  d(printf("norm: new volumen level=%f peak=%f\n",level,mad_f_todouble(peak)))
  return level;
}

double cLevel::GetPeak(void)
{
  return mad_f_todouble(peak);
}

// --- cNormalize ------------------------------------------------------------

class cNormalize {
private:
  mad_fixed_t gain;
  double d_limlvl, one_limlvl;
  mad_fixed_t limlvl;
  bool dogain, dolimit;
#ifdef DEBUG
  // stats
  unsigned long limited, clipped, total;
  mad_fixed_t peak;
#endif
  // limiter
#ifdef USE_FAST_LIMITER
  mad_fixed_t *table, tablestart;
  int tablesize;
  inline mad_fixed_t FastLimiter(mad_fixed_t x);
#endif
  inline mad_fixed_t Limiter(mad_fixed_t x);
public:
  cNormalize(void);
  ~cNormalize();
  void Init(double Level, double Peak);
  void Stats(void);
  void AddGain(struct mad_pcm *pcm);
  };

cNormalize::cNormalize(void)
{
  d_limlvl=(double)MP3Setup.LimiterLevel/100.0;
  one_limlvl=1-d_limlvl;
  limlvl=mad_f_tofixed(d_limlvl);
  d(printf("norm: lim_lev=%f lim_acc=%d\n",d_limlvl,LIM_ACC))

#ifdef USE_FAST_LIMITER
  mad_fixed_t start=limlvl & ~(F_LIM_JMP-1);
  tablestart=start;
  tablesize=(unsigned int)(F_LIM_MAX-start)/F_LIM_JMP + 2;
  table=new mad_fixed_t[tablesize];
  if(table) {
    d(printf("norm: table size=%d start=%08x jump=%08x\n",tablesize,start,F_LIM_JMP))
    for(int i=0 ; i<tablesize ; i++) {
      table[i]=Limiter(start);
      start+=F_LIM_JMP;
      }
    tablesize--; // avoid a -1 in FastLimiter()

    // do a quick accuracy check, just to be sure that FastLimiter() is working
    // as expected :-)
#ifdef ACC_DUMP
    FILE *out=fopen("/tmp/limiter","w");
#endif
    mad_fixed_t maxdiff=0;
    for(mad_fixed_t x=F_LIM_MAX ; x>=limlvl ; x-=mad_f_tofixed(1e-4)) {
      mad_fixed_t diff=mad_f_abs(Limiter(x)-FastLimiter(x));
      if(diff>maxdiff) maxdiff=diff;
#ifdef ACC_DUMP
      fprintf(out,"%0.10f\t%0.10f\t%0.10f\t%0.10f\t%0.10f\n",
        mad_f_todouble(x),mad_f_todouble(Limiter(x)),mad_f_todouble(FastLimiter(x)),mad_f_todouble(diff),mad_f_todouble(maxdiff));
      if(ferror(out)) break;
#endif
      }
#ifdef ACC_DUMP
    fclose(out);
#endif
    d(printf("norm: accuracy %.12f\n",mad_f_todouble(maxdiff)))
    if(mad_f_todouble(maxdiff)>1e-6) {
      esyslog("ERROR: accuracy check failed, normalizer disabled");
      delete table; table=0;
      }
    }
  else esyslog("ERROR: no memory for lookup table, normalizer disabled");
#endif // USE_FAST_LIMITER
}

cNormalize::~cNormalize()
{
#ifdef USE_FAST_LIMITER
  delete[] table;
#endif
}

void cNormalize::Init(double Level, double Peak)
{
  double Target=(double)MP3Setup.TargetLevel/100.0;
  double dgain=Target/Level;
  if(dgain>MAX_GAIN) dgain=MAX_GAIN;
  gain=mad_f_tofixed(dgain);
  // Check if we actually need to apply a gain
  dogain=(Target>0.0 && fabs(1-dgain)>MIN_GAIN);
#ifdef USE_FAST_LIMITER
  if(!table) dogain=false;
#endif
  // Check if we actually need to do limiting:
  // we have to if limiter is enabled, if gain>1 and if the peaks will clip.
  dolimit=(d_limlvl<1.0 && dgain>1.0 && Peak*dgain>1.0);
#ifdef DEBUG
  printf("norm: gain=%f dogain=%d dolimit=%d (target=%f level=%f peak=%f)\n",dgain,dogain,dolimit,Target,Level,Peak);
  limited=clipped=total=0; peak=0;
#endif
}

void cNormalize::Stats(void)
{
#ifdef DEBUG
  if(total)
    printf("norm: stats tot=%ld lim=%ld/%.3f%% clip=%ld/%.3f%% peak=%.3f\n",
           total,limited,(double)limited/total*100.0,clipped,(double)clipped/total*100.0,mad_f_todouble(peak));
#endif
}

mad_fixed_t cNormalize::Limiter(mad_fixed_t x)
{
// Limiter function:
//
//        / x                                                (for x <= lev)
//   x' = |
//        \ tanh((x - lev) / (1-lev)) * (1-lev) + lev        (for x > lev)
//
// call only with x>=0. For negative samples, preserve sign outside this function
//
// With limiter level = 0, this is equivalent to a tanh() function;
// with limiter level = 1, this is equivalent to clipping.

  if(x>limlvl) {
#ifdef DEBUG
    if(x>MAD_F_ONE) clipped++;
    limited++;
#endif
    x=mad_f_tofixed(tanh((mad_f_todouble(x)-d_limlvl) / one_limlvl) * one_limlvl + d_limlvl);
    }
  return x;
}

#ifdef USE_FAST_LIMITER
mad_fixed_t cNormalize::FastLimiter(mad_fixed_t x)
{
// The fast algorithm is based on a linear interpolation between the
// the values in the lookup table. Relays heavly on libmads fixed point format.

  if(x>limlvl) {
    int i=(unsigned int)(x-tablestart)/F_LIM_JMP;
#ifdef DEBUG
    if(x>MAD_F_ONE) clipped++;
    limited++;
    if(i>=tablesize) printf("norm: overflow x=%f x-ts=%f i=%d tsize=%d\n",
                            mad_f_todouble(x),mad_f_todouble(x-tablestart),i,tablesize);
#endif
    mad_fixed_t r=x & (F_LIM_JMP-1);
    x=MAD_F_ONE;
    if(i<tablesize) {
      mad_fixed_t *ptr=&table[i];
      x=*ptr;
      mad_fixed_t d=*(ptr+1)-x;
      //x+=mad_f_mul(d,r)<<LIM_ACC;                // this is not accurate as mad_f_mul() does >>MAD_F_FRACBITS
                                                   // which is senseless in the case of following <<LIM_ACC.
      x+=((long long)d*(long long)r)>>LIM_SHIFT;   // better, don't know if works on all machines
      }
    }
  return x;
}
#endif

#ifdef USE_FAST_LIMITER
#define LIMITER_FUNC FastLimiter
#else
#define LIMITER_FUNC Limiter
#endif

void cNormalize::AddGain(struct mad_pcm *pcm)
{
  if(dogain) {
    for(int i=0 ; i<pcm->channels ; i++) {
      mad_fixed_t *data=pcm->samples[i];
#ifdef DEBUG
      total+=pcm->length;
#endif
      if(dolimit) {
        for(int n=pcm->length ; n>0 ; n--) {
          mad_fixed_t s=mad_f_mul(*data,gain);
          if(s<0) {
            s=-s;
#ifdef DEBUG
            if(s>peak) peak=s;
#endif
            s=LIMITER_FUNC(s);
            s=-s;
            }
          else {
#ifdef DEBUG
            if(s>peak) peak=s;
#endif
            s=LIMITER_FUNC(s);
            }
          *data++=s;
          }
        }
      else {
        for(int n=pcm->length ; n>0 ; n--) {
          mad_fixed_t s=mad_f_mul(*data,gain);
#ifdef DEBUG
          if(s>peak) peak=s;
          else if(-s>peak) peak=-s;
#endif
          if(s>MAD_F_ONE) s=MAD_F_ONE;   // do clipping
          if(s<-MAD_F_ONE) s=-MAD_F_ONE;
          *data++=s;
          }
        }
      }
    }
}

// --- cScale ----------------------------------------------------------------

// The dither code has been adapted from the madplay project
// (audio.c) found in the libmad distribution

enum eAudioMode { amRoundBE, amDitherBE, amRoundLE, amDitherLE };

class cScale {
private:
  enum { MIN=-MAD_F_ONE, MAX=MAD_F_ONE - 1 };
#ifdef DEBUG
  // audio stats
  unsigned long clipped_samples;
  mad_fixed_t peak_clipping;
  mad_fixed_t peak_sample;
#endif
  // dither
  struct dither {
    mad_fixed_t error[3];
    mad_fixed_t random;
    } leftD, rightD;
  //
  inline mad_fixed_t Clip(mad_fixed_t sample, bool stats=true);
  inline unsigned long Prng(unsigned long state);
  signed long LinearRound(mad_fixed_t sample, unsigned bits=OUT_BITS);
  signed long LinearDither(mad_fixed_t sample, struct dither *dither, unsigned bits=OUT_BITS);
public:
  void Init(void);
  void Stats(void);
  void ResetDither(void) { memset(&leftD,0,sizeof(leftD)); memset(&rightD,0,sizeof(rightD)); }
  unsigned int ScaleBlock24(unsigned char *data,unsigned int size,unsigned int &nsamples,const mad_fixed_t * &left,const mad_fixed_t * &right,bool dithered);
  unsigned int ScaleBlock(unsigned char *data, unsigned int size, unsigned int &nsamples, const mad_fixed_t * &left, const mad_fixed_t * &right, eAudioMode mode);
  };

void cScale::Init(void)
{
#ifdef DEBUG
  clipped_samples=0; peak_clipping=peak_sample=0;
#endif
  memset(&leftD,0,sizeof(leftD));
  memset(&rightD,0,sizeof(rightD));
}

void cScale::Stats(void)
{
#ifdef DEBUG
  printf("mp3: scale stats clipped=%ld peak_clip=%f peak=%f\n",
         clipped_samples,mad_f_todouble(peak_clipping),mad_f_todouble(peak_sample));
#endif
}

// gather signal statistics while clipping
mad_fixed_t cScale::Clip(mad_fixed_t sample, bool stats)
{
#ifndef DEBUG
  if (sample > MAX) sample = MAX;
  if (sample < MIN) sample = MIN;
#else
  if(!stats) {
    if (sample > MAX) sample = MAX;
    if (sample < MIN) sample = MIN;
    }
  else {
    if (sample >= peak_sample) {
      if (sample > MAX) {
        ++clipped_samples;
        if (sample - MAX > peak_clipping)
	  peak_clipping = sample - MAX;
        sample = MAX;
        }
      peak_sample = sample;
      }
    else if (sample < -peak_sample) {
      if (sample < MIN) {
        ++clipped_samples;
        if (MIN - sample > peak_clipping)
	  peak_clipping = MIN - sample;
        sample = MIN;
        }
      peak_sample = -sample;
      }
    }
#endif
  return sample;
}

// generic linear sample quantize routine
signed long cScale::LinearRound(mad_fixed_t sample, unsigned bits)
{
  // round
  sample += (1L << (MAD_F_FRACBITS - bits));
  // clip
  sample=Clip(sample);
  // quantize and scale
  return sample >> (MAD_F_FRACBITS + 1 - bits);
}

// 32-bit pseudo-random number generator
unsigned long cScale::Prng(unsigned long state)
{
  return (state * 0x0019660dL + 0x3c6ef35fL) & 0xffffffffL;
}

// generic linear sample quantize and dither routine
signed long cScale::LinearDither(mad_fixed_t sample, struct dither *dither, unsigned bits)
{
  // noise shape
  sample += dither->error[0] - dither->error[1] + dither->error[2];
  dither->error[2] = dither->error[1];
  dither->error[1] = dither->error[0] / 2;
  // bias
  mad_fixed_t output = sample + (1L << (MAD_F_FRACBITS + 1 - bits - 1));
  const int scalebits = MAD_F_FRACBITS + 1 - bits;
  const mad_fixed_t mask = (1L << scalebits) - 1;
  // dither
  const mad_fixed_t random = Prng(dither->random);
  output += (random & mask) - (dither->random & mask);
  dither->random = random;
  // clip
  output=Clip(output);
  sample=Clip(sample,false);
  // quantize
  output &= ~mask;
  // error feedback
  dither->error[0] = sample - output;
  // scale
  return output >> scalebits;
}

#define PUT_BE(data,sample) { *data++=(sample)>>8; *data++=(sample)>>0; }
#define PUT_LE(data,sample) { *data++=(sample)>>0; *data++=(sample)>>8; }

// write a block of signed 16-bit PCM samples
unsigned int cScale::ScaleBlock(unsigned char *data, unsigned int size, unsigned int &nsamples, const mad_fixed_t * &left, const mad_fixed_t * &right, eAudioMode mode)
{
  unsigned int len=size/OUT_FACT;
  if(len>nsamples) { len=nsamples; size=len*OUT_FACT; }
  nsamples-=len;
  switch(mode) {
    case amRoundBE:
      while(len--) {
        signed int sample=LinearRound(*left++);
        PUT_BE(data,sample);
        if(right) sample=LinearRound(*right++);
        PUT_BE(data,sample);
        }
      break;
    case amDitherBE:
      while(len--) {
	signed int sample=LinearDither(*left++,&leftD);
        PUT_BE(data,sample);
	if(right) sample=LinearDither(*right++,&rightD);
        PUT_BE(data,sample);
        }
      break;
    case amRoundLE:
      while(len--) {
        signed int sample=LinearRound(*left++);
        PUT_LE(data,sample);
        if(right) sample=LinearRound(*right++);
        PUT_LE(data,sample);
        }
      break;
    case amDitherLE:
      while(len--) {
	signed int sample=LinearDither(*left++,&leftD);
        PUT_LE(data,sample);
	if(right) sample=LinearDither(*right++,&rightD);
        PUT_LE(data,sample);
        }
      break;
    }
 return size;
}

// Pack only complete DVD LPCM groups; leave an odd frame for the
// existing S16 packet path. Never append a synthetic sample or drop one.
unsigned int cScale::ScaleBlock24(unsigned char *data,unsigned int size,unsigned int &nsamples,
                                  const mad_fixed_t * &left,const mad_fixed_t * &right,bool dithered)
{
  const unsigned frames=mp3audio::Lpcm24Frames(nsamples,size);
  nsamples-=frames;
  for(unsigned i=0;i<frames;i+=2) {
    std::int32_t pair[4];
    for(unsigned frame=0;frame<2;++frame) {
      const auto l=dithered?LinearDither(*left++,&leftD,24):LinearRound(*left++,24);
      const auto r=right?(dithered?LinearDither(*right++,&rightD,24):LinearRound(*right++,24)):l;
      pair[2*frame]=static_cast<std::int32_t>(l);
      pair[2*frame+1]=static_cast<std::int32_t>(r);
    }
    mp3audio::PackLpcm24Pair(data,pair);
    data+=12;
  }
  return frames*6;
}

// --- cShuffle ----------------------------------------------------------------

class cShuffle {
private:
  int *shuffle, max;
  unsigned int seed;
  //
  int Index(int pos);
public:
  cShuffle(void);
  ~cShuffle();
  void Shuffle(int num, int curr);
  void Del(int pos);
  void Flush(void);
  int First(void);
  int Next(int curr);
  int Prev(int curr);
  int Goto(int pos, int curr);
  };

cShuffle::cShuffle(void)
{
  shuffle=0; max=0;
  seed=time(0);
}

cShuffle::~cShuffle(void)
{
  Flush();
}

void cShuffle::Flush(void)
{
  delete shuffle; shuffle=0;
  max=0;
}

int cShuffle::Index(int pos)
{
  if(pos>=0)
    for(int i=0; i<max; i++) if(shuffle[i]==pos) return i;
  return -1;
}

void cShuffle::Shuffle(int num, int curr)
{
  int oldmax=0;
  if(num!=max) {
    int *ns=new int[num];
    if(shuffle) {
      if(num>max) {
        memcpy(ns,shuffle,max*sizeof(int));
        oldmax=max;
        }
      delete shuffle;
      }
    shuffle=ns; max=num;
    }
  if(!oldmax) curr=-1;
  for(int i=oldmax ; i<max ; i++) shuffle[i]=i;

  int in=Index(curr)+1; if(in<0) in=0;
  if((max-in)>=2) {
    for(int i=in ; i<max ; i++) {
      int ran=(rand_r(&seed) % ((max-in)*4-4))/4; ran+=((ran+in) >= i);
      int t=shuffle[i];
      shuffle[i]=shuffle[ran+in];
      shuffle[ran+in]=t;
      }
    }
#ifdef DEBUG
  printf("shuffle: order (%d , %d -> %d) ",num,curr,in);
  for(int i=0 ; i<max ; i++) printf("%d ",shuffle[i]);
  printf("\n");
#endif
}

void cShuffle::Del(int pos)
{
  int i=Index(pos);
  if(i>=0) {
    if(i+1<max) memmove(&shuffle[i],&shuffle[i+1],(max-i-1)*sizeof(int));
    max--;
    }
}

int cShuffle::First(void)
{
  return max>0 && shuffle ? shuffle[0] : -1;
}

int cShuffle::Next(int curr)
{
  int i=Index(curr);
  return (i>=0 && i+1<max) ? shuffle[i+1] : -1;
}

int cShuffle::Prev(int curr)
{
  int i=Index(curr);
  return (i>0) ? shuffle[i-1] : -1;
}

int cShuffle::Goto(int pos, int curr)
{
  int i=Index(curr);
  int g=Index(pos);
  if(g>=0) {
    if(g<i) {
      for(int l=g; l<i; l++) shuffle[l]=shuffle[l+1];
      shuffle[i]=pos;
      }
    else if(g>i) {
      for(int l=g; l>i+1; l--) shuffle[l]=shuffle[l-1];
      shuffle[i+1]=pos;
      }
#ifdef DEBUG
    printf("shuffle: goto order (%d -> %d , %d -> %d) ",pos,g,curr,i);
    for(int i=0 ; i<max ; i++) printf("%d ",shuffle[i]);
    printf("\n");
#endif
    return pos;
    }
  return -1;
}

// --- cPlayManager ------------------------------------------------------------

#define SCANNED_ID3 1
#define SCANNED_LVL 2

cPlayManager *mgr=0;

cPlayManager::cPlayManager(void)
{
  curr=0; currIndex=maxIndex=-1;
  scan=0; stopscan=true; shutdown=scanRequested=false;
  throttle=false; release=false; queueRevision=eventQueueRevision=0; scanMode=0;
  play=playEntry=0; playNew=eol=false;
  shuffle=new cShuffle;
  loopMode=(MP3Setup.InitLoopMode>0);
  shuffleMode=(MP3Setup.InitShuffleMode>0);
  QueueChanged();
#ifdef HAVE_MUSIC_LIBRARY
  prefetch.reset(new mp3library::PrefetchWorker<cSong>([](cSong &song) {
    cDecoder *decoder=song.Decoder();
    if(!decoder || decoder->IsStream() || !decoder->Start()) return false;
    song.PublishInfo(song.Info(true));
    return true;
  }));
#endif
}

cPlayManager::~cPlayManager()
{
  {
    cMutexLock guard(&listMutex);
    shutdown=stopscan=true; release=true;
    bgCond.Broadcast();
  }
  // Do not force-cancel a thread that still owns a decoder or source.
  // An uninterruptible filesystem call can still delay plugin shutdown.
  if(worker.joinable()) worker.join();
#ifdef HAVE_MUSIC_LIBRARY
  prefetch->Stop();
#endif
  Release();
  list.Clear();
  delete shuffle;
}

void cPlayManager::RequestScan(void)
{
  // listMutex held by caller.
  if(!shutdown && !stopscan && scanMode>0) {
    scanRequested=true;
    if(scan && scan==curr) release=true;
    bgCond.Broadcast();
  }
}

void cPlayManager::ThrottleWait(void)
{
  while(!shutdown && !stopscan && !release && throttle)
    bgCond.Wait(listMutex);
}

void cPlayManager::Action(void)
{
  dsyslog("mp3: background scan worker started");
  if(nice(5)<0);
  listMutex.Lock();
  while(!shutdown) {
    while(!shutdown && (!scanRequested || stopscan || throttle))
      bgCond.Wait(listMutex);
    if(shutdown) break;
    scanRequested=false; release=false;
    const unsigned long long generation=queueRevision;
    const int mode=scanMode;
    for(int pass=1; pass<=mode && pass<=2 && !shutdown && !stopscan && !release; ++pass) {
      const int mask=pass==1 ? SCANNED_ID3 : SCANNED_LVL;
      for(cSong *entry=list.First(); entry; entry=list.Next(entry)) {
        ThrottleWait();
        if(shutdown || stopscan || release || generation!=queueRevision) break;
        if(entry==curr || entry==playEntry || (entry->user & mask)) continue;
        scan=entry;
        db(printf("mgr: scanning pass %d %s\n",pass,entry->Name()))
        // Queue rows are path/metadata objects only. The worker can continue
        // owning this independent decoder even if the queue is replaced.
        std::unique_ptr<cSong> work(new cSong(entry));
        listMutex.Unlock();
        cSongInfo *si=work->Info(true);
        int scanned=SCANNED_ID3;
        if(si && si->Level>0.0) scanned|=SCANNED_LVL;
        if(pass==2 && !(scanned & SCANNED_LVL) && !release) {
          cDecoder *dec=work->Decoder();
          if(dec && !dec->IsStream() && dec->Start()) {
            cLevel level;
            level.Init();
            bool go=true;
            while(go && !release) {
              if(throttle) {
                listMutex.Lock(); ThrottleWait(); listMutex.Unlock();
                if(release) break;
              }
              struct Decode *ds=dec->Decode();
              switch(ds->status) {
                case dsPlay: level.GetPower(ds->pcm); break;
                case dsSkip:
                case dsSoftError: break;
                case dsEof:
                  {
                  double l=level.GetLevel();
                  if(l>0.0) {
                    cSongInfo *info=dec->SongInfo(false);
                    cFileInfo *fi=dec->FileInfo();
                    if(info && fi) {
                      info->Level=l; info->Peak=level.GetPeak();
                      InfoCache.Cache(info,fi);
                    }
                  }
                  }
                  // fall through
                case dsOK:
                case dsError:
                  scanned|=SCANNED_LVL; go=false; break;
              }
            }
            dec->Stop();
          } else {
            scanned|=SCANNED_LVL;
          }
          si=work->Info(false);
        }
        work->PublishInfo(si);
        cSongInfo snapshot;
        const bool valid=work->CopyDisplayInfo(snapshot);
        listMutex.Lock();
        if(generation==queueRevision && scan==entry) {
          entry->user|=scanned;
          if(valid) entry->PublishInfo(&snapshot);
        }
        scan=0;
        // Decoder/source destruction also stays outside the shared lock.
        listMutex.Unlock();
        work.reset();
        listMutex.Lock();
        if(shutdown || stopscan || release || generation!=queueRevision) break;
      }
    }
  }
  scan=0;
  listMutex.Unlock();
  dsyslog("mp3: background scan worker ended");
}

void cPlayManager::Throttle(bool thr)
{
  cMutexLock guard(&listMutex);
  if(scanMode>0 && throttle!=thr) {
    throttle=thr;
    if(!thr) bgCond.Broadcast();
  }
}

void cPlayManager::QueueChanged(void)
{
#ifdef HAVE_MUSIC_LIBRARY
  nextDisplay=nullptr;
  if(curr && !eol) {
    if(shuffleMode) {
      const int index=shuffle->Next(currIndex);
      if(index>=0)nextDisplay=list.Get(index);
      // A shuffled loop wrap is deliberately unknown until reshuffling.
    } else {
      nextDisplay=list.cList<cSong>::Next(curr);
      if(!nextDisplay && loopMode)nextDisplay=list.First();
    }
  }
#endif
  mp3audio::playbackEvents.Queue(eventQueueRevision,currIndex+1,maxIndex+1,loopMode,shuffleMode);
}

void cPlayManager::QueuePage(MP3QueuePageV1 &page)
{
  cMutexLock guard(&listMutex);
  page.revision=eventQueueRevision;
  page.selected=static_cast<uint32_t>(currIndex+1);
  page.total=static_cast<uint32_t>(maxIndex+1);
  page.count=0;
  if(page.offset>=page.total) return;
  cSong *song=list.Get(static_cast<int>(page.offset));
  while(song && page.count<page.limit) {
    auto &row=page.rows[page.count];
    row.position=page.offset+page.count+1;
    row.trackId=song->CatalogTrackId();
#ifdef HAVE_MUSIC_LIBRARY
    if(song->IsCatalogTrack()) {
      strn0cpy(row.title,song->CatalogTitle().c_str(),sizeof(row.title));
      strn0cpy(row.artist,song->CatalogArtist().c_str(),sizeof(row.artist));
      strn0cpy(row.album,song->CatalogAlbum().c_str(),sizeof(row.album));
    }
#endif
    // Classic rows retain their position, but no filename/URL is exported.
    ++page.count;
    song=list.cList<cSong>::Next(song);
  }
}

void cPlayManager::SetLoop(bool enabled)
{
  cMutexLock guard(&listMutex);
  if(loopMode!=enabled) ToggleLoop();
}

void cPlayManager::SetShuffle(bool enabled)
{
  cMutexLock guard(&listMutex);
  if(shuffleMode!=enabled) ToggleShuffle();
}

void cPlayManager::ToggleShuffle(void)
{
  cMutexLock guard(&listMutex);
  shuffleMode=!shuffleMode;
#ifdef HAVE_MUSIC_LIBRARY
  prefetch->Cancel();
#endif
  d(printf("mgr: shuffle mode toggled : %d\n",shuffleMode))
  if(shuffleMode && !eol) {
    curr=0; currIndex=-1;
    shuffle->Shuffle(maxIndex+1,-1);
    Next();
    }
  QueueChanged();
}

void cPlayManager::ToggleLoop(void)
{
  cMutexLock guard(&listMutex);
  loopMode=!loopMode;
#ifdef HAVE_MUSIC_LIBRARY
  prefetch->Cancel();
#endif
  d(printf("mgr: loop mode toggled : %d\n",loopMode))
  QueueChanged();
}

bool cPlayManager::Info(int num, cMP3PlayInfo *pi,bool modernDetails)
{
  cMutexLock guard(&listMutex);
  cSong *s;
  int idx=num-1;
  if(idx<0) { idx=currIndex; s=curr; }
  else      { s=list.Get(idx); }
  memset(pi,0,sizeof(*pi));
  pi->Num=idx+1;
  pi->MaxNum=maxIndex+1;
  pi->Loop=loopMode;
  pi->Shuffle=shuffleMode;
  bool res=false;
  (void)modernDetails;
  if(s) {
    strn0cpy(pi->Title,s->Name(),sizeof(pi->Title));
#ifdef HAVE_MUSIC_LIBRARY
    if(modernDetails && s->IsCatalogTrack()) {
      if(!s->CatalogTitle().empty())strn0cpy(pi->Title,s->CatalogTitle().c_str(),sizeof(pi->Title));
      strn0cpy(pi->Artist,s->CatalogArtist().c_str(),sizeof(pi->Artist));
      strn0cpy(pi->Album,s->CatalogAlbum().c_str(),sizeof(pi->Album));
      strn0cpy(pi->Genre,s->CatalogGenre().c_str(),sizeof(pi->Genre));
      pi->Disc=s->CatalogDisc();pi->TrackNumber=s->CatalogNumber();pi->Year=s->CatalogYear();
      strn0cpy(pi->FileFormat,mp3library::ReplayFileFormat(s->Name()).c_str(),sizeof(pi->FileFormat));
      if(num<0 && !eol && nextDisplay) {
        const auto &title=nextDisplay->CatalogTitle();
        strn0cpy(pi->NextTitle,title.empty()?nextDisplay->Name():title.c_str(),sizeof(pi->NextTitle));
        strn0cpy(pi->NextArtist,nextDisplay->CatalogArtist().c_str(),sizeof(pi->NextArtist));
      }
    }
#endif
    strn0cpy(pi->Filename,s->FullPath(),sizeof(pi->Filename));
    cSongInfo snapshot;
    if((s==playEntry && play && play->CopyDisplayInfo(snapshot)) || s->CopyDisplayInfo(snapshot)) {
      const cSongInfo *si=&snapshot;
      static const char *modestr[] = { "Mono","Dual","Joint-Stereo","Stereo" };

      if(si->Title)  strn0cpy(pi->Title,si->Title,sizeof(pi->Title));
      if(si->Artist) strn0cpy(pi->Artist,si->Artist,sizeof(pi->Artist));
      if(si->Album)  strn0cpy(pi->Album,si->Album,sizeof(pi->Album));
      if(si->ChMode>=0 && si->ChMode<4)
        strn0cpy(pi->SMode,modestr[si->ChMode],sizeof(pi->SMode));
      if(!modernDetails || si->Year>0) pi->Year=si->Year;
#ifdef HAVE_MUSIC_LIBRARY
      if(modernDetails) pi->Channels=si->Channels;
#endif
      pi->SampleFreq=si->SampleFreq;
      pi->Bitrate=si->Bitrate;
      pi->MaxBitrate=si->MaxBitrate;
      res=true;
      }
    }
  pi->Hash=MakeHashBuff((char *)pi,(char *)&pi->Loop-(char *)pi);
  return res;
}

void cPlayManager::Add(cPlayList *pl,bool replace)
{
  cMutexLock lock(&listMutex);
  // Replace as one queue transaction, so the player never sees an empty
  // intermediate queue between Flush and Add.
  if(replace) Flush(false);
  bool real=false;
  for(cSong *song=pl->First(); song; song=pl->cList<cSong>::Next(song)) {
    cSong *ns=new cSong(song);
    list.Add(ns);
    real=true;
    }
  if(real) {
    ++eventQueueRevision;
    scanMode=MP3Setup.BgrScan;
    stopscan=scanMode<=0;
    if(stopscan) { release=true; bgCond.Broadcast(); }
    if(!stopscan && !worker.joinable()) {
      try {
        worker=std::thread(&cPlayManager::Action,this);
      } catch(const std::exception &e) {
        esyslog("mp3: cannot start background scanner: %s",e.what());
        stopscan=true;
      }
    }
    RequestScan();
    maxIndex=list.Count()-1;
    if(shuffleMode) shuffle->Shuffle(maxIndex+1,currIndex);
    if(!curr) Next();
    QueueChanged();
    } else if(replace) QueueChanged();
}

void cPlayManager::Flush(bool notify)
{
  cMutexLock guard(&listMutex);
  Halt(false);
  // Neither worker retains a queue-row pointer across this invalidation.
  // Their independent song objects keep the source alive until I/O ends.
  ++queueRevision; scan=playEntry=0;
  list.Clear();
  maxIndex=-1;
  shuffle->Flush();
  ++eventQueueRevision;
  if(notify) QueueChanged();
}

void cPlayManager::Halt(bool notify)
{
  cMutexLock guard(&listMutex);
  curr=0; currIndex=-1;
#ifdef HAVE_MUSIC_LIBRARY
  nextDisplay=nullptr;
#endif
  playNew=true; eol=false;
#ifdef HAVE_MUSIC_LIBRARY
  prefetch->Cancel();
#endif
  stopscan=true; release=true; scanRequested=false;
  bgCond.Broadcast();
  if(notify) QueueChanged();
}

bool cPlayManager::Next(void)
{
  cMutexLock lock(&listMutex);
  int ni;
  cSong *n;
  if(shuffleMode) {
    if(curr) {
      ni=shuffle->Next(currIndex);
      if(ni<0) {
        if(loopMode || eol) {
          shuffle->Shuffle(maxIndex+1,-1);
          ni=shuffle->First();
          }
        else eol=true;
        }
      }
    else
      ni=shuffle->First();
    n=(ni>=0) ? list.Get(ni) : 0;
    }
  else {
    if(curr) {
      n=list.cList<cSong>::Next(curr);
      if(!n) {
        if(loopMode || eol) n=list.First();
        else eol=true;
        }
      }
    else
      n=list.First();
    ni=n ? n->Index() : -1;
    }
  if(n) {
    curr=n; currIndex=ni;
    playNew=true; eol=false;
    RequestScan();
    d(printf("mgr: next -> %d\n",currIndex))
    QueueChanged();
    return true;
    }
  return false;
}

bool cPlayManager::Prev(void)
{
  cMutexLock lock(&listMutex);
  int ni;
  cSong *n;
  if(shuffleMode) {
    ni=shuffle->Prev(currIndex);
    n=(ni>=0) ? list.Get(ni) : 0;
    }
  else {
    n=list.cList<cSong>::Prev(curr);
    ni=n ? n->Index() : -1;
    }
  if(n) {
    curr=n; currIndex=ni;
    playNew=true; eol=false;
    RequestScan();
    d(printf("mgr: prev -> %d\n",currIndex))
    QueueChanged();
    return true;
    }
  return false;
}

void cPlayManager::Goto(int num)
{
  cMutexLock lock(&listMutex);
  if(num>0 && num<=maxIndex+1) {
    int idx=num-1;
    if(shuffleMode) {
      if(eol) {
        shuffle->Shuffle(maxIndex+1,-1);
        currIndex=shuffle->Goto(idx,-1);
        }
      else
        currIndex=shuffle->Goto(idx,currIndex);
      }
    else
      currIndex=idx;
    curr=(currIndex>=0) ? list.Get(currIndex) : 0;
    playNew=true; eol=false;
    RequestScan();
    d(printf("mgr: goto -> %d\n",currIndex))
    QueueChanged();
    }
}

#ifdef HAVE_MUSIC_LIBRARY
void cPlayManager::PrefetchNext(void)
{
  // Peek only: do not advance the visible queue, reshuffle, or mutate EOL.
  // A shuffle wrap chooses a new order later, so it has no known candidate.
  cSong *next=nullptr;
  if(curr && curr->IsCatalogTrack() && !eol) {
    if(shuffleMode) {
      const int index=shuffle->Next(currIndex);
      if(index>=0) next=list.Get(index);
    } else {
      next=list.cList<cSong>::Next(curr);
      if(!next && loopMode) next=list.First();
    }
  }
  if(next && next->IsCatalogTrack() && next!=curr) {
    try {
      if(prefetch->Submit(queueRevision,next->Index(),std::unique_ptr<cSong>(new cSong(next)))) return;
    } catch(...) {}
  }
  prefetch->Cancel();
}
#endif

cSong *cPlayManager::Current(bool &prepared)
{
  cMutexLock lock(&listMutex);
  prepared=false;
  if(!play) {
    playEntry=curr;
#ifdef HAVE_MUSIC_LIBRARY
    if(curr && curr->IsCatalogTrack()) {
      auto ready=prefetch->Take(queueRevision,currIndex);
      if(ready) {
        play=ready.release();
        prepared=true;
        d(printf("mp3: using prefetched catalog decoder\n"))
      }
    }
#endif
    if(!play) play=curr ? new cSong(curr) : 0;
    playNew=false;
#ifdef HAVE_MUSIC_LIBRARY
    PrefetchNext();
#endif
    RequestScan();
    if(play) d(printf("mgr: playing %s\n",play->Name()))
    else d(printf("mgr: nothing to play\n"))
    }
  return play;
}

bool cPlayManager::NextCurrent(void)
{
  cMutexLock lock(&listMutex);
  return (!eol && (playNew || Next()));
}

bool cPlayManager::NewCurrent(void)
{
  cMutexLock guard(&listMutex);
  return playNew;
}

void cPlayManager::Release(void)
{
  cSong *old;
  {
    cMutexLock guard(&listMutex);
    old=play;
    play=playEntry=0;
    RequestScan();
  }
  delete old;
}

// --- cOutput -----------------------------------------------------------------

struct FrameHeader {
  unsigned int samplerate;
  };
#define FHS sizeof(struct FrameHeader)

class cOutput {
protected:
  cMP3Player *player;
  cScale scale;
public:
  cOutput(cMP3Player *Player);
  virtual ~cOutput() {}
  virtual void Init(void);
  virtual unsigned int SampleRate(unsigned int PcmSampleRate)=0;
  virtual cFrame *MakeFrame(unsigned int & Samples, const mad_fixed_t **Data, int index, int sr)=0;
  virtual int Output(const unsigned char *Data, int Len, bool SOF)=0;
  virtual bool Poll(void)=0;
  virtual void Play(void)=0;
  virtual void Pause(void)=0;
#ifdef DEBUG
  virtual void Stats(void);
#endif
  };

cOutput::cOutput(cMP3Player *Player)
{
  player=Player;
}

void cOutput::Init(void)
{
  scale.Init();
}

#ifdef DEBUG
void cOutput::Stats(void)
{
  scale.Stats();
}
#endif

// --- cOutputDvb --------------------------------------------------------------

/*
struct LPCMHeader { int id:8;              // id
                    int frame_count:8;     // number of frames
                    int access_ptr:16;     // first acces unit pointer, i.e. start of audio frame
                    bool emphasis:1;       // audio emphasis on-off
                    bool mute:1;           // audio mute on-off
                    bool reserved:1;       // reserved
                    int frame_number:5;    // audio frame number
                    int quant_wlen:2;      // quantization word length
                    int sample_freq:2;     // audio sampling frequency (48khz=0, 96khz=1, 44,1khz=2, 32khz=3)
                    bool reserved2:1;      // reserved
                    int chan_count:3;      // number of audio channels - 1 (e.g. stereo = 1)
                    int dyn_range_ctrl:8;  // dynamic range control (0x80 if off)
                    };
*/

#define FRAMESIZE 2048 // max. frame size allowed for DVB driver

class cOutputDvb : public cOutput {
private:
  cPoller poll;
  unsigned int outSr;
  bool only48khz;
  bool lpcm24=false;
  unsigned lastBits=16;
  const cDevice *precisionDevice=nullptr;
public:
  cOutputDvb(cMP3Player *Player);
  virtual unsigned int SampleRate(unsigned int PcmSampleRate);
  virtual cFrame *MakeFrame(unsigned int & Samples, const mad_fixed_t **Data, int index, int sr);
  virtual int Output(const unsigned char *Data, int Len, bool SOF);
  virtual bool Poll(void);
  virtual void Play(void);
  virtual void Pause(void);
  };

cOutputDvb::cOutputDvb(cMP3Player *Player)
:cOutput(Player)
{
  only48khz=MP3Setup.Only48kHz;
  outSr=0;
  precisionDevice=cDevice::PrimaryDevice();
#ifndef BROKEN_PCM
  // Action() creates the output before taking its playback lock. A
  // device-specific capability, not a plugin name or version guess.
  VdrLpcm24_v1_0 request{sizeof(request),precisionDevice,false};
  lpcm24=precisionDevice && cPluginManager::CallFirstService(VDR_LPCM24_SERVICE,&request) && request.accepted;
#endif
  cDevice::PrimaryDevice()->SetCurrentAudioTrack(ttAudio);
  d(printf("mp3-dvb: using DVB output\n"))
}

unsigned int cOutputDvb::SampleRate(unsigned int PcmSampleRate)
{
  unsigned int samplerate=48000;
  if(!only48khz) {
    switch(PcmSampleRate) { // If one of the supported frequencies, do it without resampling.
      case 96000:           // Select a "even" upsampling frequency if possible, too.
        samplerate=96000;
        break;
      //case 48000: // this is already the default ...
      //  samplerate=48000;
      //  break;
      case 11025:
      case 22050:
      case 44100:
        samplerate=44100;
        break;
      case 8000:
      case 16000:
      case 32000:
        samplerate=32000;
        break;
      }
    }
  return samplerate;
}

cFrame *cOutputDvb::MakeFrame(unsigned int & Samples, const mad_fixed_t **Data, int index, int sr)
{
  static const unsigned char header[] = {
    0x00, // PES header
    0x00,
    0x01,
    0xBD, // private stream
    0x00,
    0x00,
    0x87, // mpeg2, aligned, copyright, original
    0x00, // no pts/dts
    0x00, // PES header data len
    0xA0, // aLPCM header
    0xFF,
    0x00,
    0x04,
    0x00,
    0x01, // 2-channel stereo (n-1)
    0x80  // neutral dynamic range
    };
  cFrame *f=0;
  unsigned char *buff=MALLOC(uchar,FRAMESIZE);
  if(buff) {
    struct FrameHeader *fh=(struct FrameHeader *)buff;
    fh->samplerate=sr;
    memcpy(buff+FHS,header,sizeof(header));
    int srMode;
    switch(sr) {
      default:
      case 48000: srMode=0<<4; break;
      case 96000: srMode=1<<4; break;
      case 44100: srMode=2<<4; break;
      case 32000: srMode=3<<4; break;
      }
    buff[14+FHS]|=srMode;
    const bool wide=lpcm24 && precisionDevice==cDevice::PrimaryDevice() && Samples>=2;
    const unsigned bits=wide?24:16;
    if(bits!=lastBits) { scale.ResetDither(); lastBits=bits; }
    if(wide) buff[14+FHS]|=0x80; // DVD LPCM quantization code 2
    unsigned int outlen=wide?
      scale.ScaleBlock24(buff+sizeof(header)+FHS,FRAMESIZE-sizeof(header)-FHS,Samples,Data[0],Data[1],MP3Setup.AudioMode!=0):
      scale.ScaleBlock(buff+sizeof(header)+FHS,FRAMESIZE-sizeof(header)-FHS,Samples,Data[0],Data[1],MP3Setup.AudioMode?amDitherBE:amRoundBE);
    if(outlen) { 
      // lPCM has 600 fps which is 80 samples at 48kHz per channel
      // Frame size = (sample_rate * quantization * channels)/4800
      buff[10+FHS]=static_cast<unsigned char>((outlen/(bits/8*2))*600/sr);
      outlen+=(sizeof(header)-6);
      buff[4+FHS]=outlen>>8;
      buff[5+FHS]=outlen;
      f=new cFrame(buff,-(outlen+6+FHS),ftUnknown,index);
      }
    if(!f) free(buff);
    }
  return f;
}

#ifdef BROKEN_PCM
#include "player-mp3-sample.c"
#endif

int cOutputDvb::Output(const unsigned char *Data, int Len, bool SOF)
{
  int n=0;
  if(SOF) {
#ifdef BROKEN_PCM
    struct FrameHeader *fh=(struct FrameHeader *)Data;
    if(fh->samplerate!=outSr) {
      if(outSr) {
        // at this point we would need access to AUDIO_STOP/AUDIO_PLAY
        // ioctl, but unfortunaly VDR's API doesn't provides this.
        // So we have to do magic to make the driver switch samplerate.
        const unsigned char *p=testAudio;
        int pc=sizeof(testAudio);
        int r;
        do {
          r=player->PlayPes(p,pc);
          if(r>0) { p+=r; pc-=r; }
          if(r==0) Poll();
          } while(r>=0 && pc>0);
        }
      outSr=fh->samplerate;
      d(printf("mp3-dvb: output samplerate now %d\n",outSr))
      }
#endif
    n=FHS;
    Data+=n; Len-=n;
    }
  int r=player->PlayPes(Data,Len);
  return (r>=0 ? r+n : -1);
}

bool cOutputDvb::Poll(void)
{
  return player->DevicePoll(poll,500);
}

void cOutputDvb::Play(void)
{
#ifndef BROKEN_PCM
  player->DevicePlay();
#endif
}

void cOutputDvb::Pause(void)
{
#ifndef BROKEN_PCM
  player->DeviceFreeze();
#endif
}

// --- cOutputOss --------------------------------------------------------------

#ifdef WITH_OSS

const char *dspdevice="/dev/dsp";

class cOutputOss : public cOutput {
private:
  int fd;
  cPoller poll;
  unsigned int outSr;
  unsigned char buff[8192];
  //
  bool Reset(unsigned int sr);
public:
  cOutputOss(cMP3Player *Player);
  virtual ~cOutputOss();
  virtual void Init(void);
  virtual unsigned int SampleRate(unsigned int PcmSampleRate);
  virtual cFrame *MakeFrame(unsigned int & Samples, const mad_fixed_t **Data, int index, int sr);
  virtual int Output(const unsigned char *Data, int Len, bool SOF);
  virtual bool Poll(void);
  virtual void Play(void);
  virtual void Pause(void);
  };

cOutputOss::cOutputOss(cMP3Player *Player)
:cOutput(Player)
{
  fd=-1; outSr=0;
  d(printf("mp3-oss: using OSS output\n"))
}

cOutputOss::~cOutputOss()
{
  if(fd>=0) close(fd);
}

void cOutputOss::Init(void)
{
  if(fd<0) {
    fd=open(dspdevice,O_WRONLY|O_NONBLOCK);
    if(fd>=0) {
      if(fcntl(fd,F_SETFL,0)==0)
        poll.Add(fd,true);
      else {
        esyslog("ERROR: Cannot make dsp device '%s' blocking: %s!",dspdevice,strerror(errno));
        close(fd); fd=-1;
        }
      }
    else esyslog("ERROR: Cannot open dsp device '%s': %s!",dspdevice,strerror(errno));
    }
  cOutput::Init();
}

bool cOutputOss::Reset(unsigned int sr)
{
  if(fd>=0) {
    CHECK(ioctl(fd,SNDCTL_DSP_SYNC,0));
    int format=AFMT_S16_LE;
    CHECK(ioctl(fd,SNDCTL_DSP_SETFMT,&format));
    if(format==AFMT_S16_LE) {
      int channels=2;
      CHECK(ioctl(fd,SNDCTL_DSP_CHANNELS,&channels));
      if(channels==2) {
        int real=sr;
        CHECK(ioctl(fd,SNDCTL_DSP_SPEED,&real));
        d(printf("oss: DSP samplerate now %d\n",real))
        if((unsigned int)abs(real-sr)<sr/50) {
          outSr=sr;
          d(printf("mp3-oss: DSP reset done\n"))
          return true;
          }
        else {
          d(printf("mp3-oss: driver can't handle samplerate %d, got %d\n",sr,real))
          esyslog("ERROR: OSS driver can't handle samplerate %d, got %d\n",sr,real);
          }
        }
      else {
        d(printf("mp3-oss: 2-channel stereo not supported\n"))
        esyslog("ERROR: OSS driver doesn't support 2-channel stereo.");
        }
      }
    else {
      d(printf("mp3-oss: little-endian samples not supported\n"))
      esyslog("ERROR: OSS driver doesn't support 16-bit little-endian samples.");
      }
    close(fd); fd=-1;
    }
  return false;
}

unsigned int cOutputOss::SampleRate(unsigned int PcmSampleRate)
{
  return PcmSampleRate;
}

cFrame *cOutputOss::MakeFrame(unsigned int & Samples, const mad_fixed_t **Data, int index, int sr)
{
  struct FrameHeader *fh=(struct FrameHeader *)buff;
  fh->samplerate=sr;
  cFrame *f=0;
  unsigned int outlen=scale.ScaleBlock(buff+FHS,sizeof(buff)-FHS,Samples,Data[0],Data[1],MP3Setup.AudioMode?amDitherLE:amRoundLE);
  if(outlen) 
    f=new cFrame(buff,outlen+FHS,ftUnknown,index);
  return f;
}

int cOutputOss::Output(const unsigned char *Data, int Len, bool SOF)
{
  if(fd>=0) {
    int n=0;
    if(SOF) {
      struct FrameHeader *fh=(struct FrameHeader *)Data;
      if(fh->samplerate!=outSr) Reset(fh->samplerate);
      n=FHS;
      Data+=n; Len-=n;
      }
    if(poll.Poll(0)) {
      int r=write(fd,Data,Len);
      if(r<0 && FATALERRNO) return -1;
      if(r>0) n+=r;
      }
    return n;
    }
  return -1;
}

bool cOutputOss::Poll(void)
{
  return fd>=0 ? poll.Poll(500) : false;
}

void cOutputOss::Play(void)
{
}

void cOutputOss::Pause(void)
{
  CHECK(ioctl(fd,SNDCTL_DSP_POST,0));
}

#endif

// --- cMP3Player --------------------------------------------------------------

cMP3Player::cMP3Player()
:cPlayer(MP3Setup.BackgrMode==1 ? pmAudioOnly : pmAudioOnlyBlack)
{
  active=true; runRequested=true; started=false; isStream=false;
  ringBuffer=new cRingBufferFrame(MP3BUFSIZE);
  rframe=0; pframe=0; decoder=0; output=0;
  playMode=pmStartup; state=msStop;
  playindex=total=0; dvbSampleRate=0; resetResample=seekEventPending=false;
#ifdef HAVE_MUSIC_LIBRARY
  replayLyrics.View(false);
  replayLyrics.Track("","");
  replayLyrics.SetCompletionHint([] {mp3audio::playbackEvents.LyricsChanged();});
#ifdef HAVE_MUSIC_ONLINE_METADATA
  replayLyrics.ConfigureOnline(MP3Setup.OnlineLyricsAllowed(),true);
#endif
  artworkWake=std::make_shared<ArtworkWake>(); artworkWake->owner=this;
  modernRequested=MP3Setup.ModernReplay!=0;
  coverOnly=MP3Setup.InitialReplayView()==2;
  replayCoverMode=MP3Setup.CoverMode;
  ambientRequested=MP3Setup.AmbientReplay!=0;
#endif
}

cMP3Player::~cMP3Player()
{
#ifdef HAVE_MUSIC_LIBRARY
  { std::lock_guard<std::mutex> guard(artworkWake->mutex); artworkWake->owner=nullptr; }
#endif
  Detach();
  RequestStop();
  if(playerWorker.joinable()) playerWorker.join();
  delete ringBuffer;
}

void cMP3Player::Activate(bool On)
{
  if(On && !started) {
    started=true;
    try {
      playerWorker=std::thread(&cMP3Player::Action,this);
    } catch(const std::exception &e) {
      esyslog("mp3: cannot start player: %s",e.what());
      active=false; runRequested=false;
      SetPlayMode(pmStopped);
    }
  } else if(!On && started) {
    RequestStop();
    // VDR is about to detach the output device. Never let a decoder thread
    // keep using that device or its player object after destruction.
    if(playerWorker.joinable()) playerWorker.join();
  }
}

void cMP3Player::SetPlayMode(ePlayMode mode)
{
  cMutexLock guard(&playModeMutex);
  if(mode!=playMode) {
    const ePlayMode previous=playMode;
    playMode=mode;
    const unsigned publicMode=mode==pmStopped?MP3_STATE_STOPPED:mode==pmPaused?MP3_STATE_PAUSED:
      previous==pmPaused?MP3_STATE_PLAYING:MP3_STATE_STARTING;
    mp3audio::playbackEvents.Mode(publicMode,playindex.load());
    playModeCond.Broadcast();
  }
}

void cMP3Player::Request(eCommand type,int seconds)
{
  cMutexLock guard(&playModeMutex);
  if(!runRequested) return;
  // Coalesce repeated play and seek keys; bound memory if a decoder is stuck.
  if(!commands.empty() && commands.back().type==type) {
    if(type==cmdPlay || type==cmdRestart) return;
    if(type==cmdSkip) {
      const long long sum=(long long)commands.back().seconds+seconds;
      commands.back().seconds=(int)(sum>3600?3600:sum<-3600?-3600:sum);
      playModeCond.Broadcast();
      return;
    }
  }
  if(commands.size()>=64) commands.pop_front();
  commands.push_back(Command{type,seconds});
  playModeCond.Broadcast();
}

void cMP3Player::RequestStop(void)
{
  cMutexLock guard(&playModeMutex);
  runRequested=false;
  commands.clear();
  playModeCond.Broadcast();
}

void cMP3Player::ApplyCommands(void)
{
  std::deque<Command> pending;
  {
    cMutexLock guard(&playModeMutex);
    pending.swap(commands);
  }
  for(const Command &command : pending) {
    if(!runRequested) break;
    switch(command.type) {
      case cmdPlay: DoPlay(); break;
      case cmdPause: DoPause(); break;
      case cmdPauseOnly: if(playMode==pmPlay) DoPause(); break;
      case cmdRestart:
        if(!isStream && playMode!=pmStartup) {
          state=msRestart; Empty();
        }
        break;
      case cmdSkip: DoSkip(command.seconds); break;
      case cmdArtwork:
#ifdef HAVE_MUSIC_LIBRARY
        artworkChanged=artworkChanged || command.seconds!=0;
#endif
        break;
    }
  }
}

void cMP3Player::Action(void)
{
  cSong *playing=0;
  struct mad_pcm *pcm=0;
  cResample resample[2];
  bool endAfterOutput=false, resampleStereo=false;
  unsigned int nsamples[2];
  const mad_fixed_t *data[2];
  cLevel level;
  cNormalize norm;
  bool haslevel=false;
#ifdef HAVE_MUSIC_LIBRARY
  bool catalogGain=false;
  std::int64_t gainScale=1LL<<24;
#endif
  const unsigned char *p=0;
  int pc=0, readindex=0;
  bool imageValid=true;
  cTimeMs imageCheck;
#ifdef HAVE_MUSIC_LIBRARY
  std::uint64_t artworkRequest=0;
  bool catalogArtwork=false;
  std::string artworkRoot,artworkRelative,artworkSource;
  bool submittedCoverOnly=false;
  auto submitArtwork=[&] {
    submittedCoverOnly=coverOnly.load();
    const auto presentation=modernRequested && !submittedCoverOnly?(ambientRequested?mp3library::CoverPresentation::NowPlaying:
      mp3library::CoverPresentation::NowPlayingPlain):mp3library::CoverPresentation::Centered;
    const std::weak_ptr<ArtworkWake> wake=artworkWake;
    artworkRequest=replayArtwork.Submit(artworkRoot,artworkRelative,def_usr_img?def_usr_img:"",
      static_cast<mp3library::CoverMode>(replayCoverMode),artworkSource,presentation,[wake]{
        if(auto token=wake.lock()) {
          std::lock_guard<std::mutex> guard(token->mutex);
          if(token->owner) token->owner->Request(cmdArtwork);
        }
      });
    imageValid=!artworkRequest;
  };
#endif
#ifdef DEBUG
  int beat=0;
#endif
#ifdef DEBUG_DELAY
  cTimeMs lastwrite(2000000);
#endif

  dsyslog("mp3: player thread started (pid=%d)", getpid());
  state=msStop;

  delete output; output=0;
#ifdef WITH_OSS
  if(MP3Setup.AudioOutMode==AUDIOOUTMODE_OSS) output=new cOutputOss(this);
#endif
  if(MP3Setup.AudioOutMode==AUDIOOUTMODE_DVB) output=new cOutputDvb(this);
  if(!output) {
    d(printf("mp3: audiooutmode mismatch or no output driver\n"))
    esyslog("ERROR: no audio output driver. balling out");
    goto abort;
    }

  if(runRequested) {
    state=msStart;
    output->Play();
    SetPlayMode(pmPlay);
  }
  while(runRequested) {
#ifdef DEBUG
    {
    int now=time(0);
    if(now>=beat) {
      int avail=ringBuffer->Available();
      printf("mp3: heartbeat buffer=%d now=%d\n",avail,now&4095);
      //output->Stats(); if(haslevel) norm.Stats();
      beat=now+(avail>(MP3BUFSIZE*10/100) ? (avail<(MP3BUFSIZE*50/100) ? 2 : 20) : 1);
      }
    }
#endif

    Lock();
    ApplyCommands();
    if(resetResample) {
      resample[0].Reset(); resample[1].Reset();
      endAfterOutput=false; resetResample=false;
    }
    if(!runRequested) { Unlock(); break; }

    // Observe queue and control changes before sending another packet.
    if(mgr->NewCurrent() && playMode==pmPlay && state!=msStart) {
      Empty();
      state=msRestart;
      d(printf("mp3: stale song change, restart.\n"))
    }

#ifdef HAVE_MUSIC_LIBRARY
    if(artworkChanged) {
      artworkChanged=false;
      if(catalogArtwork && modernRequested && submittedCoverOnly!=coverOnly.load() &&
         state!=msRestart && state!=msStart && playMode!=pmStopped) submitArtwork();
    }
    // A completed image is consumed at a safe packet boundary. No file or
    // conversion work on this thread. Ignore a superseded track's result.
    if(!pframe && catalogArtwork && !imageValid &&
       state!=msRestart && state!=msStart && replayArtwork.HasCompletion()) {
      mp3library::ReplayArtworkResult art;
      if(replayArtwork.Take(artworkRequest,art)) {
        artworkRequest=0; imageValid=true;
        // Worker already prepared MPEG-2 video PES for the VDR device.
        if(!art.mpeg.empty()) {
          dsyslog("mp3: catalog cover: delivering %zu bytes video PES",art.mpeg.size());
          DeviceStillPicture(art.mpeg.data(),static_cast<int>(art.mpeg.size()));
        } else dsyslog("mp3: catalog cover: no rendered image");
      }
    }
    if(!catalogArtwork)
#endif
    if(!pframe && playing && !imageValid && imageCheck.Elapsed()) {
      unsigned char *mem;
      int len;
      imageCheck.Set(250);
      imageValid=playing->Image(mem,len);
      if(mem) {
        if(playindex) cCondWait::SleepMs(80); // stillpicture ioctl freezes without this
        DeviceStillPicture(mem,len);
        free(mem);
        }
      }

    bool SOF=false;
    if(!pframe && playMode==pmPlay) {
      pframe=ringBuffer->Get();
      if(pframe) {
        playindex=pframe->Index();
        if(seekEventPending) {
          mp3audio::playbackEvents.Seek(playindex.load()); seekEventPending=false;
        }
        p=pframe->Data();
        pc=pframe->Count();
        SOF=true;
        }
      }

    if(pframe && playMode==pmPlay) {
#ifdef DEBUG_DELAY
      {
      if(lastwrite.TimedOut())
        printf("mp3: write delayed %llu ms\n",(unsigned long long)lastwrite.Elapsed());
      lastwrite.Set(DEBUG_DELAY+50);
      }
#endif
      int w=output->Output(p,pc,SOF);
      if(w>0) {
        p+=w; pc-=w;
        if(pc<=0) {
          ringBuffer->Drop(pframe);
          pframe=0;
          }
        }
      else if(w<0 && FATALERRNO) {
        LOG_ERROR;
        d(printf("mp3: output failed: %s\n",strerror(errno)))
        Unlock();
        goto abort;
        }
      }

    if(!rframe && playMode==pmPlay) {
      switch(state) {
        case msStart:
#ifdef HAVE_MUSIC_LIBRARY
          replayArtwork.Cancel(artworkRequest); artworkRequest=0; catalogArtwork=false;
          replayLyrics.Track("","");
#endif
          imageValid=true;
          d(printf("mp3: starting play\n"))
          mgr->Throttle(true);
          playindex=readindex=total=0; seekEventPending=false;
          resample[0].Reset(); resample[1].Reset(); endAfterOutput=false;
          {

          bool prepared=false;
          playing=mgr->Current(prepared);
          if(playing) {
            if((decoder=playing->Decoder()) && (prepared || decoder->Start())) {
              isStream=decoder->IsStream(); levelgood=!isStream; haslevel=false;
              cSongInfo *si=playing->Info(true);
              playing->PublishInfo(si);
#ifdef HAVE_MUSIC_LIBRARY
              // A catalog mode is exclusive, including when tags are missing.
              // Classic tracks retain the legacy normalization behavior.
              catalogGain=playing->IsCatalogTrack() && MP3Setup.ReplayGainMode!=0;
              gainScale=1LL<<24;
              if(catalogGain) {
                const double multiplier=mp3library::ReplayMultiplier(playing->ReplayGainTags(),
                    static_cast<mp3library::GainMode>(MP3Setup.ReplayGainMode));
                gainScale=static_cast<std::int64_t>(multiplier*(1LL<<24)+0.5);
                levelgood=false;
              }
#endif
              if(si) {
                if(si->Level>0.0
#ifdef HAVE_MUSIC_LIBRARY
                   && !catalogGain
#endif
                  ) {
                  d(printf("mp3: found song level=%f peak=%f\n",si->Level,si->Peak))
                  haslevel=true;
                  norm.Init(si->Level,si->Peak);
                  }
                if(si->HasInfo())
                  total=SecondsToFrames(si->Total);
                }
              d(printf("mp3: isStream=%d levelgood=%d haslevel=%d\n",(int)isStream.load(),levelgood,haslevel))
#ifdef HAVE_MUSIC_LIBRARY
              // Publish the current catalog identity for lyrics independently
              // of OSD/artwork mode. The worker runs only on explicit demand.
              std::string lyricsRoot,lyricsRelative;
              if(!isStream && playing->CatalogArtwork(lyricsRoot,lyricsRelative)) {
#ifdef HAVE_MUSIC_ONLINE_METADATA
                mp3lyrics::Signature identity;
                if(si && si->Total>0 && si->Total<=3600) {
                  identity.title=playing->CatalogTitle();
                  identity.artist=playing->CatalogArtist();
                  identity.album=playing->CatalogAlbum();
                  identity.durationMs=si->Total*1000;
                }
                replayLyrics.Track(lyricsRoot,lyricsRelative,identity,playing->CatalogTrackId());
#else
                replayLyrics.Track(lyricsRoot,lyricsRelative,playing->CatalogTrackId());
#endif
              }
#endif
              mp3audio::playbackEvents.Track(playing->CatalogTrackId(),si && si->Title?si->Title:playing->Name(),
                si?si->Artist:nullptr,playing->FullPath(),si && si->Total>=0?static_cast<int>(std::min<long long>(2147483647LL,1000LL*si->Total)):-1,isStream);
              output->Init();
              level.Init();
              if(MP3Setup.BackgrMode==2) {
                imageValid=false;
#ifdef HAVE_MUSIC_LIBRARY
                catalogArtwork=playing->CatalogArtwork(artworkRoot,artworkRelative,&artworkSource);
                if(catalogArtwork) {
                  // Never leave a previous track's cover visible while its
                  // successor is being prepared. The worker replaces this
                  // static fallback only after successful conversion.
                  unsigned char *mem=nullptr; int len=0;
                  cSong::DefaultImage(mem,len);
                  if(mem) { DeviceStillPicture(mem,len); free(mem); }
                  submitArtwork();
                }
#endif
              }
#ifdef HAVE_MUSIC_LIBRARY
              modernArtwork=catalogArtwork && modernRequested;
#endif
              state=msDecode;
              break;
              }
            else
              esyslog("ERROR: playlist entry %s is not a valid file",playing->Name());
            }
          else
            d(printf("mp3: no current on start play\n"))
          state=msEof;
          break;
          }
        case msDecode:
          {
#ifdef DEBUG_DELAY
          cTimeMs check(DEBUG_DELAY);
#endif
          struct Decode *ds=decoder->Decode();
#ifdef DEBUG_DELAY
          if(check.TimedOut()) printf("mp3: decode delayed %llu ms\n",(unsigned long long)check.Elapsed());
#endif
          switch(ds->status) {
            case dsPlay:
              if(isStream && playing) playing->PublishInfo(decoder->SongInfo(false));
              pcm=ds->pcm;
              readindex=ds->index;
              state=msNormalize;
              break;
            case dsSkip:
            case dsSoftError:
              // skipping, state unchanged, next decode
              break;
            case dsEof:
              if(!haslevel && levelgood) { // save level & peak to infocache on eof
                double l=level.GetLevel();
                if(l>0.0) {
                  cSongInfo *si=decoder->SongInfo(false);
                  cFileInfo *fi=decoder->FileInfo();
                  if(si && fi) {
                    si->Level=l;
                    si->Peak=level.GetPeak();
                    InfoCache.Cache(si,fi);
                    }
                  }
                }
              // Complete the final fractional input interval before EOF.
              nsamples[0]=resample[0].Finish(); nsamples[1]=resample[1].Finish();
              if(resample[0].Failed() || resample[1].Failed()) {
                esyslog("ERROR: mp3: resampler EOF failed");
                state=msError; break;
              }
              if(nsamples[0]) {
                data[0]=resample[0].Resampled();
                data[1]=resampleStereo && nsamples[1]==nsamples[0]?resample[1].Resampled():nullptr;
                endAfterOutput=true; state=msOutput;
              } else state=msEof;
              break;
            case dsOK:
            case dsError:
              state=msError;
              break;
            }
          break;
          }
        case msNormalize:
#ifdef HAVE_MUSIC_LIBRARY
          if(catalogGain) {
            if(gainScale!=(1LL<<24)) {
              for(unsigned int ch=0;ch<pcm->channels;++ch) {
                for(unsigned int i=0;i<pcm->length;++i) {
                  const std::int64_t sample=static_cast<std::int64_t>(pcm->samples[ch][i])*gainScale/(1LL<<24);
                  pcm->samples[ch][i]=static_cast<mad_fixed_t>(std::max<std::int64_t>(-MAD_F_ONE,
                    std::min<std::int64_t>(MAD_F_ONE-1,sample)));
                }
              }
            }
          } else
#endif
          if(!haslevel) { if(levelgood) level.GetPower(pcm); }
          else norm.AddGain(pcm);
          state=msResample;
          break;
        case msResample:
#ifdef DEBUG
          {
          static unsigned int oldrate=0;
          if(oldrate!=pcm->samplerate) {
            printf("mp3: new input sample rate %d\n",pcm->samplerate);
            oldrate=pcm->samplerate;
            }
          }
#endif
          nsamples[0]=nsamples[1]=pcm->length;
          data[0]=pcm->samples[0];
          data[1]=pcm->channels>1 ? pcm->samples[1]:0;

          dvbSampleRate=output->SampleRate(pcm->samplerate);
          resampleStereo=data[1]!=nullptr;
          {
            const bool left=resample[0].SetInputRate(pcm->samplerate,dvbSampleRate);
            const bool right=data[1] && resample[1].SetInputRate(pcm->samplerate,dvbSampleRate);
            if(left && right && resample[0].Filtered()!=resample[1].Filtered()) {
              if(!resample[0].UseLinear() || !resample[1].UseLinear()) {
                esyslog("ERROR: mp3: incompatible resampler channels");
                state=msError; break;
              }
            }
            if(left) {
              nsamples[0]=resample[0].ResampleBlock(nsamples[0],data[0]);
              data[0]=resample[0].Resampled();
            }
            if(right) {
              nsamples[1]=resample[1].ResampleBlock(nsamples[1],data[1]);
              data[1]=nsamples[1]==nsamples[0]?resample[1].Resampled():nullptr;
            } else if(!data[1]) resample[1].Reset();
            if(resample[0].Failed() || resample[1].Failed()) {
              esyslog("ERROR: mp3: resampler conversion failed");
              state=msError; break;
            }
          }
          state=msOutput;
          break;
        case msOutput:
          if(nsamples[0]>0) rframe=output->MakeFrame(nsamples[0],data,readindex,dvbSampleRate);
          else {
            state=endAfterOutput?msEof:msDecode;
            endAfterOutput=false;
          }
          break;
        case msError:
        case msEof:
          d(printf("mp3: eof or error\n"))
          state=msWait;
          // fall through
        case msRestart:
        case msStop:
          d(printf("mp3: stopping play\n"))
          if(decoder) { decoder->Stop(); decoder=0; }
          mgr->Release(); playing=0;
#ifdef HAVE_MUSIC_LIBRARY
          // EOF may precede output drain by several seconds. Keep its
          // pending cover until playback advances, not just decoder EOF.
          if(state!=msWait || !catalogArtwork) {
            replayArtwork.Cancel(artworkRequest); artworkRequest=0; catalogArtwork=false;
            imageValid=true;
            if(state!=msWait) replayLyrics.Track("","");
            if(state==msStop) modernArtwork=false;
          }
#else
          imageValid=true;
#endif
          levelgood=false;
#ifdef DEBUG
          output->Stats(); if(haslevel) norm.Stats();
#endif
          if(state==msStop) SetPlayMode(pmStopped);
          if(state==msRestart) state=msStart;
          break;
        case msWait:
          if(ringBuffer->Available()==0) {
            if(mgr->NextCurrent()) {
              d(printf("mp3: playing next\n"))
              state=msStart;
              }
            else {
              d(printf("mp3: end of playlist\n"))
              if(MP3Setup.AbortAtEOL) {
                runRequested=false;
                d(printf("mp3: aborting player...\n"))
                }
              else d(printf("mp3: player idle...\n"))
              SetPlayMode(pmStopped);
#ifdef HAVE_MUSIC_LIBRARY
              modernArtwork=false;replayLyrics.Track("","");
#endif
              }
            }
          break;
        }
      }

    if(rframe && ringBuffer->Put(rframe)) rframe=0;

    Unlock();

    if(playMode!=pmPlay) {
      mgr->Throttle(false);
      if(!imageValid
#ifdef HAVE_MUSIC_LIBRARY
         && !catalogArtwork
#endif
         )
        cCondWait::SleepMs(100);
      else {
        playModeMutex.Lock();
        while(runRequested && commands.empty() && playMode!=pmPlay)
          playModeCond.Wait(playModeMutex);
        playModeMutex.Unlock();
        }
#ifdef DEBUG_DELAY
      lastwrite.Set(2000000);
#endif
      }
    else if((rframe || state==msWait) && pframe) {
      mgr->Throttle(false);
      output->Poll();
      }
    else if(state!=msWait && ringBuffer->Available()<(MP3BUFSIZE*50/100)) {
      mgr->Throttle(true);
      }
    }

abort:
#ifdef HAVE_MUSIC_LIBRARY
  replayArtwork.Cancel(artworkRequest);
  replayLyrics.View(false);replayLyrics.Track("","");
#ifdef HAVE_MUSIC_ONLINE_METADATA
  replayLyrics.ConfigureOnline(false,true);
#endif
#endif
  Lock();
  // All decoder and output teardown is owned by this thread.
  delete rframe; rframe=0; pframe=0;
  ringBuffer->Clear();
  delete output; output=0;
  if(decoder) { decoder->Stop(); decoder=0; }
  mgr->Release(); playing=0;
  SetPlayMode(pmStopped);
  Unlock();
  runRequested=false;
  active=false;

  dsyslog("mp3: player thread ended (pid=%d)", getpid());
}

void cMP3Player::Empty(void)
{
  Lock();
  delete rframe; rframe=0; pframe=0;
  ringBuffer->Clear();
  resetResample=true;
  DeviceClear();
  Unlock();
}

void cMP3Player::Pause(void)
{
  Request(cmdPause);
}

void cMP3Player::DoPause(void)
{
  if(playMode==pmPaused) DoPlay();
  else if(playMode==pmPlay && !isStream) {
    if(output) output->Pause();
    SetPlayMode(pmPaused);
  }
}

void cMP3Player::Play(void)
{
  Request(cmdPlay);
}

void cMP3Player::DoPlay(void)
{
  if(playMode!=pmPlay) {
    if(playMode==pmStopped) state=msStart;
    if(output) output->Play();
    SetPlayMode(pmPlay);
  }
}

bool cMP3Player::PrevCheck(void)
{
  if(playindex>=2000 && !isStream) {
    Request(cmdRestart);
    return true;
  }
  return false;
}

void cMP3Player::SkipSeconds(int secs)
{
  Request(cmdSkip,secs);
}

void cMP3Player::DoSkip(int secs)
{
  if(playMode!=pmStopped && !isStream && decoder && dvbSampleRate>0) {
    Lock();
    d(printf("mp3: skip secs %d\n",secs))
    if(playMode==pmPaused) DoPlay();
    float bufsecs=(float)ringBuffer->Available() / (float)(dvbSampleRate*OUT_FACT);
    d(printf("mp3: ringbuffer available %f secs\n",bufsecs))
    if(secs>0 && bufsecs>=(float)secs) {
      // clear intermediate queue
      if(pframe) {
        ringBuffer->Drop(pframe);
        pframe=0;
        }
      DeviceClear();
      // skip inside ringbuffer
      int skipindex=playindex+secs*1000;
      d(printf("mp3: skipping play=%d skip=%d ...",playindex.load(),skipindex))
      cFrame *f;
      do {
        f=ringBuffer->Get();
        if(f) {
          playindex=f->Index();
          ringBuffer->Drop(f);
          d(printf("*"))
          }
        } while(f && playindex<skipindex);
      d(printf("\nmp3: skipped play=%d skip=%d\n",playindex.load(),skipindex))
      seekEventPending=true;
      }
    else {
      if(decoder && decoder->Skip(secs,bufsecs)) {
        levelgood=false;
        // Any pending PCM belongs to the old position after a successful seek.
        state=msDecode;
        seekEventPending=true;
        Empty();
      }
      // An unperformed seek must not discard valid queued PCM.
      }
    Unlock();
    }
}

#ifdef HAVE_MUSIC_LIBRARY
void ReadReplayLyrics(MP3LyricsPageV1 &page)
{
  const auto current=mp3audio::playbackEvents.Snapshot();
  if(current.trackId!=page.trackId || current.mode==MP3_STATE_STOPPED ||
     current.mode==MP3_STATE_STARTING || current.stream) return;
  const auto snapshot=replayLyrics.RequestCurrent(page.trackId,MP3Setup.PreferTimedLyrics!=0);
  if(!snapshot.id) return;
  page.revision=snapshot.id;
  if(snapshot.pending) {page.state=1;return;}
  if(!snapshot.result) {page.status=MP3_CATALOG_FAILED;return;}
  const auto &result=*snapshot.result;
  page.state=2;page.kind=static_cast<uint32_t>(result.lyrics.kind);
  page.origin=static_cast<uint32_t>(result.origin);
  page.total=static_cast<uint32_t>(result.lyrics.lines.size());
  for(uint32_t n=page.offset;n<page.total && page.count<page.limit;++n) {
    const auto &line=result.lyrics.lines[n];
    auto &out=page.lines[page.count++];
    out.timeMs=result.lyrics.kind==mp3lyrics::Kind::Timed?line.ms:-1;
    std::memcpy(out.text,line.text.c_str(),line.text.size()+1);
  }
}
void cMP3Player::LyricsVisible(bool visible,bool preferTimed)
{
  replayLyrics.View(visible,preferTimed);
}
std::shared_ptr<const mp3lyrics::Result> cMP3Player::LyricsSnapshot(std::uint64_t &id,bool &pending) const
{
  const auto snapshot=replayLyrics.Get();
  id=snapshot.id;pending=snapshot.pending;return snapshot.result;
}
#endif

bool cMP3Player::GetIndex(int &Current, int &Total, bool SnapToIFrame)
{
  Current=SecondsToFrames(playindex/1000); Total=total;
  return total>=0;
}

bool cMP3Player::GetReplayMode(bool &Play, bool &Forward, int &Speed)
{
  Play=(playMode==pmPlay);
  Forward=true;
  Speed=-1;
  return true;
}
