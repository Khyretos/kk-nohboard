# syntax=docker/dockerfile:1
# Builds the program for one system, with all tools inside. Use packaging/build.sh.

# ---- Linux ----
# An older Ubuntu, so that the program also starts on older systems.
FROM ubuntu:22.04 AS linux-tools
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential cmake ninja-build pkg-config wget ca-certificates file librsvg2-bin squashfs-tools \
        libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev libxss-dev libxtst-dev \
        libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libegl1-mesa-dev libgl1-mesa-dev \
        libgles2-mesa-dev libdrm-dev libgbm-dev libdbus-1-dev libibus-1.0-dev \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src

# All tests on a hidden desktop. Fails when they go through less than 85% of the code.
FROM linux-tools AS test-run
RUN apt-get update && apt-get install -y --no-install-recommends \
        python3 xvfb weston xkb-data libgl1-mesa-dri fonts-dejavu-core fonts-liberation && rm -rf /var/lib/apt/lists/*
COPY . .
RUN cmake -S . -B /build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DKK_WERROR=ON -DKK_COVERAGE=ON && cmake --build /build
RUN tests/all.sh /build >/tests.txt 2>&1 || { cat /tests.txt; exit 1; }; tail -n 45 /tests.txt

FROM scratch AS test
COPY --from=test-run /tests.txt /

FROM linux-tools AS linux-build
COPY . .
RUN cmake -S . -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DKK_WERROR=ON -DKK_UI_TESTS=OFF -DCMAKE_INSTALL_PREFIX=/usr \
        -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc" \
    && cmake --build /build && ctest --test-dir /build --output-on-failure

FROM linux-build AS linux-pack
RUN wget -q https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage -O /tmp/appimagetool \
    && wget -q https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-x86_64 -O /tmp/runtime \
    && chmod +x /tmp/appimagetool && cd /opt && /tmp/appimagetool --appimage-extract >/dev/null
RUN sh packaging/linux/pack.sh /build /out /opt/squashfs-root/AppRun /tmp/runtime

FROM scratch AS linux
COPY --from=linux-pack /out/ /

# ---- Windows ----
FROM ubuntu:24.04 AS windows-build
RUN apt-get update && apt-get install -y --no-install-recommends \
        cmake ninja-build ca-certificates gcc-mingw-w64-x86-64-posix g++-mingw-w64-x86-64-posix \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY . .
RUN cmake -S . -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release -DKK_WERROR=ON -DCMAKE_TOOLCHAIN_FILE=/src/cmake/mingw.cmake \
    && cmake --build /build \
    && mkdir /out && cp /build/kk-nohboard.exe /build/kk-core-tests.exe /build/kk-ui-tests.exe /out/ \
    && x86_64-w64-mingw32-strip /out/*.exe

FROM scratch AS windows
COPY --from=windows-build /out/ /

# ---- macOS, for both Apple and Intel processors ----
FROM crazymax/osxcross:26.5-r0-ubuntu AS osxcross
FROM ubuntu:24.04 AS macos-build
RUN apt-get update && apt-get install -y --no-install-recommends clang cmake ninja-build ca-certificates zip \
    && rm -rf /var/lib/apt/lists/*
COPY --from=osxcross /osxcross /osxcross
ENV PATH="/osxcross/bin:${PATH}" LD_LIBRARY_PATH=/osxcross/lib MACOSX_DEPLOYMENT_TARGET=11.0
WORKDIR /src
COPY . .
RUN for arch in arm64 x86_64; do \
        cmake -S . -B /build-$arch -G Ninja -DCMAKE_BUILD_TYPE=Release -DKK_TESTS=OFF \
            -DCMAKE_TOOLCHAIN_FILE=/src/cmake/osxcross.cmake -DOSXCROSS=/osxcross -DKK_ARCH=$arch \
        && cmake --build /build-$arch || exit 1; \
    done
RUN mkdir /out && cd /out && cp -r "/build-arm64/KK NohBoard.app" . \
    && lipo -create "/build-arm64/KK NohBoard.app/Contents/MacOS/KK NohBoard" "/build-x86_64/KK NohBoard.app/Contents/MacOS/KK NohBoard" \
        -output "KK NohBoard.app/Contents/MacOS/KK NohBoard" \
    && zip -qr kk-nohboard-macos.zip "KK NohBoard.app" && rm -r "KK NohBoard.app"

FROM scratch AS macos
COPY --from=macos-build /out/ /
