// SPDX-License-Identifier: GPL-2.0-or-later
#include "music-identify-catalog.h"
#include <cassert>
#include <cstdio>
#include <fstream>
using namespace mp3library;
int main(){
  char dir[]="/tmp/mp3-saved-art-XXXXXX";
  assert(mkdtemp(dir));
  const std::string root=dir,catalogPath=root+"/catalog.db",assignmentPath=root+"/assignments.db";
  const auto file=root+"/one.flac",other=root+"/two.flac";
  std::ofstream(file).put('x');std::ofstream(other).put('y');
  auto fingerprint=[](const std::string &path){
    struct stat st;assert(lstat(path.c_str(),&st)==0);
    return "fixture|"+std::to_string(st.st_dev)+":"+std::to_string(st.st_ino)+":"+
      std::to_string(st.st_size)+":"+std::to_string(st.st_mtim.tv_sec)+":"+
      std::to_string(st.st_mtim.tv_nsec)+":"+std::to_string(st.st_ctim.tv_sec)+":"+std::to_string(st.st_ctim.tv_nsec);
  };
  const std::string mbid="76df3287-6cda-33eb-8e9a-044b5e15ffdd";
  Track t;t.source=root;t.path="one.flac";t.title="One";t.artist="Artist";t.album="Album";t.disc=1;t.number=1;
  t.fingerprint=fingerprint(file);
  AlbumIdentificationInput input;
  {
    Catalog catalog;assert(catalog.Open(catalogPath));assert(catalog.Upsert(t));
    t.path="two.flac";t.title="Two";t.number=2;t.fingerprint=fingerprint(other);assert(catalog.Upsert(t));
    assert(LoadAlbumIdentification(catalog,1,input)&&ValidateAlbumFiles(root,input));
  }
  assert(SavedAlbumRelease(catalogPath,assignmentPath,root,root,"one.flac").empty());
  assert(access(assignmentPath.c_str(),F_OK)!=0);
  {
    EnrichmentStore store;assert(store.Open(assignmentPath));
    auto release=input.album;release.releaseMbid=mbid;
    auto match=MatchAlbum(input.album,{release},true);
    assert(store.PutAutomatic(input.key,AlbumEvidenceSignature(input.album),match,1));
  }
  assert(SavedAlbumRelease(catalogPath,assignmentPath,root,root,"one.flac")==mbid);
  assert(SavedAlbumRelease(catalogPath,assignmentPath,root,root,"two.flac")==mbid);
  assert(SavedAlbumRelease(catalogPath,assignmentPath,root,root,"unknown.flac").empty());
  assert(SavedAlbumRelease(catalogPath,assignmentPath,root,"/tmp","one.flac").empty());
  assert(SavedAlbumRelease(catalogPath,assignmentPath,root,root,"one.flac",[]{return true;}).empty());
  std::ofstream(other,std::ios::app).put('z');
  assert(SavedAlbumRelease(catalogPath,assignmentPath,root,root,"one.flac").empty());
  {
    Catalog catalog;assert(catalog.Open(catalogPath));t.fingerprint=fingerprint(other);assert(catalog.Upsert(t));
  }
  assert(SavedAlbumRelease(catalogPath,assignmentPath,root,root,"one.flac").empty());
  for(const auto &p:{file,other,catalogPath,assignmentPath})assert(unlink(p.c_str())==0);
  assert(rmdir(root.c_str())==0);
  std::puts("MUSIC_SAVED_ALBUM_ARTWORK=PASS");
}
