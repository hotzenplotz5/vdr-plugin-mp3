// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_PREPARED_ARTWORK_H
#define VDR_MP3_MUSIC_PREPARED_ARTWORK_H
#include "music-artwork.h"
#include <cstdint>
#include <dirent.h>
#include <map>
#include <ctime>
#include <cstdio>

namespace mp3library {
// Disk tier of the existing catalog render owner. Only this worker accesses
// it. Cache failure is a miss, never an artwork or playback failure. Keep the
// legacy MPEG image cache namespace intact.
class PreparedArtworkCache {
  struct Fd {
    int fd=-1;
    explicit Fd(int value):fd(value){}
    ~Fd(){if(fd>=0)close(fd);}
    Fd(const Fd&)=delete;
  };
  struct Entry { std::size_t bytes; std::uint64_t used; };
  int dir=-1;
  std::string configured;
  std::map<std::string,Entry> entries;
  std::size_t bytes=0;
  std::uint64_t clock=0;
  static constexpr std::size_t Budget=256u*1024u*1024u;
  static constexpr std::size_t MaxEntries=2048;
  static constexpr std::size_t MaxKey=PATH_MAX+512;
  static std::uint64_t Hash(const unsigned char *p,std::size_t n) {
    std::uint64_t h=14695981039346656037ULL;
    for(std::size_t i=0;i<n;++i)h=(h^p[i])*1099511628211ULL;
    return h;
  }
  static std::string Name(const std::string &key) {
    const auto value=Hash(reinterpret_cast<const unsigned char*>(key.data()),key.size());
    const char hex[]="0123456789abcdef";
    std::string name="p-";
    for(int shift=60;shift>=0;shift-=4)name+=hex[(value>>shift)&15u];
    return name;
  }
  static bool CacheName(const std::string &name) {
    if(name.size()!=18 || name.compare(0,2,"p-")!=0)return false;
    return std::all_of(name.begin()+2,name.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
  }
  static bool Transfer(int fd,unsigned char *p,std::size_t n,bool writing) {
    while(n) {
      const ssize_t count=writing?write(fd,p,n):read(fd,p,n);
      if(count<0&&errno==EINTR)continue;
      if(count<=0)return false;
      p+=count;n-=static_cast<std::size_t>(count);
    }
    return true;
  }
  void Forget(const std::string &name) {
    auto it=entries.find(name);
    if(it!=entries.end()){bytes-=it->second.bytes;entries.erase(it);}
  }
  bool Trim(std::size_t extra) {
    while(!entries.empty() && (entries.size()>=MaxEntries || bytes>Budget-extra)) {
      auto old=std::min_element(entries.begin(),entries.end(),[](const std::pair<const std::string,Entry> &a,const std::pair<const std::string,Entry> &b){return a.second.used<b.second.used;});
      if(unlinkat(dir,old->first.c_str(),0)!=0 && errno!=ENOENT)return false;
      bytes-=old->second.bytes;entries.erase(old);
    }
    return bytes<=Budget-extra;
  }
  void Close() {
    if(dir>=0)close(dir);
    dir=-1;entries.clear();bytes=0;clock=0;
  }
  bool Open(const std::string &root) {
    if(root==configured)return dir>=0;
    Close();configured=root;
    if(root.empty())return false;
    Fd parent(open(root.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC));
    if(parent.fd<0)return false;
    if(mkdirat(parent.fd,"catalog-png-v1",0700)!=0&&errno!=EEXIST)return false;
    dir=openat(parent.fd,"catalog-png-v1",O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if(dir<0)return false;
    struct stat st{};
    if(fstat(dir,&st)!=0||st.st_uid!=geteuid()||(st.st_mode&0077)!=0){Close();return false;}
    const int copy=dup(dir);
    if(copy<0){Close();return false;}
    DIR *listing=fdopendir(copy);
    if(!listing){close(copy);Close();return false;}
    // Inventory once per worker lifetime/configuration, not on every hit.
    std::vector<std::pair<std::time_t,std::string>> order;
    try {
      while(auto *entry=readdir(listing)) {
        const std::string name=entry->d_name;
        if(!CacheName(name)&&name.compare(0,9,".pending-")!=0)continue;
        if(fstatat(dir,name.c_str(),&st,AT_SYMLINK_NOFOLLOW)!=0||!S_ISREG(st.st_mode)||st.st_uid!=geteuid())continue;
        if(!CacheName(name)) {
          // A crashed writer leaves only its private temporary file.
          if(std::time(nullptr)-st.st_mtime>3600)unlinkat(dir,name.c_str(),0);
          continue;
        }
        if(st.st_size<=0||static_cast<std::uint64_t>(st.st_size)>MaxArtworkBytes+MaxKey+24) {
          unlinkat(dir,name.c_str(),0);continue;
        }
        const auto size=static_cast<std::size_t>(st.st_size);
        entries.emplace(name,Entry{size,0});bytes+=size;
        order.emplace_back(st.st_mtime,name);
      }
    } catch(...) {closedir(listing);Close();return false;}
    closedir(listing);
    std::sort(order.begin(),order.end());
    for(const auto &item:order)entries.at(item.second).used=++clock;
    if(!Trim(0)){Close();return false;}
    return true;
  }
public:
  PreparedArtworkCache()=default;
  ~PreparedArtworkCache(){Close();}
  PreparedArtworkCache(const PreparedArtworkCache&)=delete;
  // Include exact canonical source and complete file generation. Hashes
  // select filenames only: stored identity is checked before accepting bytes.
  static std::string Key(const std::string &path,const struct stat &s) {
    return "png512-lanczos-rgba-v1\n"+path+"\n"+
      std::to_string(s.st_dev)+":"+std::to_string(s.st_ino)+":"+std::to_string(s.st_mode)+":"+
      std::to_string(s.st_uid)+":"+std::to_string(s.st_gid)+":"+std::to_string(s.st_size)+":"+
      std::to_string(s.st_mtim.tv_sec)+":"+std::to_string(s.st_mtim.tv_nsec)+":"+
      std::to_string(s.st_ctim.tv_sec)+":"+std::to_string(s.st_ctim.tv_nsec);
  }
  bool Get(const std::string &root,const std::string &key,std::vector<unsigned char> &out) {
    try {
      if(key.empty()||key.size()>MaxKey||!Open(root))return false;
      const auto name=Name(key);
      Fd file(openat(dir,name.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK));
      struct stat st{};
      if(file.fd<0||fstat(file.fd,&st)!=0||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||
         st.st_size<24||static_cast<std::uint64_t>(st.st_size)>MaxArtworkBytes+MaxKey+24)return false;
      std::uint64_t header[3]={};
      if(!Transfer(file.fd,reinterpret_cast<unsigned char*>(header),sizeof(header),false)||
         header[0]!=key.size()||!header[1]||header[1]>MaxArtworkBytes||
         static_cast<std::uint64_t>(st.st_size)!=sizeof(header)+header[0]+header[1])return false;
      std::string saved(key.size(),'\0');
      if(!Transfer(file.fd,reinterpret_cast<unsigned char*>(&saved[0]),saved.size(),false)||saved!=key)return false;
      std::vector<unsigned char> png(static_cast<std::size_t>(header[1]));
      if(!Transfer(file.fd,png.data(),png.size(),false)||Hash(png.data(),png.size())!=header[2])return false;
      auto it=entries.find(name);
      if(it!=entries.end())it->second.used=++clock;
      out.swap(png);return true;
    } catch(...) {return false;}
  }
  void Put(const std::string &root,const std::string &key,const std::vector<unsigned char> &png) {
    try {
      if(key.empty()||key.size()>MaxKey||png.empty()||png.size()>MaxArtworkBytes||!Open(root))return;
      const auto name=Name(key);
      const std::size_t size=24+key.size()+png.size();
      // Same worker owns admission and cleanup. Atomic rename publishes a
      // complete record, so interrupted writes cannot become cache hits.
      const std::string temporary=".pending-"+std::to_string(getpid());
      unlinkat(dir,temporary.c_str(),0);
      Fd file(openat(dir,temporary.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600));
      if(file.fd<0)return;
      std::uint64_t header[]={key.size(),png.size(),Hash(png.data(),png.size())};
      const bool ok=Transfer(file.fd,reinterpret_cast<unsigned char*>(header),sizeof(header),true)&&
        Transfer(file.fd,reinterpret_cast<unsigned char*>(const_cast<char*>(key.data())),key.size(),true)&&
        Transfer(file.fd,const_cast<unsigned char*>(png.data()),png.size(),true);
      const int closed=close(file.fd);file.fd=-1;
      if(ok&&closed==0) {
        Forget(name);
        if(Trim(size)&&renameat(dir,temporary.c_str(),dir,name.c_str())==0) {
          entries.emplace(name,Entry{size,++clock});bytes+=size;return;
        }
        // Preserve accurate accounting if replacing an existing entry failed.
        struct stat st{};
        if(fstatat(dir,name.c_str(),&st,AT_SYMLINK_NOFOLLOW)==0&&S_ISREG(st.st_mode)&&st.st_size>0) {
          const auto old=static_cast<std::size_t>(st.st_size);
          entries.emplace(name,Entry{old,++clock});bytes+=old;
        }
      }
      unlinkat(dir,temporary.c_str(),0);
    } catch(...) {}
  }
};
}
#endif
