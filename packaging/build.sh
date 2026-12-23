#!/bin/sh
# Builds the downloads into dist/. Needs only Docker.
#   packaging/build.sh linux|windows|macos ...
#   packaging/build.sh test      all tests, and how much of the code they go through
set -eu
cd "$(dirname "$0")/.."
for system in "${@:-linux}"; do
    docker build -f packaging/docker/Dockerfile --target "$system" --output "dist/$system" .
    ls -l "dist/$system"
done
