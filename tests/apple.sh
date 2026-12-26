#!/bin/bash
# Both native hosts must advertise the shared ZX document type.
set -euo pipefail
app=$1
if [[ -d "$app/Contents" ]]; then
    codesign --verify --deep --strict "$app"
    lipo "$app/Contents/MacOS/ZX Runner" -verify_arch arm64 x86_64
    test -s "$app/Contents/Resources/AppIcon.icns"
    plist="$app/Contents/Info.plist"
else
    lipo "$app/ZX Runner" -verify_arch arm64
    test -s "$app/Assets.car"
    plist="$app/Info.plist"
fi
plutil -extract CFBundleDocumentTypes.0.LSItemContentTypes.0 raw -o - "$plist" | grep -Fx org.ziranlang.zx
plutil -extract UTExportedTypeDeclarations.0.UTTypeIdentifier raw -o - "$plist" | grep -Fx org.ziranlang.zx
