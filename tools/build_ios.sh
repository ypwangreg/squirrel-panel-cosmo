#!/bin/sh
# Builds the program for iOS (arm64) on Linux, without Xcode; needs clang and ld64.lld.
#   IOS_SDK=FOLDER tools/build_ios.sh OUT.tar.gz
# FOLDER/sysroot holds Darwin's headers (Apple's open-source releases), FOLDER/tbd/libSystem.tbd the link stub.
# The result is signed ad hoc: it runs on research and jailbroken phones only, see the README.
set -e
cd "$(dirname "$0")/.."; : "${IOS_SDK:?set IOS_SDK}"; OUT=${1:-o/squirrel-panel-ios-arm64.tar.gz}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT; D=$B/squirrel-panel-ios; mkdir -p "$D"
for f in src/*.c third_party/libyaml/*.c third_party/miniz/miniz.c; do
  clang --target=arm64-apple-ios16.0 -isysroot "$IOS_SDK/sysroot" -w -O2 -D_DARWIN_C_SOURCE -DMINIZ_NO_ZLIB_COMPATIBLE_NAMES \
    -DYAML_VERSION_MAJOR=0 -DYAML_VERSION_MINOR=2 -DYAML_VERSION_PATCH=5 '-DYAML_VERSION_STRING="0.2.5"' -Ithird_party/libyaml \
    -c "$f" -o "$B/$(echo "$f" | tr / _).o"
done
ld64.lld -arch arm64 -platform_version ios 16.0 26.0 -adhoc_codesign -o "$D/squirrel-panel" "$B"/*.o "$IOS_SDK/tbd/libSystem.tbd"
cp -r web data LICENSE "$D/"; mkdir -p "$(dirname "$OUT")"; tar czf "$OUT" --owner=0 --group=0 -C "$B" squirrel-panel-ios; ls -l "$OUT"
