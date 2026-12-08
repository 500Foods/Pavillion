#!/usr/bin/env bash
# Plasma on Wayland asks the window for its app id, then opens
# applications/<app id>.desktop and uses that file's Icon name.
# GTK is not given the Tauri identifier (com.500nodes.pavillion is not a
# valid GApplication id: the 500nodes element starts with a digit), so the
# app id is the executable's basename. A missing file becomes the generic
# Wayland icon. The PNG inside the ELF is the X11 window icon only.
set -euo pipefail
root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
data="${XDG_DATA_HOME:-$HOME/.local/share}"
apps="$data/applications"
icons="$root/src-tauri/icons"
mkdir -p "$apps"

install_mark() {
  local name="$1"
  local dest="$data/icons/hicolor"
  install -Dm0644 "$icons/32x32.png" "$dest/32x32/apps/${name}.png"
  install -Dm0644 "$icons/64x64.png" "$dest/64x64/apps/${name}.png"
  install -Dm0644 "$icons/128x128.png" "$dest/128x128/apps/${name}.png"
  install -Dm0644 "$icons/128x128@2x.png" "$dest/256x256/apps/${name}.png"
}

write_desktop() {
  local name="$1"
  local bin="$2"
  cat > "$apps/${name}.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Pavillion
Comment=Mail, calendars, and contacts
Exec=$bin
Icon=$name
Terminal=false
NoDisplay=true
StartupWMClass=$name
EOF
}

shopt -s nullglob
bins=("$root/dist/pavillion-mini" "$root/dist/pavillion")
wrote=0
for bin in "${bins[@]}"; do
  if [[ ! -x "$bin" ]]; then
    continue
  fi
  name=$(basename "$bin")
  install_mark "$name"
  write_desktop "$name" "$bin"
  wrote=1
done
shopt -u nullglob

if [[ "$wrote" -eq 0 ]]; then
  echo "linux-window-icon: no dist/pavillion or dist/pavillion-mini to register" >&2
  exit 1
fi

if command -v kbuildsycoca6 >/dev/null 2>&1; then
  kbuildsycoca6 --noincremental >/dev/null 2>&1 || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
  gtk-update-icon-cache -f -t "$data/icons/hicolor" >/dev/null 2>&1 || true
fi
