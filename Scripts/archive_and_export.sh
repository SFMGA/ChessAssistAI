#!/usr/bin/env bash
# Archives the app and exports a signed IPA.
#
# Local Mac (Xcode signed in to your Apple account, automatic signing):
#   TEAM_ID=ABCDE12345 Scripts/archive_and_export.sh
# CI / manual signing (profiles already installed):
#   TEAM_ID=... APP_PROFILE_NAME="..." EXTENSION_PROFILE_NAME="..." Scripts/archive_and_export.sh
# EXPORT_METHOD: development (default), ad-hoc, app-store-connect, enterprise.
# Requires Scripts/build_engines.sh and Scripts/fetch_nets.sh to have run first.
set -euo pipefail
cd "$(dirname "$0")/.."

: "${TEAM_ID:?Set TEAM_ID to your Apple Developer team ID}"
EXPORT_METHOD="${EXPORT_METHOD:-development}"
ARCHIVE="build/ChessAssistAI.xcarchive"
OUT_DIR="build/export"
APP_ID="com.example.chessassist.app"
EXT_ID="com.example.chessassist.app.BroadcastExtension"
mkdir -p build

[ -d Packages/EngineKit/Frameworks/ChessEngines.xcframework ] || { echo "Run Scripts/build_engines.sh first" >&2; exit 1; }
[ -f ChessAssistAI.xcodeproj/project.pbxproj ] || xcodegen generate

SIGNING_ARGS=(DEVELOPMENT_TEAM="$TEAM_ID")
if [ -n "${APP_PROFILE_NAME:-}" ]; then
  SIGNING_ARGS+=(CODE_SIGN_STYLE=Manual APP_PROFILE_NAME="$APP_PROFILE_NAME" EXTENSION_PROFILE_NAME="${EXTENSION_PROFILE_NAME:?}")
  case "$EXPORT_METHOD" in
    development|debugging) SIGNING_ARGS+=(CODE_SIGN_IDENTITY="Apple Development") ;;
    *) SIGNING_ARGS+=(CODE_SIGN_IDENTITY="Apple Distribution") ;;
  esac
  PROFILES="<key>provisioningProfiles</key><dict><key>$APP_ID</key><string>$APP_PROFILE_NAME</string><key>$EXT_ID</key><string>$EXTENSION_PROFILE_NAME</string></dict>"
  STYLE="manual"
else
  SIGNING_ARGS+=(-allowProvisioningUpdates)
  PROFILES=""
  STYLE="automatic"
fi

xcodebuild archive \
  -project ChessAssistAI.xcodeproj \
  -scheme ChessAssistAI \
  -configuration Release \
  -destination 'generic/platform=iOS' \
  -archivePath "$ARCHIVE" \
  "${SIGNING_ARGS[@]}"

cat > build/ExportOptions.plist <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>method</key><string>${EXPORT_METHOD}</string>
  <key>teamID</key><string>${TEAM_ID}</string>
  <key>signingStyle</key><string>${STYLE}</string>
  ${PROFILES}
</dict>
</plist>
PLIST

EXPORT_ARGS=()
[ "$STYLE" = "automatic" ] && EXPORT_ARGS+=(-allowProvisioningUpdates)
xcodebuild -exportArchive \
  -archivePath "$ARCHIVE" \
  -exportPath "$OUT_DIR" \
  -exportOptionsPlist build/ExportOptions.plist \
  ${EXPORT_ARGS[@]+"${EXPORT_ARGS[@]}"}

echo "IPA written to $OUT_DIR"
