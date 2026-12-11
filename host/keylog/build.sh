#!/bin/sh
# Builds build/KeyLog.app with swiftc (no Xcode project), signs it (ad hoc, or SIGN_IDENTITY to keep the Input
# Monitoring permission across rebuilds) and runs the self-test.
set -eu
cd "$(dirname "$0")"
rm -rf build
mkdir -p build/KeyLog.app/Contents/MacOS
swiftc -O -o build/KeyLog.app/Contents/MacOS/KeyLog Sources/*.swift
cp Info.plist build/KeyLog.app/Contents/
codesign --force --sign "${SIGN_IDENTITY:--}" build/KeyLog.app
build/KeyLog.app/Contents/MacOS/KeyLog --selftest
echo "open $(pwd)/build/KeyLog.app"
