#!/bin/bash
# avp360: builds a minimal FFmpeg (only the Bink demuxer and decoders, no protocols/threads/asm) for the Xbox 360
# with the xsdk. Used by build.sh for AvP 2's movies (xbox/bink_ff.c).
# Usage: ffmpeg_xsdk.sh <ffmpeg source> <build dir> <install prefix>
set -e
SRC=$1; B=$2; OUT=$3
X=${XSDK_HOME:-$HOME}
mkdir -p "$B" && cd "$B"
"$SRC/configure" --prefix="$OUT" \
	--enable-cross-compile --cross-prefix="$X/xsdk-gcc/bin/powerpc-xsdk-elf-" --arch=ppc --target-os=none \
	--extra-cflags="-mcpu=cell -fno-pic -O2 -I$X/xsdk/include" \
	--extra-ldflags="-static -nostdlib -T $X/xsdk/src/xsdk.ld" \
	--extra-libs="-Wl,--start-group $X/xsdk/build/libxsdk.a -lc -lm -lgcc -Wl,--end-group" \
	--disable-everything --disable-programs --disable-doc --disable-network --disable-autodetect \
	--disable-pthreads --disable-w32threads --disable-os2threads --disable-asm --disable-runtime-cpudetect \
	--disable-avdevice --disable-avfilter --disable-swscale --disable-swresample --disable-postproc \
	--disable-debug --enable-small \
	--enable-demuxer=bink --enable-decoder=bink,binkaudio_rdft,binkaudio_dct > configure.log 2>&1 || { tail -30 configure.log; tail -40 ffbuild/config.log; exit 1; }
make -j"$(nproc)" > make.log 2>&1 || { grep -m20 -B2 -A5 "error" make.log; exit 1; }
make install > /dev/null
ls -la "$OUT/lib"
