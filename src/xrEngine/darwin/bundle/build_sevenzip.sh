#!/bin/zsh
# Build the pinned archive helper for the app's macOS 26 deployment floor.
# Usage: build_sevenzip.sh <prefix> <work-dir>
set -eu
version=26.06
sha256=a4e374c8f864f51df48c2cfd0e1413ec3b2ea030deae852d6a655402ebb61ac4
url="https://github.com/ip7z/7zip/releases/download/$version/7z2606-src.tar.xz"
deployment_target=26.0
prefix=${1:?prefix} work=${2:?work dir}
stamp="$prefix/.built-$version-macos$deployment_target"
[[ -f $stamp && -x $prefix/7zz ]] && exit 0

mkdir -p "$work" "$prefix"
tarball="$work/7z2606-src.tar.xz"
if [[ ! -f $tarball ]]; then
  curl -fsSL --retry 2 -o "$tarball.part" "$url"
  mv "$tarball.part" "$tarball"
fi
[[ $(shasum -a 256 "$tarball" | cut -d' ' -f1) == $sha256 ]] || {
  print -u2 -- "7-Zip tarball checksum mismatch: $tarball"; exit 1; }

src="$work/source-$version"
rm -rf "$src"
mkdir -p "$src"
tar -xf "$tarball" -C "$src"
export MACOSX_DEPLOYMENT_TARGET=$deployment_target
cd "$src/CPP/7zip/Bundles/Alone2"
make -j"$(sysctl -n hw.logicalcpu)" -f ../../cmpl_mac_arm64.mak \
  DISABLE_RAR_COMPRESS=1 "MY_ARCH=-arch arm64 -mmacosx-version-min=$deployment_target"
cp b/m_arm64/7zz "$prefix/7zz.part"
chmod 755 "$prefix/7zz.part"
mv "$prefix/7zz.part" "$prefix/7zz"
touch "$stamp"
