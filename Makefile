#
# MP3/MPlayer plugin to VDR
#
# (C) 2001-2009 Stefan Huelswitt <s.huelswitt@gmx.de>
#
# This code is free software; you can redistribute it and/or
# modify it under the terms of the GNU General Public License
# as published by the Free Software Foundation; either version 2
# of the License, or (at your option) any later version.
#
# This code is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, write to the Free Software
# Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
# Or, point your browser to http://www.gnu.org/copyleft/gpl.html

# You can change the compile options here or create a Make.config
# in the VDR directory an set them there.

### uncomment one of these lines, if you don't want one of the plugins
#WITHOUT_MP3=1
#WITHOUT_MPLAYER=1

### uncomment the following line, if you don't have libsndfile installed
#WITHOUT_LIBSNDFILE=1

### uncomment the following line, if you don't have libvorbisfile installed
#WITHOUT_LIBVORBISFILE=1

### optional filtered resampling (auto-detected libswresample >= 4)
#WITHOUT_LIBSWRESAMPLE=1

### optional local AAC/ALAC decoder
#WITHOUT_LIBAVDECODER=1

### opt in to the experimental native SQLite music library (libsqlite3-dev)
#WITH_MUSIC_LIBRARY=1

### uncomment the following line, if you want OSS sound output
#WITH_OSS_OUTPUT=1

### uncomment the following line, if you want to include debug symbols
#DBG=1

### The C++ compiler and options:
CXX      ?= g++
CXXFLAGS ?= -O2 -fPIC -Wall -Woverloaded-virtual

###############################################
###############################################
#
# no user configurable options below this point
#
###############################################
###############################################

### The directory environment:

VDRDIR = ../../..
LIBDIR = ../../lib
TMPDIR = /tmp

# The official name of this plugin.
# This name will be used in the '-P...' option of VDR to load the plugin.
# By default the main source file also carries this name.
#
PLUGIN  = mp3
PLUGIN2 = mplayer

### Allow user defined options to overwrite defaults:

-include $(VDRDIR)/Make.config
-include Make.config

### The version number of this plugin:

HGARCHIVE = .hg_archival.txt
RELEASE := $(shell grep 'define PLUGIN_RELEASE' version.h | awk '{ print $$3 }' | sed -e 's/[";]//g')
RELSTR  := $(shell if test -d .hg; then \
                     echo -n "-"; (hg identify 2>/dev/null || echo -n "Unknown") | sed -e 's/ .*//'; \
                   elif test -r $(HGARCHIVE); then \
                     echo -n "-"; grep "^node" $(HGARCHIVE) | awk '{ printf "%.12s",$$2 }'; \
                   fi)
VERSION := $(RELEASE)$(RELSTR)

### The version number of VDR (taken from VDR's "config.h"):

# Source tree by default; distribution vdr-dev installs headers directly.
VDRINCDIR ?= $(VDRDIR)/include/vdr

VDRVERSION := $(shell sed -ne '/define VDRVERSION/ s/^.*"\(.*\)".*$$/\1/p' $(VDRINCDIR)/config.h)
APIVERSION := $(shell sed -ne '/define APIVERSION/ s/^.*"\(.*\)".*$$/\1/p' $(VDRINCDIR)/config.h)
ifeq ($(strip $(APIVERSION)),)
   APIVERSION = $(VDRVERSION)
endif
VDRVERSNUM := $(shell awk '$$1 == "#define" && $$2 == "VDRVERSNUM" { print $$3; exit }' $(VDRINCDIR)/config.h)
APIVERSNUM := $(shell awk '$$1 == "#define" && $$2 == "APIVERSNUM" { print $$3; exit }' $(VDRINCDIR)/config.h)
ifeq ($(strip $(APIVERSNUM)),)
   APIVERSNUM = $(VDRVERSNUM)
endif

### The name of the distribution archive:

ARCHIVE = $(PLUGIN)-$(RELEASE)
PACKAGE = vdr-$(ARCHIVE)

### Includes and Defines (add further entries here):

INCLUDES += -I$(VDRDIR)/include
DEFINES  += -D_GNU_SOURCE -DAPIVERSNUM=$(APIVERSNUM)

### The object files (add further files here):

COM_OBJS = data.o menu.o version.o

OBJS     = $(PLUGIN).o $(COM_OBJS)\
            data-mp3.o setup-mp3.o player-mp3.o stream.o network.o\
            decoder.o decoder-mp3.o decoder-mp3-stream.o decoder-snd.o \
            decoder-ogg.o decoder-ogg-stream.o compat.o
LIBS     = -lmad -lid3tag -pthread

