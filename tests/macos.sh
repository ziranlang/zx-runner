#!/bin/bash
# Check the installed bundle and the fresh build before archiving it.
set -euo pipefail
app=$1
codesign --verify --deep --strict "$app"
lipo "$app/Contents/MacOS/ZX Runner" -verify_arch arm64 x86_64
test -s "$app/Contents/Resources/AppIcon.icns"
plutil -extract CFBundleDocumentTypes.0.LSItemContentTypes.0 raw -o - "$app/Contents/Info.plist" | grep -Fx org.ziranlang.zx
