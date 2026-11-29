#!/bin/zsh
# Builds the pinned OpenAL Soft release as a shared library for macOS 26.0 and
# installs it into <prefix>. Homebrew's bottle targets the host OS (27.0), which
# exceeds the app's LSMinimumSystemVersion, so the app links this build instead.
# HAVE_WFUNCTION_EFFECTS=OFF: upstream 1.25.2 fails -Werror=function-effects on the current SDK.
# Usage: build_openal_soft.sh <prefix> <work-dir>
set -eu
version=1.25.2
sha256=1dbaac44e7579d5bc8847ca8db4b2e8b9fd3961041f35ee20def4958301e1089
url="https://openal-soft.org/openal-releases/openal-soft-$version.tar.bz2"
deployment_target=26.0
prefix=${1:?prefix} work=${2:?work dir}
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"

stamp="$prefix/.built-$version-macos$deployment_target"
[[ -f $stamp && -f $prefix/lib/libopenal.dylib ]] && exit 0

mkdir -p "$work"
tarball="$work/openal-soft-$version.tar.bz2"
if [[ ! -f $tarball ]]; then
  curl -fsSL -o "$tarball.part" "$url"
  mv "$tarball.part" "$tarball"
fi
[[ $(shasum -a 256 "$tarball" | cut -d' ' -f1) == $sha256 ]] || {
  print -u2 -- "OpenAL Soft tarball checksum mismatch: $tarball"; rm -f "$tarball"; exit 1; }

src="$work/openal-soft-$version"
rm -rf "$src" "$work/build" "$prefix"
tar -xjf "$tarball" -C "$work"
cmake -S "$src" -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$deployment_target \
  -DHAVE_WFUNCTION_EFFECTS=OFF \
  -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_INSTALL_NAME_DIR="$prefix/lib" -DLIBTYPE=SHARED \
  -DALSOFT_UTILS=OFF -DALSOFT_EXAMPLES=OFF -DALSOFT_TESTS=OFF -DALSOFT_INSTALL_CONFIG=OFF
ninja -C "$work/build" install
touch "$stamp"
