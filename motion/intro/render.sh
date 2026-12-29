#!/usr/bin/env bash
# Run from the repository root with an empty scratch output directory.
set -euo pipefail
out=${1:?Specify the output directory}
mkdir -p "$out"
export OMP_NUM_THREADS=${OMP_NUM_THREADS:-2}
blender -b --factory-startup --disable-autoexec --python-exit-code 1 \
    --python motion/intro/scene.py -- "$out" --geometry --save
"${CXX:-c++}" -std=c++20 -O3 -ffast-math -fopenmp motion/intro/studio.cpp -o "$out/studio"
"$out/studio" "$out/scene.bin" 1920 1080 2 1 168 | \
    ffmpeg -y -v error -f rawvideo -pix_fmt rgb24 -s 1920x1080 -framerate 60 -i pipe:0 \
    -filter_complex_threads 2 -filter_complex \
    "[0:v]split=2[a][b];[a]scale=out_color_matrix=bt709:flags=accurate_rnd+full_chroma_int,format=yuv420p[mp];[b]tmix=frames=2:weights='1 1',select='mod(n,2)',setpts=N/(30*TB),scale=1280:720:flags=lanczos+accurate_rnd,format=yuvj444p[qt]" \
    -map "[mp]" -c:v libx264 -preset fast -crf 14 -threads 2 -colorspace bt709 -color_trc bt709 -color_primaries bt709 -movflags +faststart -an "$out/Zerix-intro.mp4" \
    -map "[qt]" -c:v mjpeg -threads 1 -q:v 3 -fps_mode passthrough -an -f mjpeg "$out/zerix-intro.mjpg"
python3 motion/intro/index.py "$out"
python3 tests/intro.py "$out" --ffprobe "$(command -v ffprobe)"
