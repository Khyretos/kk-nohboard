#!/bin/sh
# Makes the AppImage and the .tar.gz from a finished build.
#   pack.sh BUILD OUT APPIMAGETOOL RUNTIME
set -eu
build=$1 out=$2 tool=$3 runtime=$4
root=$(cd "$(dirname "$0")/../.." && pwd)
version=$("$build/kk-nohboard" --version | awk '{print $NF}')
app=$(mktemp -d)/AppDir
mkdir -p "$out" "$app"

DESTDIR=$app cmake --install "$build" --strip
rsvg-convert -w 256 -h 256 "$root/assets/icon.svg" -o "$app/kk-nohboard.png"
cp "$app/kk-nohboard.png" "$app/.DirIcon"
cp "$root/packaging/linux/kk-nohboard.desktop" "$app/"
echo "X-AppImage-Version=$version" >> "$app/kk-nohboard.desktop"
ln -s usr/bin/kk-nohboard "$app/AppRun"

tar -C "$app" -czf "$out/kk-nohboard-linux-x86_64.tar.gz" usr
ARCH=x86_64 VERSION=$version "$tool" --no-appstream --runtime-file "$runtime" "$app" "$out/kk-nohboard-x86_64.AppImage"