# MP3 only, optional on all build variants. Keep the existing linear path
# when the development library is unavailable or explicitly disabled.
ifndef WITHOUT_MP3
  ifndef WITHOUT_LIBSWRESAMPLE
    ifeq ($(shell pkg-config --atleast-version=4 libswresample && pkg-config --exists libavutil && echo 1),1)
      DEFINES += -DHAVE_MUSIC_SWRESAMPLE
      INCLUDES += $(shell pkg-config --cflags libswresample libavutil)
      LIBS += $(shell pkg-config --libs libswresample libavutil)
    endif
  endif
endif

ifndef WITHOUT_MP3
  ifndef WITHOUT_LIBAVDECODER
    ifeq ($(shell pkg-config --atleast-version=59 libavcodec && pkg-config --atleast-version=59 libavformat && pkg-config --atleast-version=4 libswresample && pkg-config --exists libavutil && echo 1),1)
      DEFINES += -DHAVE_MUSIC_AVDECODER
      OBJS += decoder-av.o
      INCLUDES += $(shell pkg-config --cflags libavformat libavcodec libswresample libavutil)
      LIBS += $(shell pkg-config --libs libavformat libavcodec libswresample libavutil)
    endif
  endif
endif

ifeq ($(WITH_MUSIC_LIBRARY),1)
  ifndef WITHOUT_MP3
    DEFINES += -DHAVE_MUSIC_LIBRARY
    LIBS    += -lsqlite3 -pthread
    CXXFLAGS += -pthread
    # Optional native skin extension. Explicit opt-in until hardware tested.
    ifeq ($(WITH_MUSIC_SKINDESIGNER),1)
      DEFINES += -DHAVE_MUSIC_SKINDESIGNER -DLIBSKINDESIGNERAPIVERSION='"$(shell pkg-config --modversion libskindesignerapi)"'
      INCLUDES += $(shell pkg-config --cflags libskindesignerapi)
      LIBS += $(shell pkg-config --libs libskindesignerapi)
    endif
    # Preserve SQLite-only builds; enable richer tags when TagLib is available.
    WITH_MUSIC_TAGLIB ?= $(shell pkg-config --exists taglib && echo 1)
    ifeq ($(WITH_MUSIC_TAGLIB),1)
      DEFINES += -DHAVE_MUSIC_TAGLIB
      INCLUDES += $(shell pkg-config --cflags taglib)
      LIBS += $(shell pkg-config --libs taglib)
    endif
    # Experimental online covers: explicitly opt in; no effect on MPlayer.
    ifeq ($(WITH_MUSIC_ONLINE_COVERS),1)
      ifneq ($(WITH_MUSIC_TAGLIB),1)
        $(error WITH_MUSIC_ONLINE_COVERS requires WITH_MUSIC_TAGLIB=1)
      endif
      DEFINES += -DHAVE_MUSIC_ONLINE_COVERS
      INCLUDES += $(shell pkg-config --cflags libcurl)
      LIBS += $(shell pkg-config --libs libcurl)
    endif
    # Explicit online album identification, separate opt-in from covers.
    ifeq ($(WITH_MUSIC_ONLINE_METADATA),1)
      ifneq ($(WITH_MUSIC_ONLINE_COVERS),1)
        $(error WITH_MUSIC_ONLINE_METADATA requires WITH_MUSIC_ONLINE_COVERS=1)
      endif
      DEFINES += -DHAVE_MUSIC_ONLINE_METADATA
      INCLUDES += $(shell pkg-config --cflags json-c)
      LIBS += $(shell pkg-config --libs json-c)
    endif
    # Optional normalized Unicode case folding for music search.
    WITH_MUSIC_UTF8PROC ?= $(shell pkg-config --exists libutf8proc && echo 1)
    ifeq ($(WITH_MUSIC_UTF8PROC),1)
      DEFINES += -DHAVE_MUSIC_UTF8PROC
      INCLUDES += $(shell pkg-config --cflags libutf8proc)
      LIBS += $(shell pkg-config --libs libutf8proc)
    endif
  endif
endif

ifndef WITHOUT_LIBSNDFILE
  LIBS    += -lsndfile
  DEFINES += -DHAVE_SNDFILE
endif
ifndef WITHOUT_LIBVORBISFILE
  LIBS    += -lvorbisfile -lvorbis
  DEFINES += -DHAVE_VORBISFILE
endif
ifdef WITH_OSS_OUTPUT
  DEFINES += -DWITH_OSS
endif
ifdef BROKEN_PCM
  DEFINES += -DBROKEN_PCM
endif

OBJS2    = $(PLUGIN2).o $(COM_OBJS)\
            setup-mplayer.o player-mplayer.o
LIBS2    = 

ifdef DBG
  CXXFLAGS += -g
endif

ifneq ($(shell if test $(APIVERSNUM) -ge 010703; then echo "*"; fi),)
  DEFINES += -D_FILE_OFFSET_BITS=64 -D_LARGEFILE_SOURCE -D_LARGEFILE64_SOURCE
endif

### Internationalization (I18N):

