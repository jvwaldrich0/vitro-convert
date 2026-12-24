#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the app and install it for the current user, or remove it.
# Nothing is written outside of the home directory. For the whole system, use cmake --install.
# usage: install.sh [--remove]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); build=$here/build
prefix=$HOME/.local; data=${XDG_DATA_HOME:-$prefix/share}; id=io.github.jvwaldrich0.VitroConvert
desktop=$data/applications/$id.desktop; icon=$data/icons/hicolor/scalable/apps/$id.svg; menus=$data/kio/servicemenus

refresh() { # the menu and the icons, where these tools exist
    { update-desktop-database -q "$data/applications" || true; kbuildsycoca6 || true; } > /dev/null 2>&1
    if [[ -f $data/icons/hicolor/icon-theme.cache ]]; then gtk-update-icon-cache -qtf "$data/icons/hicolor" 2> /dev/null || true; fi
}

case ${1:-} in
--remove)
    rm -f "$prefix/bin/vitro-convert" "$desktop" "$icon" "$menus/vitro-convert.desktop" "$menus/vitro-convert-documents.desktop"
    refresh
    echo "Removed. All that you converted is as it was; your choices are still in ${XDG_CONFIG_HOME:-$HOME/.config}/vitro-convert."
    exit ;;
"") ;;
*)
    echo "usage: install.sh [--remove]" >&2
    exit 2 ;;
esac

cmake -S "$here" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" > /dev/null
cmake --build "$build" -j"${JOBS:-$(nproc)}" --target vitro-convert > /dev/null
# install replaces the file instead of writing into it, so an open window goes on
install -Dm755 "$build/vitro-convert" "$prefix/bin/vitro-convert"
install -Dm644 "$build/$id.desktop" "$desktop"
install -Dm644 "$here/data/icon.svg" "$icon"
# the entry in Dolphin; it runs only those that are marked as programs. The one for documents only when they can be converted
install -Dm755 "$build/menu-files.desktop" "$menus/vitro-convert.desktop"
if command -v soffice > /dev/null || command -v pandoc > /dev/null; then
    install -Dm755 "$build/menu-documents.desktop" "$menus/vitro-convert-documents.desktop"
else
    rm -f "$menus/vitro-convert-documents.desktop"
    echo "To convert documents too, install LibreOffice or Pandoc, and run this again for the entry in Dolphin."
fi
refresh
echo "Installed. It is in the applications menu as Vitro Convert."
