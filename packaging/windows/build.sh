#!/usr/bin/env bash
# Run on an x86-64 Debian 13 host. See README.md for details.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
: "${WIN_HOME:?Choose a writable build directory outside the source checkout}"
mkdir -p "$WIN_HOME"
export WIN_HOME=$(cd "$WIN_HOME" && pwd)
export PATH="$WIN_HOME/tc/usr/bin:$PATH"
jobs=${JOBS:-2}
cross=x86_64-w64-mingw32ucrt
cd "$WIN_HOME"
case "${1:-all}" in
  all)
    python3 "$here/prepare.py"
    (
      cd ffmpeg-9.0.3
      ./configure --prefix="$WIN_HOME/ffmpeg" --arch=x86_64 --target-os=mingw32 \
        --cross-prefix="$cross-" --enable-cross-compile --disable-autodetect \
        --disable-debug --disable-x86asm --disable-static --enable-shared \
        --disable-network --disable-everything --disable-programs --disable-doc \
        --disable-avdevice --disable-avfilter --disable-swresample \
        --enable-decoder=png --enable-encoder=png --enable-muxer=image2 \
        --enable-demuxer=image2 --enable-protocol=file --optflags=-O1
      make -j"$jobs"
      make install
    )
    cmake -S tiff-4.7.2 -B tiffbuild -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE="$here/toolchain.cmake" -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_INSTALL_PREFIX="$WIN_HOME/extra" -Dtiff-tools=OFF -Dtiff-tests=OFF \
      -Dtiff-contrib=OFF -Dtiff-docs=OFF -Dtiff-cxx=OFF -Dtiff-static=OFF \
      -Dtiff-opengl=OFF -Dzlib=OFF -Dlibdeflate=OFF -Djpeg=OFF -Dlerc=OFF \
      -Dlzma=OFF -Dwebp=OFF -Dzstd=OFF -Djbig=OFF
    cmake --build tiffbuild -j"$jobs"
    cmake --install tiffbuild --strip
    ;;
  rebuild) ;;
  *) echo "Use build.sh [all|rebuild]" >&2; exit 1 ;;
esac
cmake -S "$repo" -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$here/toolchain.cmake"
cmake --build build -j"$jobs"
python3 "$here/package.py"
