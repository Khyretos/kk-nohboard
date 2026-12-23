#!/bin/sh
# Collects what belongs to a release in files/, with checksums and notes.md.
#   packaging/release.sh v2.0.0
set -eu
cd "$(dirname "$0")/.."
version=${1#v}
grep -q "VERSION $version " CMakeLists.txt || { echo "CMakeLists.txt has another version than $1"; exit 1; }
[ -f "docs/releases/$version.md" ] || { echo "docs/releases/$version.md is missing"; exit 1; }
rm -rf files
mkdir files
cp dist/linux/kk-nohboard-x86_64.AppImage dist/windows/kk-nohboard.exe dist/macos/kk-nohboard-macos.zip files/
(cd files && sha256sum kk-nohboard* >SHA256SUMS.txt)
{
    cat "docs/releases/$version.md"
    printf '\n### Checksums (SHA-256)\n```\n'
    cat files/SHA256SUMS.txt
    printf '```\n'
} >notes.md
