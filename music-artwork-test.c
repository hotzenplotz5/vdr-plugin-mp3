// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sys/stat.h>
#include <unistd.h>
#include "music-artwork.h"
#ifdef HAVE_MUSIC_TAGLIB
#include "music-replay-artwork.h"
#endif

int main(int argc,char **argv) {
  using namespace mp3library;
  const unsigned char png[]={137,80,78,71,13,10,26,10,0,0,0,0};
  const unsigned char jpg[]={0xff,0xd8,0xff,0xe0,0,0};
  auto write=[](const std::string &path,const unsigned char *bytes,std::size_t size) {
    std::ofstream f(path,std::ios::binary);
    f.write(reinterpret_cast<const char *>(bytes),size); assert(f.good());
  };
  if(argc==1) {
    char path[]="/tmp/vdr-mp3-artwork-test-XXXXXX"; assert(mkdtemp(path));
    const std::string root=path,dir=root+"/album";
    assert(mkdir(dir.c_str(),0700)==0);
    const std::string track=dir+"/song.mp3";
    write(track,jpg,sizeof(jpg));
    Artwork out;
    assert(!ReadArtwork(root,"album/song.mp3",out));
    write(root+"/background.jpg",jpg,sizeof(jpg));
    assert(ReadArtwork(root,"album/song.mp3",out) && out.origin==ArtworkOrigin::BackgroundFile);
    write(dir+"/folder.png",png,sizeof(png));
    assert(ReadArtwork(root,"album/song.mp3",out) && out.origin==ArtworkOrigin::AlbumFile && out.mime=="image/png");
    write(dir+"/song.jpg",jpg,sizeof(jpg));
    assert(ReadArtwork(root,"album/song.mp3",out) && out.origin==ArtworkOrigin::TrackFile && out.mime=="image/jpeg");
    assert(unlink((dir+"/song.jpg").c_str())==0);
    assert(symlink((root+"/background.jpg").c_str(),(dir+"/song.jpg").c_str())==0);
    assert(ReadArtwork(root,"album/song.mp3",out) && out.origin==ArtworkOrigin::AlbumFile);
    assert(!ReadArtwork(root,"../song.mp3",out));
    assert(!ReadArtwork(root,"album/missing.mp3",out));
    assert(unlink((dir+"/song.jpg").c_str())==0);
    assert(unlink((dir+"/folder.png").c_str())==0);
    assert(unlink((root+"/background.jpg").c_str())==0);
    assert(mkfifo((dir+"/cover.jpg").c_str(),0600)==0);
    assert(!ReadArtwork(root,"album/song.mp3",out));
    assert(unlink((dir+"/cover.jpg").c_str())==0);
    {
      std::ofstream f(dir+"/cover.jpg",std::ios::binary);
      f.seekp(MaxArtworkBytes); f.put(0); assert(f.good());
    }
    assert(!ReadArtwork(root,"album/song.mp3",out));
    assert(unlink((dir+"/cover.jpg").c_str())==0);
    assert(unlink(track.c_str())==0);
    assert(rmdir(dir.c_str())==0 && rmdir(root.c_str())==0);
    std::puts("music local artwork test passed");
    return 0;
  }
#ifdef HAVE_MUSIC_TAGLIB
  assert(argc==4);
  const std::string root=argv[1],relative=argv[2],track=root+"/"+relative;
  std::ifstream image(argv[3],std::ios::binary);
  const std::vector<unsigned char> imageBytes((std::istreambuf_iterator<char>(image)),std::istreambuf_iterator<char>());
  assert(imageBytes.size()>8 && imageBytes.size()<MaxArtworkBytes);
  // TagLib writes a real generated PNG into a real audio file.
  const TagLib::ByteVector picture(reinterpret_cast<const char *>(imageBytes.data()),imageBytes.size());
  {
    TagLib::FileRef ref(track.c_str(),false);
    assert(!ref.isNull() && ref.file() && ref.file()->isValid());
    auto flacPicture=[&] {
      auto *p=new TagLib::FLAC::Picture;
      p->setType(TagLib::FLAC::Picture::FrontCover); p->setMimeType("image/png");
      p->setWidth(32); p->setHeight(32); p->setColorDepth(24); p->setData(picture);
      return p;
    };
    if(auto *file=dynamic_cast<TagLib::MPEG::File *>(ref.file())) {
      auto *p=new TagLib::ID3v2::AttachedPictureFrame;
      p->setType(TagLib::ID3v2::AttachedPictureFrame::FrontCover); p->setMimeType("image/png");
      p->setPicture(picture); file->ID3v2Tag(true)->addFrame(p);
    } else if(auto *file=dynamic_cast<TagLib::FLAC::File *>(ref.file())) file->addPicture(flacPicture());
    else if(auto *file=dynamic_cast<TagLib::Ogg::Vorbis::File *>(ref.file())) file->tag()->addPicture(flacPicture());
    else if(auto *file=dynamic_cast<TagLib::Ogg::Opus::File *>(ref.file())) file->tag()->addPicture(flacPicture());
    else assert(false);
    assert(ref.file()->save());
  }
  Artwork out;
  assert(ReadArtwork(root,relative,out) && out.origin==ArtworkOrigin::Embedded && out.mime=="image/png");
  assert(out.bytes==imageBytes);
  // Real embedded pictures from every existing codec fixture must survive
  // a new worker without another tag parse or conversion. A changed tag
  // generation cannot use the old prepared bytes.
  char cacheRoot[]="/tmp/vdr-mp3-embedded-cache-XXXXXX";assert(mkdtemp(cacheRoot));
  std::vector<unsigned char> preparedPng;
  for(int pass=0;pass<2;++pass) {
    ReplayArtworkWorker worker;
    worker.ConfigurePreparedCache(cacheRoot);
    const auto id=worker.SubmitCatalogPreview(root,relative);
    ReplayArtworkResult result;
    assert(worker.Wait(id,std::chrono::seconds(12))&&worker.Take(id,result)&&!result.png.empty());
    if(!pass){assert(!result.cacheHit);preparedPng=result.png;}
    else assert(result.persistentCacheHit&&result.sourceCacheHit&&result.png==preparedPng);
  }
  {
    TagLib::FileRef ref(track.c_str(),false);
    assert(!ref.isNull()&&ref.tag());
    ref.tag()->setTitle("prepared-cache-tag-generation");
    assert(ref.file()->save());
  }
  {
    ReplayArtworkWorker worker;
    worker.ConfigurePreparedCache(cacheRoot);
    const auto id=worker.SubmitCatalogPreview(root,relative);
    ReplayArtworkResult result;
    assert(worker.Wait(id,std::chrono::seconds(12))&&worker.Take(id,result));
    assert(!result.persistentCacheHit&&!result.sourceCacheHit&&!result.png.empty());
  }
  const std::string dir=std::string(cacheRoot)+"/catalog-png-v1";
  DIR *listing=opendir(dir.c_str());assert(listing);
  while(auto *entry=readdir(listing)) {
    const std::string name=entry->d_name;
    if(name!="."&&name!="..")assert(unlink((dir+"/"+name).c_str())==0);
  }
  closedir(listing);assert(rmdir(dir.c_str())==0&&rmdir(cacheRoot)==0);
  std::printf("music embedded artwork fixture and persistent generation passed: %s\n",relative.c_str());
#else
  (void)argv;
  assert(false);
#endif
}
