// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef VDR_MP3_MUSIC_FOLD_H
#define VDR_MP3_MUSIC_FOLD_H
#include <cstdlib>
#include <string>
#ifdef HAVE_MUSIC_UTF8PROC
#include <utf8proc.h>
#endif
namespace mp3library {
inline std::string FoldAscii(const std::string &text) {
  std::string folded=text;
  for(char &ch:folded) if(ch>='A' && ch<='Z') ch=static_cast<char>(ch-'A'+'a');
  return folded;
}
inline std::string FoldSearch(const std::string &text) {
#ifdef HAVE_MUSIC_UTF8PROC
  // ASCII needs neither Unicode decomposition nor composition. Skip the
  // utf8proc allocation and normalization for this common metadata case.
  bool ascii=true;
  for(unsigned char ch:text) if(ch>=0x80) { ascii=false; break; }
  if(ascii) return FoldAscii(text);
  utf8proc_uint8_t *output=nullptr;
  const auto size=utf8proc_map(reinterpret_cast<const utf8proc_uint8_t *>(text.data()),
    static_cast<utf8proc_ssize_t>(text.size()),&output,
    static_cast<utf8proc_option_t>(UTF8PROC_STABLE|UTF8PROC_COMPOSE|UTF8PROC_CASEFOLD));
  if(size>=0) {
    std::string folded(reinterpret_cast<const char *>(output),static_cast<std::size_t>(size));
    std::free(output);
    return folded;
  }
  std::free(output);
#endif
  // Preserve invalid UTF-8 bytes and the no-dependency ASCII fallback.
  return FoldAscii(text);
}
}
#endif
