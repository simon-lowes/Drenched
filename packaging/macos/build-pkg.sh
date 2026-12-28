#!/bin/bash
# Builds the macOS installer for the friends beta: one .pkg that puts the VST3, Audio Unit
# and CLAP plug-ins in /Library/Audio/Plug-Ins and the standalone app in /Applications,
# each a component the installer's "Customise" button can leave out, plus the user guide.
#
# Every bundle comes with the recordings and pictures inside it (Contents/Resources/Content).
# They are taken out here and installed once for all of them, in /Library/Application
# Support/Drenched/Content, where each looks next (source/plugin/Content.h): four copies would
# make the download three times the size.
#
#   packaging/macos/build-pkg.sh <folder with Drenched.vst3, .component, .clap, .app> <version> <output.pkg>
#
# The package is not signed or notarised yet (that needs an Apple Developer ID), so the
# first open needs right-click > Open, or System Settings > Privacy & Security > Open Anyway.
set -euo pipefail

SRC=$1
VERSION=$2
OUT=$3
HERE=$(cd "$(dirname "$0")" && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

SHARED="$WORK/shared/Content"
mkdir -p "$WORK/shared"

# One component package: id, the bundle or folder, where it installs.
component()
{
    local id=$1 bundle=$2 dest=$3
    [ -e "$SRC/$bundle" ] || { echo "missing $SRC/$bundle" >&2; exit 1; }
    mkdir -p "$WORK/root-$id"
    cp -R "$SRC/$bundle" "$WORK/root-$id/"
    local own="$WORK/root-$id/$bundle/Contents/Resources/Content"
    if [ -d "$own" ]; then
        # The shared folder can only stand for this bundle's if they are the same.
        if [ -d "$SHARED" ]; then
            diff -r "$SHARED" "$own" || { echo "$bundle has other files inside than the bundle before it" >&2; exit 1; }
            rm -r "$own"
        else
            mv "$own" "$SHARED"
        fi
        # Its signature counts the files inside it.
        codesign --force --sign - "$WORK/root-$id/$bundle"
        codesign --verify --verbose "$WORK/root-$id/$bundle"
    elif [ -d "$SRC/$bundle/Contents" ]; then
        echo "$bundle has no recordings and pictures inside" >&2
        exit 1
    fi
    # Bundles must not be relocated to wherever an older copy happens to be.
    pkgbuild --analyze --root "$WORK/root-$id" "$WORK/$id.plist"
    plutil -replace 0.BundleIsRelocatable -bool NO "$WORK/$id.plist" 2>/dev/null || true
    # The installer merges a payload into what is already there, so a file an older build
    # had but this one doesn't would stay inside the bundle and break its signature. The
    # old copy goes first ($3 is the volume being installed to).
    mkdir -p "$WORK/scripts-$id"
    printf '#!/bin/sh\nrm -rf "${3%%/}%s/%s"\nexit 0\n' "$dest" "$bundle" > "$WORK/scripts-$id/preinstall"
    chmod +x "$WORK/scripts-$id/preinstall"
    pkgbuild --root "$WORK/root-$id" --component-plist "$WORK/$id.plist" \
             --scripts "$WORK/scripts-$id" \
             --identifier "com.drenched.drenched.$id" --version "$VERSION" \
             --install-location "$dest" "$WORK/$id.pkg"
}

component vst3 Drenched.vst3 /Library/Audio/Plug-Ins/VST3
component au Drenched.component /Library/Audio/Plug-Ins/Components
component clap Drenched.clap /Library/Audio/Plug-Ins/CLAP
component app Drenched.app /Applications

SRC="$WORK/shared"
component content Content "/Library/Application Support/Drenched"

# The user guide and the licences, where the conclusion page says they are: beside that
# folder, which is not theirs to clear away first.
mkdir -p "$WORK/root-docs"
cp "$HERE/../user-guide.html" "$WORK/root-docs/User guide.html"
cp "$HERE/../third-party-licences.txt" "$WORK/root-docs/Third-party licences.txt"
pkgbuild --root "$WORK/root-docs" --identifier "com.drenched.drenched.docs" --version "$VERSION" \
         --install-location "/Library/Application Support/Drenched" "$WORK/docs.pkg"

sed "s/@VERSION@/$VERSION/g" "$HERE/distribution.xml" > "$WORK/distribution.xml"
mkdir -p "$WORK/resources"
cp "$HERE/welcome.txt" "$HERE/conclusion.txt" "$HERE/../third-party-licences.txt" "$WORK/resources/"

productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK" \
             --resources "$WORK/resources" "$OUT"

# A quick look that every component made it in.
pkgutil --expand "$OUT" "$WORK/check"
for id in vst3 au clap app content docs; do
    [ -d "$WORK/check/$id.pkg" ] || { echo "the installer is missing $id" >&2; exit 1; }
done
echo "Built $OUT"
