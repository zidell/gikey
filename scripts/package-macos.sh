#!/bin/bash
# Package only the isolated CI build. Never replace a developer's app.
set -euo pipefail
app=Gikey/gikey.app
dmg=gikey-macos-arm64.dmg
mkdir Gikey
cp -R build/gikey.app Gikey/
cp README.md LICENSE vendor/tomlplusplus.LICENSE Gikey/
cp resources/fonts/LICENSE Gikey/font-license.txt
lipo "$app/Contents/MacOS/gikey" -verify_arch arm64
if [[ "$SIGN_RELEASE" == true ]]; then
  identity=$(security find-identity -v -p codesigning |
    awk -v team="($TEAM_ID)" '/"Developer ID Application: / && index($0,team) {print $2}')
  [[ "$identity" =~ ^[A-Fa-f0-9]{40}$ ]] || { echo "Expected one matching Developer ID Application identity" >&2; exit 1; }
  macdeployqt "$app" -always-overwrite -no-strip "-sign-for-notarization=$identity"
  codesign -dv --verbose=2 "$app" 2>&1 | grep -Fx "TeamIdentifier=$TEAM_ID" >/dev/null
else
  macdeployqt "$app" -always-overwrite -no-strip
  codesign --force --deep --sign - "$app"
fi
codesign --verify --deep --strict "$app"
ln -s /Applications Gikey/Applications
hdiutil create -volname Gikey -srcfolder Gikey -format UDZO "$dmg"
if [[ "$SIGN_RELEASE" == true ]]; then
  codesign --sign "$identity" --timestamp "$dmg"
  codesign --verify "$dmg"
  xcrun notarytool submit "$dmg" --apple-id "$APPLE_ID" --password "$APPLE_PASSWORD" \
    --team-id "$TEAM_ID" --wait --timeout 30m --output-format json |
    jq -e '.status == "Accepted"' >/dev/null
  xcrun stapler staple "$dmg"
  xcrun stapler validate "$dmg"
  spctl --assess --type open --context context:primary-signature "$dmg"
  echo "Developer ID signed and notarized" > mac-signing.txt
else
  echo "ad-hoc signed, not notarized" > mac-signing.txt
fi
hdiutil verify "$dmg"
