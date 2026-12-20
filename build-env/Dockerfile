# Ambiente di compilazione: MinGW-w64 (cross da Linux) + wine per provare l'exe
FROM debian:trixie
RUN dpkg --add-architecture i386 && apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      g++-mingw-w64-x86-64-posix gcc-mingw-w64-x86-64-posix mingw-w64-tools cmake make ninja-build ca-certificates curl xz-utils zstd \
      wine wine64 python3 && rm -rf /var/lib/apt/lists/* \
 && update-alternatives --set x86_64-w64-mingw32-g++ /usr/bin/x86_64-w64-mingw32-g++-posix \
 && update-alternatives --set x86_64-w64-mingw32-gcc /usr/bin/x86_64-w64-mingw32-gcc-posix
ENV WINEDEBUG=-all WINEPREFIX=/wine
RUN wineboot -i >/dev/null 2>&1 || true
WORKDIR /src
