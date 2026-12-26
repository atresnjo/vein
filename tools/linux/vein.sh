# The Linux half of bin/vein, which sources it for --linux and for `host`: docs/linux-build.md.
. tools/linux/env.sh
. tools/linux/build.sh

# The host as $kept/libveinhost.a (tools/linux/host.sh), when a source changed. Always as a job of its own.
linux_host_job() {
  exec 9> "$kept/turn"; perl -MFcntl=:flock -e 'open my $turn, ">&=9" or die; flock $turn, LOCK_EX' # builds of several apps make the same
  find host/linux gtk -name '*.blood' > "$kept/files.new"; put "$kept/files.new" "$kept/files" # one that is gone counts too
  if fresh "$kept/libveinhost.a" "$kept/files" $(cat "$kept/files") tools/linux/shared $(cat tools/linux/shared) host/shared/api.blood "$(command -v blood)" "$HOME/.blood/default" bin/vein tools/linux/host.sh; then return; fi
  touch "$kept/began"
  linux_host "$kept" "$arch" "$USES" 9>&- || return 1
  touch -r "$kept/began" "$kept/libveinhost.a"
}

# The types of files the app opens, as MIME types with their endings, a line each, from CFBundleDocumentTypes in its PLIST.
linux_files() { printf %s "$PLIST" | perl tools/linux/files.pl "$ID"; }

# What the host reads to know who the app is: lines `key=value` by the names Info.plist takes its values from.
linux_settings() {
  printf 'app=%s\nname=%s\nid=%s\nversion=%s\nbuild=%s\n' "$app" "$NAME" "$ID" "$VERSION" "$BUILD"
  printf 'width=%s\nheight=%s\nmin_width=%s\nmin_height=%s\nschemes=%s\n' "$WIDTH" "$HEIGHT" "$MIN_WIDTH" "$MIN_HEIGHT" "$SCHEMES"
  if [ -f "$out/languages" ]; then printf 'languages=%s\n' "$(paste -s -d ' ' "$out/languages")"; fi
  [ -z "${LINUX_PDF:-}" ] || printf 'pdf=%s\n' "$LINUX_PDF"
  printf 'files=%s\n' "$(linux_files | awk '{ for (i = 2; i <= NF; i++) printf "%s%s", n++ ? " " : "", $i }')"
}

# A folder with the program and, beside it, `app.conf` and `resources`: it runs from wherever it lies.
build_linux() {
  [ "$TOOLKIT" != ui ] || die "$app is for the Mac"
  linux_arch "$arch" || exit 1
  res="$bundle/resources"; exe="$bundle/$NAME"; lib="$out/libapp.a"; mkdir -p "$res"
  seen=""; uses "$app"
  texts
  kept="build/host-linux-$arch/blood$(printf %s "$USES" | tr -s ' ' '\n' | sort | sed '/./s/^/-/' | tr -d '\n')"; mkdir -p "$kept"
  linux_host_job & host_job=$!
  if [ ! -e "$lib" ] || ! fresh "$out/blood" $seen workspace.blood package.lock "$(command -v blood)" "$HOME/.blood/default" bin/vein tools/linux/vein.sh; then
    touch "$out/began"
    turn "$app" --emit staticlib --target "linux-$arch" --rt-prefix vein_app ${mode:---release} -o "$lib" >&2 || die "the app did not build"
    mv "$out/began" "$out/blood"
  fi
  wait $host_job || die "the host did not compile"
  if ! fresh "$exe" "$lib" "$kept/libveinhost.a" tools/linux/libs tools/linux/late.pl tools/linux/build.sh tools/linux/env.sh; then
    mkdir -p "$out/link/names" # link/names/$NAME.debug has the names of all functions, for crash reports
    linux_program "$out/link" "$out/link/names/$NAME" "$kept/libveinhost.a" "$lib" "$kept/ground.s" || die "the app did not link"
    mv "$out/link/names/$NAME" "$exe"
  fi
  linux_settings > "$out/app.new"; put "$out/app.new" "$bundle/app.conf"
  if [ -f "apps/$app/icon.png" ]; then cmp -s "apps/$app/icon.png" "$bundle/icon.png" || cp "apps/$app/icon.png" "$bundle/icon.png"; else rm -f "$bundle/icon.png"; fi
  folder fonts
  # The font formulas are set in, which a Linux seldom has: see host/android/draw/math.
  if grep -q "STIX Two Math" "$lib" 2>/dev/null; then mkdir -p "$res/fonts"; cmp -s host/android/draw/math/STIXTwoMath-Regular.otf "$res/fonts/STIXTwoMath-Regular.otf" || cp host/android/draw/math/STIXTwoMath-Regular.otf "$res/fonts/"; fi
  if [ ! -f "$out/locales.bin" ]; then rm -f "$res/locales.bin"; elif ! cmp -s "$out/locales.bin" "$res/locales.bin"; then cp "$out/locales.bin" "$res/locales.bin"; fi
  resources
  echo "$ROOT/$bundle"
}

# Where an app for `arch` runs: `$within CMD...` is here or in the box, and `$desk` before a program puts it on the desktop that nobody
# sees. VEIN_X11=1 takes X11 for Wayland there.
linux_place() {
  kind=--wayland; [ -z "${VEIN_X11:-}" ] || kind=--x11
  within=""; if [ "$(linux_here)" != "$arch" ] || ! command -v sway >/dev/null || ! command -v Xvfb >/dev/null; then within="tools/linux/box --$arch run"; fi
  desk="tools/linux/display $kind run"
}

# On a Linux with a screen, the app opens there. Elsewhere it opens in the box, and stays until Ctrl-C; tools/linux/act uses it.
run_linux() {
  build_linux >/dev/null
  if [ "$(linux_here)" = "$arch" ] && [ -n "${WAYLAND_DISPLAY:-}${DISPLAY:-}" ]; then exec "$bundle/$NAME"; fi
  linux_place
  echo "vein: $NAME opens on a desktop without a screen. Beside it: ${within:+$within }tools/linux/act $kind shot build/shot.png" >&2
  exec $within $desk "$bundle/$NAME"
}
script_linux() {
  build_linux >/dev/null; linux_place
  VEIN_SCRIPT=$script VEIN_HAND="tools/linux/act $kind" exec $within $desk "$bundle/$NAME"
}
# The tests, on Linux itself.
test_linux() {
  linux_place
  if [ -n "$app" ]; then set -- "$app"; else set -- vein base trunk apps/pulse; fi
  if [ -z "$within" ]; then blood test "$@"; else $within sh -c 'blood pkg fetch >/dev/null && exec blood test "$@"' test "$@"; fi
}