PODIR     = po
I18Npot   = $(PODIR)/mp3-mplayer.pot
I18Npots  := $(notdir $(foreach file, $(wildcard $(PODIR)/*.po), $(basename $(file))))
ifeq ($(strip $(APIVERSION)),1.5.7)
  I18Nmo  = $(PLUGIN).mo
  I18Nmo2 = $(PLUGIN2).mo
else
  I18Nmo  = vdr-$(PLUGIN).mo
  I18Nmo2 = vdr-$(PLUGIN2).mo
endif
LOCALEDIR = $(VDRDIR)/locale
I18Nmsgs  := $(addprefix $(LOCALEDIR)/,$(addsuffix /LC_MESSAGES/$(I18Nmo),$(I18Npots)))
I18Nmsgs2 := $(addprefix $(LOCALEDIR)/,$(addsuffix /LC_MESSAGES/$(I18Nmo2),$(I18Npots)))

HASLOCALE = $(shell grep -l 'I18N_DEFAULT_LOCALE' $(VDRINCDIR)/i18n.h)
ifeq ($(strip $(HASLOCALE)),)
  COM_OBJS += i18n.o
endif

### Targets:

ifndef WITHOUT_MP3
  ALL += libvdr-$(PLUGIN).so
  ifneq ($(strip $(HASLOCALE)),)
    ALL += i18n-$(PLUGIN)
  endif
endif
ifndef WITHOUT_MPLAYER
  ALL += libvdr-$(PLUGIN2).so
  ifneq ($(strip $(HASLOCALE)),)
    ALL += i18n-$(PLUGIN2)
  endif
endif

all: $(ALL)
.PHONY: i18n-$(PLUGIN) i18n-$(PLUGIN2)

# Dependencies:

MAKEDEP = g++ -MM -MG
DEPFILE = .dependencies
DEPFILES = $(subst i18n.c,,$(subst version.c,,$(OBJS:%.o=%.c) $(OBJS2:%.o=%.c)))
$(DEPFILE): Makefile $(DEPFILES) $(wildcard *.h)
	@$(MAKEDEP) $(CPPFLAGS) $(DEFINES) $(INCLUDES) $(DEPFILES) > $@

-include $(DEPFILE)

# Rules

%.o: %.c
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $(DEFINES) $(INCLUDES) $<

libvdr-$(PLUGIN).so: $(OBJS)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -shared $(OBJS) $(LIBS) -o $@
	@cp $@ $(LIBDIR)/$@.$(APIVERSION)

libvdr-$(PLUGIN2).so: $(OBJS2)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -shared $(OBJS2) $(LIBS2) -o $@
	@cp $@ $(LIBDIR)/$@.$(APIVERSION)

$(I18Npot): $(shell grep -rl '\(tr\|trNOOP\)(\".*\")' *.c )
	xgettext -C -cTRANSLATORS --no-wrap --no-location -k -ktr -ktrNOOP --msgid-bugs-address='<s.huelswitt@gmx.de>' -o $@ $^

%.po: $(I18Npot)
	msgmerge -U --no-wrap --no-location --backup=none -q $@ $<
	@touch $@

%.mo: %.po
	msgfmt -c -o $@ $<

$(I18Nmsgs): $(LOCALEDIR)/%/LC_MESSAGES/$(I18Nmo): $(PODIR)/%.mo
	@mkdir -p $(dir $@)
	cp $< $@

i18n-$(PLUGIN): $(I18Nmsgs)

$(I18Nmsgs2): $(LOCALEDIR)/%/LC_MESSAGES/$(I18Nmo2): $(PODIR)/%.mo
	@mkdir -p $(dir $@)
	cp $< $@

i18n-$(PLUGIN2): $(I18Nmsgs2)

i18n.c: $(PODIR)/*.po i18n-template.c po2i18n.pl
	perl ./po2i18n.pl <i18n-template.c >i18n.c

version.c: FORCE
	@echo >$@.new "/* this file will be overwritten without warning */"; \
	 echo >>$@.new 'const char *PluginVersion =' '"'$(VERSION)'";'; \
	 diff $@.new $@ >$@.diff 2>&1; \
	 if test -s $@.diff; then mv -f $@.new $@; fi; \
	 rm -f $@.new $@.diff;

dist: clean
	@-rm -rf $(TMPDIR)/$(ARCHIVE)
	@mkdir $(TMPDIR)/$(ARCHIVE)
	@cp -a * $(TMPDIR)/$(ARCHIVE)
	@tar czf $(PACKAGE).tar.gz -C $(TMPDIR) $(ARCHIVE)
	@-rm -rf $(TMPDIR)/$(ARCHIVE)
	@echo Distribution package created as $(PACKAGE).tar.gz

clean:
	@-rm -f $(OBJS) $(OBJS2) $(DEPFILE) libvdr-*.so $(PACKAGE).tar.gz core* *~
	@-rm -f version.c i18n.c
	@-rm -f $(PODIR)/*.mo

FORCE:
