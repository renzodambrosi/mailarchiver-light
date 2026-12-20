#!/usr/bin/env bash
set -euo pipefail
mkdir -p build/rocky
fetch() {
    local f=build/rocky/$2
    if ! test -s "$f"; then
        curl --retry 3 -fsSL "https://deb.debian.org/debian/pool/main/$1" -o "$f.part"
        mv "$f.part" "$f"
    fi
}
fetch libp/libpst/libpst_0.6.76.orig.tar.gz libpst.tar.gz
for name in libsodium_1.0.18.orig.tar.gz libsodium_1.0.18-1+deb13u1.debian.tar.xz; do
    fetch "libs/libsodium/$name" "$name"
done
docker build -t mailarchiver-rocky:9 -f build-env/Dockerfile.rocky build/rocky
out=$(mktemp -d "$PWD/build/rpm.XXXXXXXX")
trap 'rm -rf "$out"' EXIT
tar cf - Makefile VERSION src third_party ui packaging tools/embed.py README.md README.en.md MailArchiver.example.ini MailArchiver.esempio.ini LICENSE THIRD-PARTY.txt LIBSODIUM-LICENSE.txt -C "$1" "Manuale MailArchiver.rtf" "MailArchiver Manual.rtf" |
docker run --rm -i --network none --user "$(id -u):$(id -g)" -v "$out:/out" -w /tmp mailarchiver-rocky:9 bash -ec '
    export HOME=/tmp
    cd /work
    tar xf -
    make -s -j4 PLATFORM=linux EXTRA_INC="-DMAILARCHIVER_RPM -I/opt/sodium/include" UNIX_LIBS="-lcurl /opt/sodium/lib/libsodium.a -pthread" LDFLAGS="-s"
    rpmbuild -bb --define "_topdir /tmp/rpmbuild" --define "app_version $(cat VERSION)" packaging/mailarchiver-light.spec
    cp /tmp/rpmbuild/RPMS/x86_64/*.rpm /out/
'
cp "$out"/*.rpm "$1/"
cp build/rocky/libpst.tar.gz "$1/libpst_0.6.76.orig.tar.gz"
