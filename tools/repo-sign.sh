#!/bin/bash
# Sign a newly built RPM without putting the private key in Docker.
set -euo pipefail
test "$#" -eq 1
export GNUPGHOME=${GNUPGHOME:-"$HOME/.local/share/mailarchiver-signing"}
key=$(gpg --batch --show-keys --with-colons tools/release-key.asc | awk -F: '$1=="fpr"{print $10;exit}')
rpm=$(realpath "$1")
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
cp "$rpm" tools/release-key.asc "$tmp/"
gpgconf --launch gpg-agent
socket=$(gpgconf --list-dirs agent-extra-socket)
test -S "$socket"
docker run --rm --network none -u "$(id -u):$(id -g)" -v "$tmp:/work" -v "$socket:/agent" -w /work -e HOME=/work -e GNUPGHOME=/work/gnupg -e KEY="$key" ma-repo-sign:9 bash -ec '
mkdir -m 700 gnupg
ln -s /agent gnupg/S.gpg-agent
gpg2 --batch --no-autostart --import release-key.asc
rpmsign --define "_gpg_name $KEY" --define "_gpg_digest_algo sha256" --addsign *.rpm
rpmkeys --dbpath /work/db --import release-key.asc
rpmkeys --dbpath /work/db --checksig -v *.rpm | tee checked
grep -q "Signature.*: OK" checked
'
cp "$tmp/$(basename "$rpm")" "$rpm"
