// Newer MSYS2 static OpenSSL uses the unprefixed 64-bit time / 32-bit
// size spelling. Older MinGW runtimes only export the underscored variant.
#ifdef _WIN32
#include <sys/stat.h>
#ifdef stat64i32
#undef stat64i32
#endif
extern "C" int stat64i32(const char* path, struct _stat64i32* info) {
    return _stat64i32(path, info);
}
#endif
