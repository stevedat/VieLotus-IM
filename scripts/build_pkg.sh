#!/bin/bash
set -e

export COPYFILE_DISABLE=1

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$SCRIPT_DIR"

if [ -n "${1:-}" ]; then
    VERSION="${1#v}"
else
    PLIST_VERSION="$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' Sources/VieLotusIM/Info.plist 2>/dev/null || echo '2.1.4')"
    GIT_TAG="$(git describe --tags --abbrev=0 2>/dev/null || echo '')"
    GIT_TAG="${GIT_TAG#v}"
    VERSION="$(printf '%s\n%s\n' "$PLIST_VERSION" "$GIT_TAG" | sed '/^$/d' | sort -V | tail -n 1)"
fi

echo "=== Packaging VieLotusIM v${VERSION} ==="

# 1. Build universal VieLotusIM.app
./scripts/build_imk.sh "$VERSION"

APP=".build/dist/VieLotusIM.app"
RES="scripts/pkg-resources"
WORK=".build/pkg-work"
OUT=".build/dist/VieLotusIM.pkg"

rm -rf "$WORK"
mkdir -p "$WORK/payload" "$WORK/scripts"
/usr/bin/ditto "$APP" "$WORK/payload/VieLotusIM.app"

cp "$RES/preinstall" "$WORK/scripts/preinstall"
chmod +x "$WORK/scripts/preinstall"
cp "$RES/postinstall" "$WORK/scripts/postinstall"
chmod +x "$WORK/scripts/postinstall"

# Auto-detect Developer ID Installer identity from keychain if not set
if [ -z "$DEVELOPER_ID_INSTALLER" ]; then
    DEVELOPER_ID_INSTALLER="$(security find-identity -v -p basic 2>/dev/null | awk -F'"' '/"Developer ID Installer:/ { print $2; exit }')"
fi

# Clean any AppleDouble metadata files and normalize payload permissions
find "$WORK" -name "._*" -delete 2>/dev/null || true
chmod -R u+rwX,go+rX "$WORK/payload"

echo "→ Building PKG package (v${VERSION})"
pkgbuild --analyze --root "$WORK/payload" "$WORK/components.plist"
python3 -c '
import plistlib, sys
p = sys.argv[1]
with open(p, "rb") as f:
    data = plistlib.load(f)
for item in data:
    item["BundleIsRelocatable"] = False
with open(p, "wb") as f:
    plistlib.dump(data, f)
' "$WORK/components.plist"

pkgbuild --root "$WORK/payload" \
         --component-plist "$WORK/components.plist" \
         --install-location "/Library/Input Methods" \
         --scripts "$WORK/scripts" \
         --identifier "org.vielotus.inputmethod.VieLotusIM.pkg" \
         --version "$VERSION" \
         "$WORK/component.pkg"

echo "→ Synthesizing Installer Distribution to suppress logout requirement"
productbuild --synthesize --package "$WORK/component.pkg" "$WORK/distribution.xml"

# Inject Title, Welcome screen, and Conclusion screen into distribution.xml
python3 -c '
import re, sys
dist = sys.argv[1]
with open(dist, "r", encoding="utf-8") as f:
    c = f.read()
meta = """    <title>SenBoard (VieLotusIM)</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>"""
c = re.sub(r"(<installer-gui-script[^>]*>)", r"\1\n" + meta, c, count=1)
with open(dist, "w", encoding="utf-8") as f:
    f.write(c)
' "$WORK/distribution.xml"

if [ -n "$DEVELOPER_ID_INSTALLER" ]; then
    echo "=== Wrapping and Signing PKG with Apple Developer ID Installer ($DEVELOPER_ID_INSTALLER) ==="
    productbuild --distribution "$WORK/distribution.xml" \
                 --resources "$RES" \
                 --package-path "$WORK" \
                 --sign "$DEVELOPER_ID_INSTALLER" \
                 --timestamp \
                 "$OUT"
else
    echo "=== Building unsigned PKG (DEVELOPER_ID_INSTALLER not set) ==="
    productbuild --distribution "$WORK/distribution.xml" \
                 --resources "$RES" \
                 --package-path "$WORK" \
                 "$OUT"
fi

# Apply custom AppIcon to the PKG file in Finder
if [ -f "Sources/VieLotusIM/Resources/AppIcon.icns" ]; then
    swift -e '
    import AppKit
    let icon = NSImage(contentsOfFile: "Sources/VieLotusIM/Resources/AppIcon.icns")
    let out = CommandLine.arguments[1]
    _ = NSWorkspace.shared.setIcon(icon, forFile: out, options: [])
    ' "$OUT" >/dev/null 2>&1 || true
fi

# Optional Notarization step if requested
if [ "${NOTARIZE:-0}" = "1" ]; then
    bash "$SCRIPT_DIR/scripts/notarize_artifact.sh" "$OUT"
fi

echo "✅ Installer package ready at: $OUT (v${VERSION})"
