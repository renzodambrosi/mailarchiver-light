#pragma once
#include <cstdio>
#include <filesystem>
#ifdef _WIN32
inline FILE* open_path(const std::filesystem::path& p, const char* mode) {
    return _wfopen(p.c_str(), std::wstring(mode,mode+std::char_traits<char>::length(mode)).c_str());
}
#else
#include <ctime>
#include <unistd.h>
#include <sodium.h>
using UINT = unsigned;
inline FILE* open_path(const std::filesystem::path& p, const char* mode) { return fopen(p.c_str(),mode); }
inline int localtime_s(tm* dest,const time_t* t){return localtime_r(t,dest)?0:-1;}
inline int gmtime_s(tm* dest,const time_t* t){return gmtime_r(t,dest)?0:-1;}
#define _fseeki64 fseeko
#define _ftelli64 ftello
#endif
