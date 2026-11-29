// SPDX-License-Identifier: GPL-2.0-or-later
// Native test only: hold one scanner fstatat call inside a blocking FIFO read.
// No production library, network mount or actual NFS failure is simulated.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <curl/curl.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void hold_once(const char *name, int flags)
{
    const char *arm=getenv("MP3_TEST_IO_ARM");
    const char *fifo=getenv("MP3_TEST_IO_FIFO");
    const char *entered=getenv("MP3_TEST_IO_ENTERED");
    if (!arm || !fifo || !entered || !(flags & AT_SYMLINK_NOFOLLOW) ||
        strcmp(name,"part1.flac") != 0)
        return;
    int saved=errno;
    if (unlink(arm)==0) {
        int fd=open(fifo,O_RDONLY|O_CLOEXEC);
        if (fd<0) _exit(91);
        int marker=open(entered,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
        if (marker<0) _exit(92);
        close(marker);
        char token;
        ssize_t n;
        do { n=read(fd,&token,1); } while (n<0 && errno==EINTR);
        close(fd);
        if (n!=1 || token!='R') _exit(93);
    }
    errno=saved;
}

int fstatat(int fd, const char *name, struct stat *st, int flags)
{
    int (*next)(int,const char*,struct stat*,int)=dlsym(RTLD_NEXT,"fstatat");
    if (!next) _exit(94);
    hold_once(name,flags);
    return next(fd,name,st,flags);
}

int fstatat64(int fd, const char *name, struct stat64 *st, int flags)
{
    int (*next)(int,const char*,struct stat64*,int)=dlsym(RTLD_NEXT,"fstatat64");
    if (!next) _exit(95);
    hold_once(name,flags);
    return next(fd,name,st,flags);
}

// Native cached-cover fixture must never reach the real network. The
// interposed function aborts even before DNS if a cache lookup regresses.
CURLcode curl_easy_perform(CURL *handle)
{
    if (getenv("MP3_TEST_NO_ONLINE_HTTP")) _exit(96);
    CURLcode (*next)(CURL *)=dlsym(RTLD_NEXT,"curl_easy_perform");
    if (!next) _exit(97);
    return next(handle);
}
