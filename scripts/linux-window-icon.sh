#!/usr/bin/env bash
# Plasma on Wayland takes the taskbar icon from a desktop file whose name is
# the app id. The PNG embedded in the binary is the X11 window icon.
set -euo pipefail
root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
apps="${XDG_DATA_HOME:-$HOME/.local/share/applications}"
mkdir -p "$apps"
icon="$root/src-tauri/icons/128x128.png"
bin="$root/dist/pavillion-mini"
if [[ ! -x "$bin" ]]; then
  bin="$root/dist/pavillion"
fi
cat > "$apps/com.500nodes.pavillion.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Pavillion
Comment=Mail, calendars, and contacts
Exec=$bin
Icon=$icon
Terminal=false
NoDisplay=true
StartupWMClass=com.500nodes.pavillion
EOF
if command -v kbuildsycoca6 >/dev/null 2>&1; then
  kbuildsycoca6 --noincremental >/dev/null 2>&1 || true
fi
