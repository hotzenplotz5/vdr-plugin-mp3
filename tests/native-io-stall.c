// SPDX-License-Identifier: GPL-2.0-or-later
// Native test only: hold one scanner fstatat call inside a blocking FIFO read.
// No production library, network mount or actual NFS failure is simulated.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <curl/curl.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <stdio.h>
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

// Native fixtures must never reach the real network. The interposed
// function aborts before DNS except for the explicit loopback TLS fixture.
CURLcode curl_easy_perform(CURL *handle)
{
    CURLcode (*next)(CURL *)=dlsym(RTLD_NEXT,"curl_easy_perform");
    if (!next) _exit(97);
    if (!getenv("MP3_TEST_NO_ONLINE_HTTP")) return next(handle);
    // Permit only MusicBrainz fixture traffic to loopback, keeping the
    // original URL, hostname verification and real curl callbacks intact.
    const char *ca=getenv("MP3_TEST_BRAINZ_CA");
    const char *port=getenv("MP3_TEST_BRAINZ_PORT");
    char *url=NULL;
    const char prefix[]="https://musicbrainz.org/ws/2/release/";
    const char coverprefix[]="https://coverartarchive.org/release/";
    const char lyricprefix[]="https://lrclib.net/api/get?";
    if (!ca || !port || !*port || strspn(port,"0123456789")!=strlen(port) ||
        curl_easy_getinfo(handle,CURLINFO_EFFECTIVE_URL,&url)!=CURLE_OK || !url) _exit(96);
    const char *host=NULL;
    if (strncmp(url,prefix,sizeof(prefix)-1)==0) host="musicbrainz.org";
    else if (getenv("MP3_TEST_CAA_HTTP") && strncmp(url,coverprefix,sizeof(coverprefix)-1)==0)
        host="coverartarchive.org";
    else if (getenv("MP3_TEST_LRCLIB_HTTP") && strncmp(url,lyricprefix,sizeof(lyricprefix)-1)==0)
        host="lrclib.net";
    if (!host) _exit(96);
    char target[128];
    if (snprintf(target,sizeof(target),"%s:443:127.0.0.1:%s",host,port)>=(int)sizeof(target)) _exit(96);
    struct curl_slist *routes=curl_slist_append(NULL,target);
    if (!routes || curl_easy_setopt(handle,CURLOPT_CONNECT_TO,routes)!=CURLE_OK ||
        curl_easy_setopt(handle,CURLOPT_CAINFO,ca)!=CURLE_OK ||
        curl_easy_setopt(handle,CURLOPT_PROXY,"")!=CURLE_OK ||
        curl_easy_setopt(handle,CURLOPT_FOLLOWLOCATION,0L)!=CURLE_OK) _exit(96);
    CURLcode result=next(handle);
    if (curl_easy_setopt(handle,CURLOPT_CONNECT_TO,NULL)!=CURLE_OK) _exit(96);
    curl_slist_free_all(routes);
    return result;
}
