# Notepad++ for Linux (GTK 3), built from the notepad-plus-plus repository this folder is in:
# its scintilla/, lexilla/ and PowerEditor data, with a GTK front end (src/).
#
#   make              the editor and its data (build/notepad++, run it from there), and the plugins
#                     when they are enabled (see PLUGINS)
#   make editor       the editor and its data only
#   make plugins      the bundled plugins (the plugins/ submodule) into build/plugins
#   make deb          build/notepadpp-linux_<version>_<arch>.deb
#   make rpm          RPMs built in containers of each distro (DISTS="fedora:latest ...")
#   make install      install into $(DESTDIR)$(PREFIX)
#
# PLUGINS=1 builds and packages the plugins from the plugins/ submodule
# (git submodule update --init linux/plugins); PLUGINS=0 builds Notepad++ alone, without the
# submodule. Default: 1 when the submodule is checked out.

NPP      := ..
SCI      := $(NPP)/scintilla
LEX      := $(NPP)/lexilla
PORT_VERSION := 0.16.1
NPP_VERSION  := $(shell sed -n 's/^\#define VERSION_PRODUCT_VALUE L"\([0-9.]*\).*/\1/p' $(NPP)/PowerEditor/src/resource.h 2>/dev/null)
VERSION  ?= $(PORT_VERSION)+npp$(NPP_VERSION)
PREFIX   ?= /usr
PKG      := notepadpp-linux
PLUGINS  ?= $(if $(wildcard plugins/build-all.sh),1,0)

CC       ?= gcc
CXX      ?= g++
CXXFLAGS ?= -O2 -g
GTK_CFLAGS := $(shell pkg-config --cflags gtk+-3.0)
GTK_LIBS   := $(shell pkg-config --libs gtk+-3.0 gmodule-2.0)
ALL_CXXFLAGS = $(CXXFLAGS) -std=c++17 -Wall -Wno-unused-parameter -DGTK -DAPP_VERSION=\"$(VERSION)\" \
               -Isdk/include -I$(SCI)/include -I$(LEX)/include $(GTK_CFLAGS) \
               -DNPP_REAL_SCINTILLA_H=\"$(abspath $(SCI))/include/Scintilla.h\"

SRCS := src/main.cpp src/editor.cpp src/find.cpp src/langdata.cpp src/plugins.cpp src/win32compat.cpp src/udl.cpp src/funclist.cpp
OBJS := $(SRCS:src/%.cpp=build/obj/%.o)

