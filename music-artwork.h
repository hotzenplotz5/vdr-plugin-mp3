// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_ARTWORK_H
#define VDR_MP3_MUSIC_ARTWORK_H

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <limits.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>
#include "music-path.h"

#ifdef HAVE_MUSIC_TAGLIB
#include <fileref.h>
#include <mpegfile.h>
#include <id3v2tag.h>
#include <attachedpictureframe.h>
#include <flacfile.h>
#include <flacpicture.h>
#include <vorbisfile.h>
#include <opusfile.h>
#include <xiphcomment.h>
#endif

namespace mp3library {
enum class ArtworkOrigin { None, TrackFile, AlbumFile, Embedded, ArtistFile, BackgroundFile, OnlineCover };
struct Artwork {
  ArtworkOrigin origin=ArtworkOrigin::None;
  std::string mime;
  std::vector<unsigned char> bytes;
};
constexpr std::size_t MaxArtworkBytes=8*1024*1024;

inline const char *ArtworkMime(const unsigned char *data,std::size_t size) {
  static const unsigned char png[]={137,80,78,71,13,10,26,10};
  if(size>=8 && !std::memcmp(data,png,sizeof(png))) return "image/png";
  if(size>=3 && data[0]==0xff && data[1]==0xd8 && data[2]==0xff) return "image/jpeg";
  if(size>=6 && (!std::memcmp(data,"GIF87a",6) || !std::memcmp(data,"GIF89a",6))) return "image/gif";
  return nullptr;
}
inline bool StoreArtwork(Artwork &out,ArtworkOrigin origin,const unsigned char *data,std::size_t size) {
  if(!data || size>MaxArtworkBytes) return false;
  const char *mime=ArtworkMime(data,size);
  if(!mime) return false;
  Artwork result;
  result.origin=origin; result.mime=mime;
  result.bytes.assign(data,data+size);
  out=std::move(result);
  return true;
}
inline std::string ArtworkJoin(const std::string &root,const std::string &relative) {
  return root+(root=="/"?"":"/")+relative;
}
// Worker-only path check: no symbolic link traversal within the source, no
// nonregular files. This is a consistency check, not an adversarial sandbox.
inline bool ArtworkRegular(const std::string &path) {
  char actual[PATH_MAX+1];
  struct stat st;
  return realpath(path.c_str(),actual) && path==actual &&
         lstat(path.c_str(),&st)==0 && S_ISREG(st.st_mode);
}
inline bool ReadArtworkFile(const std::string &path,ArtworkOrigin origin,Artwork &out) {
  if(!ArtworkRegular(path)) return false;
  const int fd=open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
  if(fd<0) return false;
  struct stat st;
  bool ok=fstat(fd,&st)==0 && S_ISREG(st.st_mode) && st.st_size>0 &&
          static_cast<unsigned long long>(st.st_size)<=MaxArtworkBytes;
  std::vector<unsigned char> bytes;
  try {
    if(ok) bytes.resize(static_cast<std::size_t>(st.st_size));
  } catch(...) { close(fd); throw; }
  std::size_t offset=0;
  while(ok && offset<bytes.size()) {
    const ssize_t n=read(fd,bytes.data()+offset,bytes.size()-offset);
    if(n>0) offset+=static_cast<std::size_t>(n);
    else if(n<0 && errno==EINTR) continue;
    else ok=false;
  }
  close(fd);
  if(!ok) return false;
  const char *mime=ArtworkMime(bytes.data(),bytes.size());
  if(!mime) return false;
  out.origin=origin; out.mime=mime; out.bytes.swap(bytes);
  return true;
}

#ifdef HAVE_MUSIC_TAGLIB
inline bool StoreTagPicture(const TagLib::ByteVector &picture,Artwork &out) {
  return StoreArtwork(out,ArtworkOrigin::Embedded,
    reinterpret_cast<const unsigned char *>(picture.data()),picture.size());
}
inline bool EmbeddedFlacPictures(const TagLib::List<TagLib::FLAC::Picture *> &pictures,Artwork &out) {
  // Prefer front cover; never substitute arbitrary icon/back-cover images.
  for(auto *picture:pictures)
    if(picture && picture->type()==TagLib::FLAC::Picture::FrontCover &&
       StoreTagPicture(picture->data(),out)) return true;
  for(auto *picture:pictures)
    if(picture && picture->type()==TagLib::FLAC::Picture::Other &&
       StoreTagPicture(picture->data(),out)) return true;
  return false;
}
inline bool EmbeddedArtwork(const std::string &path,Artwork &out) {
  TagLib::FileRef ref(path.c_str(),false);
  if(ref.isNull() || !ref.file() || !ref.file()->isValid()) return false;
  if(auto *file=dynamic_cast<TagLib::MPEG::File *>(ref.file())) {
    auto *tag=file->ID3v2Tag(false);
    if(!tag) return false;
    auto frames=tag->frameList("APIC");
    for(int pass=0;pass<2;++pass)
      for(auto *frame:frames) {
        auto *picture=dynamic_cast<TagLib::ID3v2::AttachedPictureFrame *>(frame);
        if(picture && picture->type()==(pass?TagLib::ID3v2::AttachedPictureFrame::Other:
                                            TagLib::ID3v2::AttachedPictureFrame::FrontCover) &&
           StoreTagPicture(picture->picture(),out)) return true;
      }
  } else if(auto *file=dynamic_cast<TagLib::FLAC::File *>(ref.file())) {
    return EmbeddedFlacPictures(file->pictureList(),out);
  } else if(auto *file=dynamic_cast<TagLib::Ogg::Vorbis::File *>(ref.file())) {
    return file->tag() && EmbeddedFlacPictures(file->tag()->pictureList(),out);
  } else if(auto *file=dynamic_cast<TagLib::Ogg::Opus::File *>(ref.file())) {
    return file->tag() && EmbeddedFlacPictures(file->tag()->pictureList(),out);
  }
  return false;
}
#endif

// Local and embedded artwork only; no remote lookup, write or conversion.
// Call from a dedicated worker, never from the OSD or audio decoder thread.
template<class FileReader,class EmbeddedReader>
inline bool ReadArtworkWithReaders(const std::string &source,const std::string &relative,Artwork &out,const FileReader &readFile,const EmbeddedReader &readEmbedded) {
  out=Artwork();
  std::string dir,name;
  char canonical[PATH_MAX+1];
  if(source.empty() || source.front()!='/' || !SplitTrackPath(relative,dir,name) ||
     !realpath(source.c_str(),canonical)) return false;
  const std::string root=canonical;
  const std::string track=ArtworkJoin(root,relative);
  if(!ArtworkRegular(track)) return false;
  const std::string albumDir=dir.empty()?root:ArtworkJoin(root,dir);
  const auto dot=name.find_last_of('.');
  const std::string stem=dot==std::string::npos?name:name.substr(0,dot);
  auto sidecar=[&](const std::string &base,ArtworkOrigin origin) {
    for(const char *ext:{"jpg","jpeg","png","gif"})
      if(readFile(base+"."+ext,origin,out)) return true;
    return false;
  };
  if(!stem.empty() && sidecar(ArtworkJoin(albumDir,stem),ArtworkOrigin::TrackFile)) return true;
  for(const char *base:{"cover","folder","front"})
    if(sidecar(ArtworkJoin(albumDir,base),ArtworkOrigin::AlbumFile)) return true;
  if(readEmbedded(track,out)) return true;
  if(!dir.empty()) {
    const auto slash=dir.find_last_of('/');
    const std::string parent=slash==std::string::npos?root:ArtworkJoin(root,dir.substr(0,slash));
    if(sidecar(ArtworkJoin(parent,"artist"),ArtworkOrigin::ArtistFile)) return true;
  }
  return sidecar(ArtworkJoin(root,"background"),ArtworkOrigin::BackgroundFile);
}
inline bool ReadEmbeddedArtwork(const std::string &path,Artwork &out) {
#ifdef HAVE_MUSIC_TAGLIB
  return EmbeddedArtwork(path,out);
#else
  (void)path;(void)out;return false;
#endif
}
template<class FileReader>
inline bool ReadArtworkWithReader(const std::string &source,const std::string &relative,Artwork &out,const FileReader &readFile) {
  return ReadArtworkWithReaders(source,relative,out,readFile,ReadEmbeddedArtwork);
}
inline bool ReadArtwork(const std::string &source,const std::string &relative,Artwork &out) {
  return ReadArtworkWithReader(source,relative,out,ReadArtworkFile);
}
}
#endif
