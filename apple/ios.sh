#!/bin/bash
# Keep the unsigned CI build and provisioned device install on the same target.
set -euo pipefail
mode=${1:?expected build or install}
output=${IOS_BUILD_DIR:-$PWD/build/ios}
case "$mode" in
    build)
        destination='generic/platform=iOS'
        signing=(CODE_SIGNING_ALLOWED=NO)
        ;;
    install)
        : "${IOS_DEVICE:?Set IOS_DEVICE to the paired device UDID}"
        : "${IOS_TEAM:?Set IOS_TEAM to your Xcode development team ID}"
        destination="platform=iOS,id=$IOS_DEVICE"
        signing=(-allowProvisioningUpdates CODE_SIGN_STYLE=Automatic "DEVELOPMENT_TEAM=$IOS_TEAM")
        if [[ -n ${IOS_BUNDLE_ID:-} ]]; then
            signing+=("PRODUCT_BUNDLE_IDENTIFIER=$IOS_BUNDLE_ID")
        fi
        ;;
    *) echo 'Expected build or install' >&2; exit 2 ;;
esac
xcodebuild -project Runner.xcodeproj -scheme Runner-iOS -configuration Release \
    -destination "$destination" -derivedDataPath "$output" "${signing[@]}" build
app="$output/Build/Products/Release-iphoneos/ZX Runner.app"
bash tests/apple.sh "$app"
if [[ $mode == install ]]; then
    codesign --verify --deep --strict "$app"
    xcrun devicectl device install app --device "$IOS_DEVICE" "$app"
    identity=$(plutil -extract CFBundleIdentifier raw -o - "$app/Info.plist")
    xcrun devicectl device info apps --device "$IOS_DEVICE" | awk -v id="$identity" '
        { for (i = 1; i <= NF; i++) if ($i == id) { print; found = 1 } }
        END { exit !found }'
fi
