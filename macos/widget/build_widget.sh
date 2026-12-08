#!/usr/bin/env bash
set -e

# Usage: build_widget.sh [APP_BUNDLE_PATH]
# Default: build/HomeGui.app

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APP_BUNDLE="${1:-$SCRIPT_DIR/../../build/HomeGui.app}"

TARGET_APPEX="$APP_BUNDLE/Contents/PlugIns/HomeGuiWidget.appex"
FRAMEWORKS_DIR="$APP_BUNDLE/Contents/Frameworks"

echo "==> Building macOS Widget Extension to $TARGET_APPEX..."

mkdir -p "$TARGET_APPEX/Contents/MacOS"
mkdir -p "$TARGET_APPEX/Contents/Resources"
mkdir -p "$FRAMEWORKS_DIR"

SDK_PATH="$(xcrun --show-sdk-path --sdk macosx 2>/dev/null || echo "/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk")"
ARCH="$(uname -m)"

SWIFT_SOURCES=(
    "$SCRIPT_DIR/HomeGuiWidgetData.swift"
    "$SCRIPT_DIR/ToggleSwitchIntent.swift"
    "$SCRIPT_DIR/HomeGuiWidgetViews.swift"
    "$SCRIPT_DIR/HomeGuiWidget.swift"
)

echo "==> Compiling Swift widget extension (target: ${ARCH}-apple-macos14.0)..."
swiftc -parse-as-library \
    -target "${ARCH}-apple-macos14.0" \
    -sdk "$SDK_PATH" \
    -module-name HomeGuiWidgetExtension \
    -O \
    -framework WidgetKit \
    -framework SwiftUI \
    -framework AppIntents \
    -framework AppKit \
    -framework Foundation \
    -Xlinker -e -Xlinker _NSExtensionMain \
    -Xlinker -rpath -Xlinker /usr/lib/swift \
    -Xlinker -rpath -Xlinker @executable_path/../Frameworks \
    -Xlinker -rpath -Xlinker @executable_path/../../../../Frameworks \
    "${SWIFT_SOURCES[@]}" \
    -o "$TARGET_APPEX/Contents/MacOS/HomeGuiWidget"

cp "$SCRIPT_DIR/HomeGuiWidget-Info.plist" "$TARGET_APPEX/Contents/Info.plist"

echo "==> Compiling WidgetReloader dynamic library..."
swiftc -parse-as-library \
    -target "${ARCH}-apple-macos14.0" \
    -sdk "$SDK_PATH" \
    -O \
    -framework WidgetKit \
    -framework Foundation \
    -emit-library \
    "$SCRIPT_DIR/WidgetReloader.swift" \
    -o "$FRAMEWORKS_DIR/libwidget_reloader.dylib"

# Codesign in strict inside-out order:
# 1. Frameworks/dylibs
# 2. Widget appex with sandbox & app-groups entitlements
# 3. Main app bundle with sandbox & matching app-groups entitlements
codesign --force --sign - --timestamp=none "$FRAMEWORKS_DIR/libwidget_reloader.dylib" 2>/dev/null || true
codesign --force --sign - --timestamp=none --entitlements "$SCRIPT_DIR/HomeGuiWidget.entitlements" "$TARGET_APPEX"
codesign --force --sign - --timestamp=none --entitlements "$SCRIPT_DIR/../HomeGui.entitlements" "$APP_BUNDLE"

echo "==> Widget extension and reloader built successfully."
