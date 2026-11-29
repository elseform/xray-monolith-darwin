#!/bin/zsh
# Build the pinned oneTBB release for the app macOS 26.0 / ARM64 floor.
# Usage: build_tbb.sh <prefix> <work-dir>
set -eu
version=2023.2.0
sha256=80cb62e62defeee67ea1885a6f72d97ac81404f8fde9cded62fb51524808a30c
deployment_target=26.0
prefix=${1:?prefix} work=${2:?work dir}
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"

stamp="$prefix/.built-$version-macos$deployment_target"
[[ -f $stamp && -f $prefix/lib/libtbb.12.20.dylib && -f $prefix/lib/cmake/TBB/TBBConfig.cmake ]] && exit 0

mkdir -p "$work"
tarball="$work/oneTBB-$version.tar.gz"
if [[ ! -f $tarball ]]; then
  curl -fsSL --retry 2 -o "$tarball.part" "https://github.com/uxlfoundation/oneTBB/archive/refs/tags/v$version.tar.gz"
  mv "$tarball.part" "$tarball"
fi
[[ $(shasum -a 256 "$tarball" | cut -d' ' -f1) == $sha256 ]] || {
  print -u2 -- "oneTBB tarball checksum mismatch: $tarball"; exit 1; }

src="$work/oneTBB-$version"
[[ -d $src ]] || tar -xzf "$tarball" -C "$work"
cmake -S "$src" -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$deployment_target \
  -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_INSTALL_NAME_DIR="$prefix/lib" \
  -DBUILD_SHARED_LIBS=ON -DTBB_TEST=OFF -DTCM_TEST=OFF -DTCM_BUILD=OFF \
  -DTBB4PY_BUILD=OFF
cmake --build "$work/build" --target install
[[ $(xcrun vtool -show-build "$prefix/lib/libtbb.12.20.dylib" | awk '/minos/ {print $2}') == $deployment_target ]] || {
  print -u2 -- "oneTBB minimum macOS does not match $deployment_target"; exit 1; }
touch "$stamp"