# Scintilla (GTK backend) and Lexilla, compiled here from the repository's sources with the flags
# of their own makefiles (-fPIC as for their shared libraries: they link into a PIE when the
# distro builds one), so that building leaves scintilla/ and lexilla/ untouched
SCI_LIB  := build/scintilla/scintilla.a
SCI_OBJS := $(patsubst %.cxx,build/scintilla/%.o,$(notdir $(wildcard $(SCI)/src/*.cxx $(SCI)/gtk/*.cxx))) build/scintilla/scintilla-marshal.o
SCI_FLAGS = -fPIC -DGTK -DNDEBUG -I$(SCI)/include -I$(SCI)/src $(GTK_CFLAGS) -O3 -Wpedantic -Wall
LEX_LIB  := build/lexilla/liblexilla.a
LEX_OBJS := $(patsubst %.cxx,build/lexilla/%.o,$(notdir $(wildcard $(LEX)/src/*.cxx $(LEX)/lexlib/*.cxx $(LEX)/lexers/*.cxx)))
LEX_FLAGS = -fPIC -DNDEBUG -I$(LEX)/include -I$(SCI)/include -I$(LEX)/lexlib -std=c++17 -O3 -Wall

.PHONY: all editor data deb rpm install clean run plugins version

all: editor $(if $(filter 1,$(PLUGINS)),plugins)

editor: build/notepad++ data

build/notepad++: $(OBJS) $(LEX_LIB) $(SCI_LIB) src/plugin-exports.list
	$(CXX) $(LDFLAGS) -Wl,--dynamic-list=src/plugin-exports.list -o $@ $(OBJS) $(LEX_LIB) $(SCI_LIB) $(GTK_LIBS) -lpthread

plugins:
	@[ -f plugins/build-all.sh ] || { echo "The plugins are the linux/plugins submodule: git submodule update --init linux/plugins" >&2; exit 1; }
	NPP_LINUX=$(CURDIR) NPP_BUILD=$(CURDIR)/build bash plugins/build-all.sh

build/obj/%.o: src/%.cpp src/app.h Makefile
	@mkdir -p build/obj
	$(CXX) $(ALL_CXXFLAGS) -c $< -o $@

build/scintilla/%.o: $(SCI)/src/%.cxx
	@mkdir -p build/scintilla
	$(CXX) $(SCI_FLAGS) -std=c++17 -c $< -o $@
build/scintilla/%.o: $(SCI)/gtk/%.cxx
	@mkdir -p build/scintilla
	$(CXX) $(SCI_FLAGS) -std=c++17 -c $< -o $@
build/scintilla/scintilla-marshal.o: $(SCI)/gtk/scintilla-marshal.c
	@mkdir -p build/scintilla
	$(CC) $(SCI_FLAGS) -w -c $< -o $@
$(SCI_LIB): $(SCI_OBJS)
	$(AR) rcs $@ $^

build/lexilla/%.o: $(LEX)/src/%.cxx
	@mkdir -p build/lexilla
	$(CXX) $(LEX_FLAGS) -c $< -o $@
build/lexilla/%.o: $(LEX)/lexlib/%.cxx
	@mkdir -p build/lexilla
	$(CXX) $(LEX_FLAGS) -c $< -o $@
build/lexilla/%.o: $(LEX)/lexers/%.cxx
	@mkdir -p build/lexilla
	$(CXX) $(LEX_FLAGS) -c $< -o $@
$(LEX_LIB): $(LEX_OBJS)
	$(AR) rcs $@ $^

data: build/data/.stamp

build/data/.stamp: tools/prepare-data.sh
	sh tools/prepare-data.sh $(NPP) build/data
	touch $@

deb: all
	sh tools/build-deb.sh "$(VERSION)" $(PLUGINS)

# make rpm DISTS="fedora:latest rockylinux/rockylinux:9" builds each RPM inside a container of that distro
rpm: data
	PLUGINS=$(PLUGINS) sh tools/build-rpm.sh "$(VERSION)" $(DISTS)

install: all
	install -Dm755 build/notepad++ $(DESTDIR)$(PREFIX)/bin/notepad++
	ln -sf notepad++ $(DESTDIR)$(PREFIX)/bin/npp
	install -d $(DESTDIR)$(PREFIX)/share/$(PKG)/icons
	cp -r build/data/langs.xml build/data/stylers.xml build/data/themes build/data/APIs build/data/functionList $(DESTDIR)$(PREFIX)/share/$(PKG)/
	cp -r build/data/icons/toolbar build/data/icons/toolbar-dark build/data/icons/tabbar build/data/icons/npp.png \
		$(DESTDIR)$(PREFIX)/share/$(PKG)/icons/
	for s in 16 32 48 64 128 256; do \
		install -Dm644 build/data/icons/hicolor/$$s.png $(DESTDIR)$(PREFIX)/share/icons/hicolor/$${s}x$${s}/apps/$(PKG).png; \
	done
	find $(DESTDIR)$(PREFIX)/share/$(PKG) -type f -exec chmod 644 {} +
	find $(DESTDIR)$(PREFIX)/share/$(PKG) -type d -exec chmod 755 {} +
	install -Dm644 packaging/org.notepadpp_linux.Editor.desktop $(DESTDIR)$(PREFIX)/share/applications/org.notepadpp_linux.Editor.desktop
	install -Dm644 packaging/org.notepadpp_linux.Editor.metainfo.xml $(DESTDIR)$(PREFIX)/share/metainfo/org.notepadpp_linux.Editor.metainfo.xml
	install -d $(DESTDIR)$(PREFIX)/lib/$(PKG)/plugins
	if [ "$(PLUGINS)" = 1 ]; then for d in build/plugins/*/; do [ -f "$$d$$(basename $$d).so" ] || continue; n=$$(basename $$d); \
		install -d $(DESTDIR)$(PREFIX)/lib/$(PKG)/plugins/$$n; \
		for f in $$d*; do install -m644 $$f $(DESTDIR)$(PREFIX)/lib/$(PKG)/plugins/$$n/; done; done; fi

run: all
	./build/notepad++ -multiInst

version:
	@echo $(VERSION)

clean:
	rm -rf build
