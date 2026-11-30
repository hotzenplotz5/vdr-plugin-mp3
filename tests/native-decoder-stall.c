// SPDX-License-Identifier: GPL-2.0-or-later
// Native-only controlled stalls at the real libsndfile read/open boundary.
// A FIFO deliberately suspends the calling thread, not a remote filesystem.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <sndfile.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void hold(const char *arm_name)
{
    const char *arm=getenv(arm_name), *fifo=getenv("MP3_TEST_DECODER_FIFO");
    const char *entered=getenv("MP3_TEST_DECODER_ENTERED");
    if (!arm || !fifo || !entered) return;
    int saved=errno;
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
    }
    errno=saved;
}

sf_count_t sf_readf_int(SNDFILE *file,int *ptr,sf_count_t frames)
{
    sf_count_t (*next)(SNDFILE*,int*,sf_count_t)=dlsym(RTLD_NEXT,"sf_readf_int");
    if(!next) _exit(84);
    hold("MP3_TEST_DECODER_READ_ARM");
    return next(file,ptr,frames);
}

SNDFILE *sf_open(const char *path,int mode,SF_INFO *info)
{
    SNDFILE *(*next)(const char*,int,SF_INFO*)=dlsym(RTLD_NEXT,"sf_open");
    if(!next) _exit(85);
    const char *name=strrchr(path,'/');
    if(mode==SFM_READ && strcmp(name?name+1:path,"part2.flac")==0)
        hold("MP3_TEST_DECODER_OPEN_ARM");
    return next(path,mode,info);
}
