#!/bin/sh
# Builds the macOS installer, Quickchop-<version>-macOS.pkg, from a Release
# build of Quickchop_VST3, Quickchop_AU and Quickchop_Standalone. It installs
# Quickchop.vst3 and Quickchop.component for all users in
# /Library/Audio/Plug-Ins, and Quickchop.app in /Applications. The installer's
# Customize button can leave any of them out.
#
#   installer/macos/build_pkg.sh [build directory] [output directory]
#
# The build directory defaults to build and the output directory to dist.
set -eu

here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
build=${1:-$root/build}
out=${2:-$root/dist}
artefacts=$build/Quickchop_artefacts/Release
version=$(sed -n 's/^project(Quickchop VERSION \([^ )]*\).*/\1/p' "$root/CMakeLists.txt")
[ -n "$version" ] || { echo "No project version found in CMakeLists.txt" >&2; exit 1; }

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir "$work/packages"

# component <id> <bundle> <install location>: a package that installs <bundle>.
component() {
  mkdir "$work/$1"
  bundle="$work/$1/$(basename "$2")"
  # Extended attributes (provenance, quarantine) would otherwise go into the
  # package as ._ files.
  ditto --noextattr --noqtn "$2" "$bundle"
  # The linker signs the standalone app without sealing its resources, which
  # macOS rejects, so every bundle gets a complete ad hoc signature.
  codesign --force --sign - "$bundle"
  codesign --verify --deep --strict "$bundle"
  # pkgbuild marks bundles relocatable by default: Installer would then update
  # a bundle with the same ID elsewhere on the disk (a build folder, or another
  # format, which shares the ID) instead of installing to the install location.
  pkgbuild --analyze --root "$work/$1" "$work/$1.plist" > /dev/null
  i=0
  while plutil -extract "$i" xml1 -o /dev/null "$work/$1.plist" 2> /dev/null; do
    plutil -replace "$i.BundleIsRelocatable" -bool NO "$work/$1.plist"
    i=$((i + 1))
  done
  pkgbuild --root "$work/$1" --component-plist "$work/$1.plist" \
    --identifier "com.blindproducers.quickchop.$1" --version "$version" \
    --install-location "$3" "$work/packages/Quickchop-$1.pkg"
}

component vst3 "$artefacts/VST3/Quickchop.vst3" /Library/Audio/Plug-Ins/VST3
component au "$artefacts/AU/Quickchop.component" /Library/Audio/Plug-Ins/Components
component app "$artefacts/Standalone/Quickchop.app" /Applications

mkdir -p "$out"
sed "s/@VERSION@/$version/g" "$here/distribution.xml" > "$work/distribution.xml"
productbuild --distribution "$work/distribution.xml" --package-path "$work/packages" \
  "$out/Quickchop-$version-macOS.pkg"
