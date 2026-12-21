#!/bin/bash
# Publish the newest version in flat APT and RPM repositories.
set -euo pipefail
export GNUPGHOME=${GNUPGHOME:-"$HOME/.local/share/mailarchiver-signing"}
v=$(cat VERSION)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/apt" "$work/rpm"
cp dist/v"$v"/*.deb "$work/apt/"
cp dist/v"$v"/*.rpm "$work/rpm/"
cp tools/release-key.asc "$work/"
(
 cd "$work/apt"
 dpkg-scanpackages . /dev/null >Packages
 gzip -n -c Packages >Packages.gz
 apt-ftparchive -o APT::FTPArchive::Release::Origin=MailArchiver -o APT::FTPArchive::Release::Label=MailArchiver release . >../Release
 mv ../Release .
 gpg --batch --clear-sign --output InRelease Release
 gpg --batch --armor --detach-sign --output Release.gpg Release
)
docker run --rm --network none -u "$(id -u):$(id -g)" -v "$work/rpm:/repo" -w /repo ma-repo-sign:9 createrepo_c --database .
bash tools/sign.sh "$work/rpm/repodata/repomd.xml"
if [ -d packages ]; then mv packages "build/repos-before-$v"; fi
mkdir packages
cp -R "$work/." packages/
