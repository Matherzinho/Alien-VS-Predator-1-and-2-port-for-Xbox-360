#!/usr/bin/env bash
set -euo pipefail
project_dir="$(cd "$(dirname "$0")/.." && pwd)"
sdk_dir="${AVP2_SDK_ROOT:-/home/Matheus/xsdk}"
compiler_dir="${AVP2_COMPILER_ROOT:-/home/Matheus/xsdk-gcc}"
build_dir="${AVP2_BUILD_DIR:-/home/Matheus/avp360-work/b2}"
ffmpeg_dir="${AVP2_FFMPEG_ROOT:-/home/Matheus/avp360-work/ext/ffmpeg-xsdk}"
cmake -S "$project_dir/platform/xbox360/avp2" -B "$build_dir" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$sdk_dir/cmake/xsdk.cmake" \
  -DXSDK_TOOLCHAIN="$compiler_dir" -DCMAKE_BUILD_TYPE=Release \
  -DAVP2_ENGINE="$project_dir/NOLF-Reconstructed-master" \
  -DAVP2_SOURCE="$project_dir/proj" \
  -DNOLF_LITHSHARED="$project_dir/nolfsrc-master/nolfsrc-master/src/lithshared" \
  -DDMUSIC="$project_dir/dmusic-master" -DFFMPEG="$ffmpeg_dir" \
  -DAVP2_HEAPPROF=OFF -DAVP2_TRACE=OFF -DAVP2_TRACE_ENGINE=OFF
cmake --build "$build_dir" -j "${AVP2_JOBS:-4}"
mkdir -p "$project_dir/build"
cp "$build_dir/avp2.xex" "$project_dir/AVP2/default.xex"
cp "$build_dir/avp2.xex" "$project_dir/build/avp2.xex"
cp "$build_dir/avp2" "$project_dir/build/avp2.elf"
sha256sum "$project_dir/build/avp2.xex" "$project_dir/build/avp2.elf"
