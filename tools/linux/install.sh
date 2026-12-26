#!/bin/sh
# Installs this app for you alone, without a password: ./install
# Takes it away again: ./install --remove. What the app saved stays.
# Each version is a folder of its own, and `current` leads to the one that is started (host/linux/update/home.blood), so that this may
# break off at any place and leave an app that works. The app's updater asks for `--entries`, the menus and the terminal's command.
set -eu
here=$(cd "$(dirname "$0")" && pwd -P); id='@ID@' package='@PACKAGE@' version='@VERSION@'
share=${XDG_DATA_HOME:-$HOME/.local/share}; to="$share/$package-app"; bin="$HOME/.local/bin"; name=$(cat "$here/name")
told() {
  update-desktop-database -q "$share/applications" 2>/dev/null || true
  [ ! -d "$share/mime/packages" ] || update-mime-database "$share/mime" 2>/dev/null || true
  gtk4-update-icon-cache -q -t -f "$share/icons/hicolor" 2>/dev/null || gtk-update-icon-cache -q -t -f "$share/icons/hicolor" 2>/dev/null || true
}
# What of this app the menus have.
listed() { for f in applications/"$id.desktop" metainfo/"$id.metainfo.xml" mime/packages/"$id.xml" icons/hicolor/*/apps/"$id.png"; do [ ! -e "$f" ] || printf '%s\n' "$f"; done; }
entries() {
  mkdir -p "$share" "$bin"; program="$to/current/app/$name"
  (cd "$here/share" && find . -type f) | sed 's|^\./||' | while IFS= read -r f; do
    mkdir -p "$(dirname "$share/$f")"; new="$share/$f.new-$$"
    case $f in *.desktop) awk -v at="$program" '{ i = index($0, "@PROGRAM@"); if (i) $0 = substr($0, 1, i - 1) at substr($0, i + 9); print }' "$here/share/$f" > "$new" ;; *) cp "$here/share/$f" "$new" ;; esac
    mv -f "$new" "$share/$f"
  done
  # What an older version had, and this one has not.
  (cd "$share" && listed) | while IFS= read -r f; do [ -e "$here/share/$f" ] || rm -f "$share/$f"; done
  ln -sfn "$program" "$bin/$package"
  # For every version of it, those to come too.
  if [ -f "$here/apparmor/$id" ]; then sed "s|@PROGRAMS@|$to/*/app/$name|" "$here/apparmor/$id" > "$here/apparmor/$id.new" && mv "$here/apparmor/$id.new" "$here/apparmor/$id"; fi
  told
  basename "$here" > "$to/entries"
}
case ${1:-} in
  "") ;;
  --entries) entries; exit 0 ;;
  --remove)
    (cd "$share" && listed) | while IFS= read -r f; do rm -f "$share/$f"; done
    case $(readlink "$bin/$package" 2>/dev/null) in "$to"/*) rm "$bin/$package" ;; esac
    rm -rf "$to"; told; echo "$name is gone."; exit 0 ;;
  *) sed -n '2,3s/^# //p' "$0"; exit 2 ;;
esac
case $here in "$to"/*) echo "$name is installed already. ./install --remove takes it away." >&2; exit 1 ;; esac
# GTK 4.14 or newer is all it needs of the system.
lib=$(ldconfig -p 2>/dev/null | sed -n 's/.*libgtk-4\.so\.1.*=> //p' | head -1)
[ -n "$lib" ] || lib=$(ls /usr/lib*/libgtk-4.so.1 /usr/lib/*/libgtk-4.so.1 2>/dev/null | head -1 || true)
[ -n "$lib" ] || { echo "$name needs GTK 4, in the version 4.14 or a newer one. Your system's package for it is called gtk4, libgtk-4-1 or gtk4-libs." >&2; exit 1; }
said=$(ldd "$here/app/$name" 2>&1) || { echo "$name does not run on this computer: $said" >&2; exit 1; }
case $said in *"not found"*) echo "$name does not run on this system, which lacks or is older than:" >&2; echo "$said" | grep 'not found' >&2; exit 1 ;; esac
mkdir -p "$to"; own=$version n=1; while [ -e "$to/$own" ] || [ -L "$to/$own" ]; do n=$((n + 1)); own="$version-$n"; done
new="$to/.new-$$"; rm -rf "$new"; cp -R "$here" "$new"; chmod -R u+w "$new"; sync -f "$new" 2>/dev/null || sync
mv "$new" "$to/$own"; ln -s "$own" "$to/.current-$$"; mv -fT "$to/.current-$$" "$to/current"
rm -f "$to/next" "$to/trial" "$to/refused"; sync -f "$to" 2>/dev/null || sync
"$to/$own/install" --entries
echo "$name is installed; it is in your menus, and in a terminal it is $package."
# What a person alone cannot install, and the app does without: docs/linux-build.md.
if [ -f "$here/polkit/$id.policy" ] && [ ! -e "/usr/share/polkit-1/actions/$id.policy" ]; then
  echo "It can ask for your password, to be sure that it is you, once an administrator allows it:"
  echo "  sudo install -m 644 '$to/current/polkit/$id.policy' /usr/share/polkit-1/actions/"
fi
if [ -f "$here/apparmor/$id" ] && [ ! -e "/etc/apparmor.d/$id" ] && [ "$(cat /proc/sys/kernel/apparmor_restrict_unprivileged_userns 2>/dev/null)" = 1 ]; then
  echo "This system lets it show web pages once an administrator allows it, with a profile for AppArmor:"
  echo "  sudo install -m 644 '$to/current/apparmor/$id' /etc/apparmor.d/ && sudo apparmor_parser -r '/etc/apparmor.d/$id'"
fi
