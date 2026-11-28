// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_SCANNER_H
#define VDR_MP3_MUSIC_SCANNER_H

#include "music-library.h"
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <functional>
#include <sys/stat.h>
#include <unistd.h>

namespace mp3library {
enum class ProbeResult { Track, Skip, Error };
enum class ScanResult { Complete, Cancelled, Unavailable, Error };
struct ScanStats {
  sqlite3_int64 visited=0, indexed=0, skipped=0, unchanged=0;
};

// Call only from a worker. A probe supplies tags/duration and determines
// whether a regular file is playable. No symlink traversal, no row removal.
class Scanner {
  Catalog &catalog;
  std::string source, root, probeRevision;
  bool force=false;
  std::function<ProbeResult(const std::string&,Track&)> probe;
  std::function<bool()> cancelled;
  std::vector<Track> batch;
  ScanStats stats;
  std::string error;
  bool Cancelled() const { return cancelled && cancelled(); }
  std::string Fingerprint(const struct stat &st) const {
    if(probeRevision.empty()) return "";
    return probeRevision+"|"+std::to_string(st.st_dev)+":"+std::to_string(st.st_ino)+":"
      +std::to_string(st.st_size)+":"+std::to_string(st.st_mtim.tv_sec)+":"
      +std::to_string(st.st_mtim.tv_nsec)+":"+std::to_string(st.st_ctim.tv_sec)+":"
      +std::to_string(st.st_ctim.tv_nsec);
  }
  bool Flush() {
    if(batch.empty()) return true;
    if(!catalog.ApplyBatch(batch)) { error=catalog.Error(); return false; }
    stats.indexed+=batch.size(); batch.clear(); return true;
  }
  ScanResult Walk(int fd,const std::string &relative,unsigned depth) {
    DIR *dir=fdopendir(fd);
    if(!dir) { error=strerror(errno); close(fd); return ScanResult::Error; }
    ScanResult result=ScanResult::Complete;
    while(true) {
      if(Cancelled()) { result=ScanResult::Cancelled; break; }
      errno=0;
      dirent *entry=readdir(dir);
      if(!entry) {
        if(errno) { error=strerror(errno); result=ScanResult::Error; }
        break;
      }
      std::string name=entry->d_name;
      if(name=="." || name=="..") continue;
      std::string path=relative.empty()?name:relative+"/"+name;
      struct stat st;
      if(fstatat(dirfd(dir),name.c_str(),&st,AT_SYMLINK_NOFOLLOW)<0) {
        error=strerror(errno); result=ScanResult::Error; break;
      }
      if(S_ISDIR(st.st_mode)) {
        if(depth>=64) { error="directory depth limit exceeded"; result=ScanResult::Error; break; }
        int child=openat(dirfd(dir),name.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        if(child<0) { error=strerror(errno); result=ScanResult::Error; break; }
        result=Walk(child,path,depth+1);
        if(result!=ScanResult::Complete) break;
      } else if(S_ISREG(st.st_mode)) {
        ++stats.visited;
        const std::string fingerprint=Fingerprint(st);
        bool current=false;
        if(!force && !catalog.IsCurrent(source,path,fingerprint,current)) {
          error=catalog.Error(); result=ScanResult::Error; break;
        }
        if(current) { ++stats.unchanged; continue; }
        Track t;
        ProbeResult p=probe((root=="/" ? root : root+"/")+path,t);
        if(Cancelled()) { result=ScanResult::Cancelled; break; }
        if(p==ProbeResult::Error) { error="metadata probe failed: "+path; result=ScanResult::Error; break; }
        if(p==ProbeResult::Skip) { ++stats.skipped; continue; }
        struct stat after;
        if(fstatat(dirfd(dir),name.c_str(),&after,AT_SYMLINK_NOFOLLOW)<0 ||
           !S_ISREG(after.st_mode) || after.st_dev!=st.st_dev || after.st_ino!=st.st_ino ||
           after.st_size!=st.st_size || after.st_mtim.tv_sec!=st.st_mtim.tv_sec ||
           after.st_mtim.tv_nsec!=st.st_mtim.tv_nsec ||
           after.st_ctim.tv_sec!=st.st_ctim.tv_sec || after.st_ctim.tv_nsec!=st.st_ctim.tv_nsec) {
          error="file changed during scan: "+path; result=ScanResult::Error; break;
        }
        t.source=source; t.path=path; t.size=st.st_size;
        t.mtime=st.st_mtim.tv_sec;
        t.fingerprint=fingerprint;
        batch.push_back(t);
        if(batch.size()>=128 && !Flush()) { result=ScanResult::Error; break; }
      } else ++stats.skipped;
    }
    closedir(dir);
    return result;
  }
public:
  explicit Scanner(Catalog &c):catalog(c) {}
  const ScanStats &Stats() const { return stats; }
  const std::string &Error() const { return error; }
  ScanResult Scan(const std::string &sourceId,const std::string &rootPath,
                  std::function<ProbeResult(const std::string&,Track&)> metadataProbe,
                  std::function<bool()> cancel={}, const std::string &revision="", bool forceScan=false) {
    error.clear(); stats=ScanStats(); batch.clear();
    source=sourceId; root=rootPath; probe=metadataProbe; cancelled=cancel; probeRevision=revision; force=forceScan;
    if(source.empty() || root.empty() || root[0]!='/' || !probe) {
      error="invalid scan arguments"; return ScanResult::Error;
    }
    while(root.size()>1 && root.back()=='/') root.pop_back();
    if(Cancelled()) return ScanResult::Cancelled;
    int fd=open(root.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0) { error=strerror(errno); return ScanResult::Unavailable; }
    ScanResult result=Walk(fd,"",0);
    if(result==ScanResult::Complete && Cancelled()) result=ScanResult::Cancelled;
    if(result==ScanResult::Complete && !Flush()) result=ScanResult::Error;
    batch.clear();
    return result;
  }
};
}
#endif
