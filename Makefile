comma := ,
PLATFORM ?= $(if $(filter Windows_NT,$(OS)),windows,$(if $(filter Darwin,$(shell uname -s)),macos,linux))
VERSION := $(shell cat VERSION)
B = build/$(PLATFORM)
TP = third_party
ifeq ($(PLATFORM),windows)
CROSS ?= $(if $(filter Windows_NT,$(OS)),,x86_64-w64-mingw32-)
CXX = $(CROSS)g++
CC = $(CROSS)gcc
WINDRES = $(CROSS)windres
TP = third_party
CURL = $(TP)/curl-win

DEFS = -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -DNOMINMAX -DWIN32_LEAN_AND_MEAN -DCURL_STATICLIB
LDFLAGS = -municode -static -static-libgcc -static-libstdc++ -s
WINLIBS ?= $(if $(filter Windows_NT,$(OS)),/mingw64,build/win-libs/mingw64)
LIBS = $(CURL)/lib/libcurl.a third_party/sodium-win/lib/libsodium.a $(WINLIBS)/lib/libssl.a $(WINLIBS)/lib/libcrypto.a $(WINLIBS)/lib/libbz2.a $(WINLIBS)/lib/liblzma.a -lgdi32 -lws2_32 -lcrypt32 -lbcrypt -lsecur32 -liphlpapi -lnormaliz -lshell32 -lole32 -luser32 -ladvapi32 -lshlwapi -ldnsapi

EXTRA_INC = -I$(CURL)/include -Ithird_party/sodium-win/include -DSODIUM_STATIC -DLZMA_API_STATIC -I$(WINLIBS)/include
RES = $(B)/res.o
EXT = .exe
else
UNIX_LIBS ?= -lcurl -lsodium -pthread
LIBS = $(UNIX_LIBS) -lresolv -lssl -lcrypto -llzma -lbz2
ifeq ($(PLATFORM),macos)
LIBS += -liconv
EXTRA_INC = -I$(shell brew --prefix libsodium)/include -I$(shell brew --prefix openssl)/include -I$(shell brew --prefix xz)/include
LDFLAGS = -L$(shell brew --prefix libsodium)/lib -L$(shell brew --prefix openssl)/lib -L$(shell brew --prefix xz)/lib
endif
endif
DEFS += -DAPP_VERSION='"$(VERSION)"'
INC = -I$(TP)/re2 -Isrc -I$(TP)/sqlite -I$(TP)/httplib -I$(TP) -I$(TP)/miniz $(EXTRA_INC) -I$(B)
CXXFLAGS = -std=c++17 -O2 -Wall -Wno-unused-function -Wno-sign-compare $(DEFS) $(INC)
SQLITE_FLAGS = -DSQLITE_ENABLE_FTS5 -DSQLITE_THREADSAFE=2 -DSQLITE_DQS=0 -DSQLITE_DEFAULT_FOREIGN_KEYS=1 \
  -DSQLITE_ENABLE_MATH_FUNCTIONS -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DEFAULT_WAL_SYNCHRONOUS=1 -DSQLITE_MAX_MMAP_SIZE=1073741824
CFLAGS = -O2 $(DEFS) $(INC)
SRCS = $(wildcard src/*.cpp)
RE2_OBJS = $(patsubst $(TP)/re2/%.cc,$(B)/re2/%.o,$(wildcard $(TP)/re2/re2/*.cc $(TP)/re2/util/*.cc))
OBJS = $(RE2_OBJS) $(patsubst src/%.cpp,$(B)/%.o,$(SRCS)) $(B)/sqlite3.o $(B)/miniz.o $(RES)
UI = $(wildcard ui/*)

all: $(B)/MailArchiver$(EXT)

$(B)/ui_data.h: $(UI) VERSION tools/embed.py
	@mkdir -p $(B)
	python3 tools/embed.py ui $(B)/ui_data.h

$(B)/re2/%.o: $(TP)/re2/%.cc
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(B)/web.o: $(B)/ui_data.h

$(B)/%.o: src/%.cpp VERSION $(wildcard src/*.h src/*.inc)
	@mkdir -p $(B)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(B)/sqlite3.o: $(TP)/sqlite/sqlite3.c
	@mkdir -p $(B)
	$(CC) $(CFLAGS) $(SQLITE_FLAGS) -c $< -o $@

$(B)/miniz.o: $(TP)/miniz/miniz.c
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -c $< -o $@

$(B)/res.o: res/app.rc res/app.manifest res/app.ico VERSION
	@mkdir -p $(B)
	$(WINDRES) -I res res/app.rc -DAPP_VER=$(VERSION) -DVER_NUM=$(subst .,$(comma),$(VERSION)),0 -O coff -o $@

$(B)/MailArchiver$(EXT): $(OBJS)
	@mkdir -p $(B)
	$(CXX) $(LDFLAGS) -o $@ $(OBJS) $(LIBS)

clean:
	rm -rf $(B)

.PHONY: all clean

.PHONY: release
release:
	python3 tools/release.py

.PHONY: test-mass
test-mass: $(filter-out $(B)/main.o,$(OBJS))
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $(B)/test-mass$(EXT) tools/test_mass_targets.cpp $^ $(LIBS)
	$(B)/test-mass$(EXT)
