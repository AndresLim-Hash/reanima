#!/bin/sh
# Builds the macOS installer (Reanima-1.0.pkg): the standard Installer window with welcome, licence,
# a choice of VST3 / CLAP / Audio Unit / the standalone app / REANIMA Link, an admin password prompt and a progress bar.
# Installs for every user of the Mac, where commercial plugins go:
#   /Library/Audio/Plug-Ins/VST3/Blackpanda/Reanima.vst3   and   /Library/Audio/Plug-Ins/Components/Reanima.component
# REANIMA Link (Max for Live) goes to /Library/Application Support/Blackpanda/Reanima/REANIMA Link, and its postinstall
# copies it to the logged-in user's Ableton User Library (Presets/MIDI Effects/Max MIDI Effect).
# The PDF manuals go to /Applications/Blackpanda/Reanima/Manual, where Finder shows them.
# Usage (from the repository root, after building):  sh mac_installer/build_pkg.sh <folder with Reanima.vst3 and Reanima.component> <output.pkg>
set -e
SRC="$1"; OUT="$2"; VER="1.0"
HERE="$(cd "$(dirname "$0")" && pwd)"
W="$(mktemp -d)"

L="$W/link/Library/Application Support/Blackpanda/Reanima/REANIMA Link"
M="$W/manual/Applications/Blackpanda/Reanima/Manual"
K="$W/master/Library/Application Support/Blackpanda/Reanima/MASTER LINK"
mkdir -p "$K" "$W/vst3/Library/Audio/Plug-Ins/VST3/Blackpanda" "$W/clap/Library/Audio/Plug-Ins/CLAP/Blackpanda" "$W/au/Library/Audio/Plug-Ins/Components" "$W/app/Applications/Blackpanda/Reanima" "$L" "$M" "$W/res"
cp -R "$SRC/Reanima.vst3" "$W/vst3/Library/Audio/Plug-Ins/VST3/Blackpanda/"
cp -R "$SRC/Reanima.clap" "$W/clap/Library/Audio/Plug-Ins/CLAP/Blackpanda/"
cp -R "$SRC/Reanima.component" "$W/au/Library/Audio/Plug-Ins/Components/"
cp -R "$SRC/Reanima.app" "$W/app/Applications/Blackpanda/Reanima/"      # the standalone app, beside the manuals (17-12-2026)
cp "link/REANIMA Link.amxd" link/LEEME.md "$L/"
cp -p "link/MASTER LINK.amxd" "$K/"      # the common device of the Blackpanda plugins (27-12-2026)
# its own date (link/fecha.txt), the same in every plugin: "only if newer" is then exact
touch -t "$(tr -d ' :\r\n-' < link/fecha.txt | sed 's/\(..\)$/.\1/')" "$K/MASTER LINK.amxd"
cp docs/manual/*.pdf "$M/"

# Without this, Installer "relocates" a bundle to wherever an older copy with the same ID lives instead of the folder above.
for k in vst3 clap au app; do
    pkgbuild --analyze --root "$W/$k" "$W/$k.plist"
    i=0
    # BundleIsVersionChecked NO: 1.0 (the first beta, 17-12-2026) must replace the 3.x test builds, whose numbers are higher.
    while plutil -replace $i.BundleIsRelocatable -bool NO "$W/$k.plist" 2>/dev/null; do
        plutil -replace $i.BundleIsVersionChecked -bool NO "$W/$k.plist"; i=$((i+1)); done
done

chmod +x "$HERE/scripts/postinstall" "$HERE/scripts_link/postinstall" "$HERE/scripts_master/postinstall"
pkgbuild --root "$W/vst3" --component-plist "$W/vst3.plist" --identifier com.blackpanda.reanima.vst3 --version "$VER" --install-location / "$W/ReanimaVST3.pkg"
pkgbuild --root "$W/clap" --component-plist "$W/clap.plist" --identifier com.blackpanda.reanima.clap --version "$VER" --install-location / "$W/ReanimaCLAP.pkg"
pkgbuild --root "$W/au" --component-plist "$W/au.plist" --identifier com.blackpanda.reanima.au --version "$VER" --install-location / --scripts "$HERE/scripts" "$W/ReanimaAU.pkg"
pkgbuild --root "$W/app" --component-plist "$W/app.plist" --identifier com.blackpanda.reanima.app --version "$VER" --install-location / "$W/ReanimaApp.pkg"
pkgbuild --root "$W/link" --identifier com.blackpanda.reanima.link --version "$VER" --install-location / --scripts "$HERE/scripts_link" "$W/ReanimaLink.pkg"
pkgbuild --root "$W/master" --identifier com.blackpanda.reanima.masterlink --version "$VER" --install-location / --scripts "$HERE/scripts_master" "$W/ReanimaMaster.pkg"
pkgbuild --root "$W/manual" --identifier com.blackpanda.reanima.manual --version "$VER" --install-location / "$W/ReanimaManual.pkg"

cp "$HERE/welcome.html" "$HERE/conclusion.html" "$W/res/"
cp LICENSE.md "$W/res/license.txt"
productbuild --distribution "$HERE/distribution.xml" --resources "$W/res" --package-path "$W" "$OUT"
rm -rf "$W"
echo "Instalador creado: $OUT"
