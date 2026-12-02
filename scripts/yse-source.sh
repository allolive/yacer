#!/bin/bash
# yse-source.sh <yse checkout> <commit> <CoreELEC tree>
#
# The yse package's source from a local commit, as yse's release
# (https://github.com/allolive/yse/releases/download/yse-<ver>/yse-<ver>.tar.xz)
# has it, for a build before that commit is published: the tree under
# yse-<short sha>/, the Rust core's crates vendored at its core/Cargo.lock
# (the package builds offline), made reproducibly as yse's
# scripts/release-tarball.sh makes it, with the stamps CoreELEC's get checks,
# in the tree's sources/yse/. For a published commit it is the release's
# tarball byte for byte. Then the overlay package's version and checksum are
# set to it. Run it before a build that includes the package.
set -euo pipefail
src=$(cd "$1" && pwd)
full=$(git -C "$src" rev-parse --verify "$2^{commit}")
commit=$(git -C "$src" rev-parse --short=10 "$full")
tree=$(cd "$3" && pwd)
here=$(cd "$(dirname "$0")/.." && pwd)
ver="$commit"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
top="$work/yse-$ver"
mkdir -p "$top"
git -C "$src" archive "$full" | tar -x -C "$top"
(
  cd "$top/core"
  export CARGO_TARGET_DIR="$work/target"
  cargo fetch --locked
  mkdir -p .cargo
  cargo vendor --locked vendor > .cargo/config.toml
)
rm -rf "$work/target"
tarball="$tree/sources/yse/yse-$ver.tar.xz"
mkdir -p "$tree/sources/yse"
# reproducible: sorted, fixed owner, modes and time (the commit's), xz on one thread
when=$(git -C "$src" log -1 --format=%cI "$full")
tar -C "$work" --sort=name --owner=0 --group=0 --numeric-owner --mtime="$when" \
  --mode='u+rwX,go+rX,go-w' -cf - "yse-$ver" | xz -6 -T1 > "$tarball"
sha=$(sha256sum "$tarball" | cut -d' ' -f1)
url="https://github.com/allolive/yse/releases/download/yse-$ver/yse-$ver.tar.xz"
echo "$url" > "$tarball.url"
echo "$sha" > "$tarball.sha256"
mk="$here/overlay/packages/audio/yse/package.mk"
sed -i -e "s/^PKG_VERSION=.*/PKG_VERSION=\"$ver\"/" -e "s/^PKG_SHA256=.*/PKG_SHA256=\"$sha\"/" "$mk"
echo "yse $ver: $tarball ($sha); $mk set"
