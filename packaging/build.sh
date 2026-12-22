#!/bin/sh
# Builds the downloads into dist/. Needs only Docker.
#   packaging/build.sh linux|windows|macos ...
set -eu
cd "$(dirname "$0")/.."
for system in "${@:-linux}"; do
    docker build -f packaging/docker/Dockerfile --target "$system" --output "dist/$system" .
    ls -l "dist/$system"
done
