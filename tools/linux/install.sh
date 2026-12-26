#!/bin/sh
# Installs this app for you alone, without a password: ./install
# Takes it away again: ./install --remove. What the app saved stays.
set -eu
here=$(cd "$(dirname "$0")" && pwd -P); id='@ID@' package='@PACKAGE@'
share=${XDG_DATA_HOME:-$HOME/.local/share}; to="$share/$package-app"; bin="$HOME/.local/bin"; name=$(cat "$here/name")
told() {
  update-desktop-database -q "$share/applications" 2>/dev/null || true
  [ ! -d "$share/mime/packages" ] || update-mime-database "$share/mime" 2>/dev/null || true
  gtk4-update-icon-cache -q -t -f "$share/icons/hicolor" 2>/dev/null || gtk-update-icon-cache -q -t -f "$share/icons/hicolor" 2>/dev/null || true
}
remove() {
  rm -rf "$to"; rm -f "$share/applications/$id.desktop" "$share/metainfo/$id.metainfo.xml" "$share/mime/packages/$id.xml" "$share"/icons/hicolor/*/apps/"$id.png"
  if [ -L "$bin/$package" ] && [ "$(readlink "$bin/$package")" = "$to/$name" ]; then rm "$bin/$package"; fi
}
case ${1:-} in
  "") ;;
  --remove) remove; told; echo "$name is gone."; exit 0 ;;
  *) sed -n '2,3s/^# //p' "$0"; exit 2 ;;
esac
# GTK 4.14 or newer is all it needs of the system.
lib=$(ldconfig -p 2>/dev/null | sed -n 's/.*libgtk-4\.so\.1.*=> //p' | head -1)
[ -n "$lib" ] || lib=$(ls /usr/lib*/libgtk-4.so.1 /usr/lib/*/libgtk-4.so.1 2>/dev/null | head -1 || true)
[ -n "$lib" ] || { echo "$name needs GTK 4, in the version 4.14 or a newer one. Your system's package for it is called gtk4, libgtk-4-1 or gtk4-libs." >&2; exit 1; }
said=$(ldd "$here/app/$name" 2>&1) || { echo "$name does not run on this computer: $said" >&2; exit 1; }
case $said in *"not found"*) echo "$name does not run on this system, which lacks or is older than:" >&2; echo "$said" | grep 'not found' >&2; exit 1 ;; esac
remove
mkdir -p "$share" "$bin"; cp -R "$here/app" "$to"; cp -R "$here/licenses" "$to/licenses"
(cd "$here/share" && find . -type f) | while IFS= read -r f; do
  mkdir -p "$(dirname "$share/$f")"
  case $f in *.desktop) awk -v at="$to/$name" '{ i = index($0, "@PROGRAM@"); if (i) $0 = substr($0, 1, i - 1) at substr($0, i + 9); print }' "$here/share/$f" > "$share/$f" ;; *) cp "$here/share/$f" "$share/$f" ;; esac
done
ln -sf "$to/$name" "$bin/$package"
told
echo "$name is installed; it is in your menus, and in a terminal it is $package."
