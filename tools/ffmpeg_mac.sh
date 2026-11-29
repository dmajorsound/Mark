#!/bin/sh
# FFmpeg for MARK on the Mac: shared libraries (LGPL: replaceable), Apple Silicon + Intel merged with lipo.
# usage: ffmpeg_mac.sh <ffmpeg source> <install prefix>
set -e
SRC="$1"; OUT="$2"; HERE="$(cd "$(dirname "$0")" && pwd)"
for ARCH in arm64 x86_64; do
  B="$OUT-build-$ARCH"; P="$OUT-$ARCH"
  rm -rf "$B"; mkdir -p "$B"; cd "$B"
  EXTRA=""
  if [ "$ARCH" = arm64 ]; then EXTRA="--enable-cross-compile --arch=aarch64 --target-os=darwin"; fi
  sh "$HERE/ffmpeg_configure.sh" "$SRC" "$P" --disable-static --enable-shared --install-name-dir=@rpath \
     --cc="clang -arch $ARCH" --extra-cflags="-mmacosx-version-min=11.0" --extra-ldflags="-arch $ARCH -mmacosx-version-min=11.0" $EXTRA
  make -j 4 >/dev/null
  make install >/dev/null
  cd - >/dev/null
done
rm -rf "$OUT"; mkdir -p "$OUT/lib"
cp -R "$OUT-arm64/include" "$OUT/include"
for f in "$OUT-arm64"/lib/*.dylib; do
  n=$(basename "$f")
  if [ -L "$f" ]; then cp -P "$f" "$OUT/lib/$n"; else lipo -create "$f" "$OUT-x86_64/lib/$n" -output "$OUT/lib/$n"; fi
done
ls -la "$OUT/lib"
