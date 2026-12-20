#!/bin/sh
# Cross-build only. Native MSYS2 can use the equivalent mingw64 packages.
set -eu
cd "$(dirname "$0")/.."
dest=build/win-libs
mkdir -p "$dest"
cd "$dest"
while read -r hash pkg; do
    f=mingw-w64-x86_64-$pkg-any.pkg.tar.zst
    test -f "$f" || curl -fLSs "https://repo.msys2.org/mingw/mingw64/$f" -o "$f"
    echo "$hash  $f" | sha256sum -c -
    tar xf "$f" mingw64
done <<'PACKAGES'
123768f30ae14ba654a6feb70f8526146a331bc85f831a91a549ffb3f6cbffc7 bzip2-1.0.8-4
2357ba49658fe45aa101c461ef02749388a60e4e79b30acf908b227846c42c2f openssl-4.1.1-3
b91ecf5279a4840452ecf9c7cf4975bade19d778b0af2e64e64e6adcd2846e08 xz-5.8.5-1
PACKAGES
