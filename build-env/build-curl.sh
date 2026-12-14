#!/bin/sh
# Compila libcurl statica per Windows (TLS di sistema: Schannel), senza altre dipendenze.
# Uso (dalla cartella principale del progetto):
#   Linux (cross):  sh build-env/build-curl.sh
#   Windows MSYS2:  sh build-env/build-curl.sh        (shell "MSYS2 MINGW64")
# Risultato: third_party/curl-win/{include,lib/libcurl.a}
set -e
CURL_VERSION=8.24.0
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC="$ROOT/third_party/curl-src"
OUT="$ROOT/third_party/curl-win"
if [ -f "$OUT/lib/libcurl.a" ] && [ "$1" != "--force" ]; then
  echo "libcurl già compilata ($OUT/lib/libcurl.a). Usa --force per ricompilarla."; exit 0
fi
if [ ! -f "$SRC/CMakeLists.txt" ]; then
  echo "scarico i sorgenti di curl $CURL_VERSION…"
  mkdir -p "$SRC"
  curl -fsSL "https://curl.se/download/curl-$CURL_VERSION.tar.xz" -o /tmp/curl-src.tar.xz
  tar -xJf /tmp/curl-src.tar.xz -C "$SRC" --strip-components=1
fi
BUILD=/tmp/curl-build
rm -rf "$BUILD" && mkdir -p "$BUILD" && cd "$BUILD"
TC=""
case "$(uname -s)" in
  MINGW*|MSYS*) ;;   # compilatore nativo di MSYS2
  *)
    cat > tc.cmake <<'TC'
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)
set(CMAKE_FIND_ROOT_PATH /usr/x86_64-w64-mingw32)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
TC
    TC="-DCMAKE_TOOLCHAIN_FILE=$BUILD/tc.cmake";;
esac
cmake -G Ninja "$SRC" $TC -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$OUT" \
  -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DBUILD_LIBCURL_DOCS=OFF \
  -DBUILD_MISC_DOCS=OFF -DENABLE_CURL_MANUAL=OFF -DCURL_USE_SCHANNEL=ON -DCURL_USE_OPENSSL=OFF -DCURL_ZLIB=OFF \
  -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF -DUSE_NGHTTP2=OFF -DUSE_LIBIDN2=OFF -DCURL_USE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF \
  -DCURL_DISABLE_LDAP=ON -DCURL_DISABLE_LDAPS=ON -DUSE_WIN32_IDN=ON -DENABLE_UNICODE=ON -DCURL_DISABLE_RTSP=ON \
  -DCURL_DISABLE_DICT=ON -DCURL_DISABLE_TELNET=ON -DCURL_DISABLE_TFTP=ON -DCURL_DISABLE_GOPHER=ON -DCURL_DISABLE_MQTT=ON \
  -DCURL_DISABLE_FTP=ON -DCURL_DISABLE_FILE=ON -DCURL_DISABLE_SMB=ON -DCURL_DISABLE_POP3=ON -DCURL_DISABLE_SMTP=ON \
  -DCURL_DISABLE_IMAP=ON -DUSE_LIBRTMP=OFF > "$BUILD/cmake.log" 2>&1 || { tail -30 "$BUILD/cmake.log"; exit 1; }
ninja > "$BUILD/ninja.log" 2>&1 || { tail -30 "$BUILD/ninja.log"; exit 1; }
ninja install > /dev/null
rm -rf "$OUT/bin" "$OUT/share" "$OUT/lib/cmake" "$OUT/lib/pkgconfig"
echo "libcurl OK: $OUT/lib/libcurl.a"
