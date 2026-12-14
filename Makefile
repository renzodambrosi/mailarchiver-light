# Mail Archiver Win - compilazione con MinGW-w64 (statica, nessuna DLL esterna)
#   da Linux:  make            (serve x86_64-w64-mingw32-g++ "posix")
#   da MSYS2:  make CROSS=     (shell MINGW64, con mingw-w64-x86_64-gcc)
CROSS ?= x86_64-w64-mingw32-
CXX = $(CROSS)g++
CC = $(CROSS)gcc
WINDRES = $(CROSS)windres
TP = third_party
CURL = $(TP)/curl-win

DEFS = -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -DNOMINMAX -DWIN32_LEAN_AND_MEAN -DCURL_STATICLIB
INC = -Isrc -I$(TP)/sqlite -I$(TP)/httplib -I$(TP) -I$(TP)/miniz -I$(CURL)/include -Ibuild
CXXFLAGS = -std=c++17 -O2 -Wall -Wno-unused-function -Wno-sign-compare $(DEFS) $(INC)
SQLITE_FLAGS = -DSQLITE_ENABLE_FTS5 -DSQLITE_THREADSAFE=2 -DSQLITE_DQS=0 -DSQLITE_DEFAULT_FOREIGN_KEYS=1 \
  -DSQLITE_ENABLE_MATH_FUNCTIONS -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DEFAULT_WAL_SYNCHRONOUS=1 -DSQLITE_MAX_MMAP_SIZE=1073741824
CFLAGS = -O2 $(DEFS) $(INC)
LDFLAGS = -municode -static -static-libgcc -static-libstdc++ -s
LIBS = $(CURL)/lib/libcurl.a -lws2_32 -lcrypt32 -lbcrypt -lsecur32 -liphlpapi -lnormaliz -lshell32 -lole32 -luser32 -ladvapi32 -lshlwapi

SRCS = $(wildcard src/*.cpp)
OBJS = $(patsubst src/%.cpp,build/%.o,$(SRCS)) build/sqlite3.o build/miniz.o build/res.o
UI = $(wildcard ui/*)

all: dist/MailArchiver.exe

build/ui_data.h: $(UI) tools/embed.py
	@mkdir -p build
	python3 tools/embed.py ui build/ui_data.h

build/%.o: src/%.cpp $(wildcard src/*.h) build/ui_data.h
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/sqlite3.o: $(TP)/sqlite/sqlite3.c
	@mkdir -p build
	$(CC) $(CFLAGS) $(SQLITE_FLAGS) -c $< -o $@

build/miniz.o: $(TP)/miniz/miniz.c
	@mkdir -p build
	$(CC) $(CFLAGS) -c $< -o $@

build/res.o: res/app.rc res/app.manifest res/app.ico
	@mkdir -p build
	$(WINDRES) -I res res/app.rc -O coff -o $@

dist/MailArchiver.exe: $(OBJS)
	@mkdir -p dist
	$(CXX) $(LDFLAGS) -o $@ $(OBJS) $(LIBS)

clean:
	rm -rf build dist/MailArchiver.exe

.PHONY: all clean
