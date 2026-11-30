// SPDX-License-Identifier: GPL-2.0-or-later
// Native-only controlled stalls at the real libsndfile read/open boundary.
// A FIFO deliberately suspends the calling thread, not a remote filesystem.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <sndfile.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int hold(const char *arm_name)
{
    const char *arm=getenv(arm_name), *fifo=getenv("MP3_TEST_DECODER_FIFO");
    const char *entered=getenv("MP3_TEST_DECODER_ENTERED");
    if (!arm || !fifo || !entered) return 0;
    int saved=errno, held=0;
    if (unlink(arm)==0) {
        int fd=open(fifo,O_RDONLY|O_CLOEXEC);
        if(fd<0) _exit(81);
        int marker=open(entered,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
        if(marker<0) _exit(82);
        close(marker);
        char token;
        ssize_t n;
        do { n=read(fd,&token,1); } while(n<0 && errno==EINTR);
        close(fd);
        if(n!=1 || token!='R') _exit(83);
        held=1;
    }
    errno=saved;
    return held;
}

// VDR loads plugins RTLD_LOCAL; their dependencies are not necessarily
// visible from RTLD_NEXT in an LD_PRELOAD object. Acquire the already
// loaded library explicitly, once, without changing production loading.
static pthread_once_t resolve_once=PTHREAD_ONCE_INIT;
static sf_count_t (*real_read)(SNDFILE*,int*,sf_count_t);
static SNDFILE *(*real_open)(const char*,int,SF_INFO*);
static void resolve(void)
{
    void *lib=dlopen("libsndfile.so.1",RTLD_NOW|RTLD_NOLOAD);
    if (!lib) { fprintf(stderr,"decoder fixture: %s\n",dlerror()); _exit(84); }
    real_read=dlsym(lib,"sf_readf_int");
    real_open=dlsym(lib,"sf_open");
    if (!real_read || !real_open) _exit(85);
    // Retain the library reference for the test process lifetime.
}

sf_count_t sf_readf_int(SNDFILE *file,int *ptr,sf_count_t frames)
{
    pthread_once(&resolve_once,resolve);
    int held=hold("MP3_TEST_DECODER_READ_ARM");
    // Hold a later read so the player has already initialized its output
    // rate and has valid queued audio. Only the test fixture uses this.
    static atomic_uint seek_reads;
    const char *seek_arm=getenv("MP3_TEST_DECODER_SEEK_ARM");
    if(!held && seek_arm && access(seek_arm,F_OK)==0 &&
       atomic_fetch_add(&seek_reads,1)==15)
        held=hold("MP3_TEST_DECODER_SEEK_ARM");
    sf_count_t result=real_read(file,ptr,frames);
    if(held) {
        const char *returned=getenv("MP3_TEST_DECODER_RETURNED");
        if(!returned) _exit(86);
        int fd=open(returned,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
        if(fd<0) _exit(87);
        close(fd);
    }
    return result;
}

SNDFILE *sf_open(const char *path,int mode,SF_INFO *info)
{
    pthread_once(&resolve_once,resolve);
    const char *name=strrchr(path,'/');
    if(mode==SFM_READ && strcmp(name?name+1:path,"part2.flac")==0)
        hold("MP3_TEST_DECODER_OPEN_ARM");
    return real_open(path,mode,info);
}
