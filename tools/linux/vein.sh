# The Linux half of bin/vein, which sources it for --linux and for `host`: docs/linux-build.md.
. tools/linux/env.sh
. tools/linux/build.sh

# The host as $kept/libveinhost.a (tools/linux/host.sh), when a source changed. Always as a job of its own.
linux_host_job() {
  exec 9> "$kept/turn"; perl -MFcntl=:flock -e 'open my $turn, ">&=9" or die; flock $turn, LOCK_EX' # builds of several apps make the same
  find host/linux gtk -name '*.blood' > "$kept/files.new"; put "$kept/files.new" "$kept/files" # one that is gone counts too
  if fresh "$kept/libveinhost.a" "$kept/files" $(cat "$kept/files") tools/linux/shared $(cat tools/linux/shared) win/held.blood host/shared/api.blood "$(command -v blood)" "$HOME/.blood/default" bin/vein tools/linux/host.sh; then return; fi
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
    linux_program "$out/link" "$out/link/names/$NAME" "$kept/libveinhost.a" "$lib" "$kept/ground.s" || die "the app did not link$(linux_libraries_old)"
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

# Said when a program does not link here: the libraries came from a box of another Containerfile, before one was added perhaps.
linux_libraries_old() {
  [ -n "$sysroot" ] && [ "$(cat "$sysroot/made-of" 2>/dev/null)" != "$({ cat tools/linux/Containerfile; echo "$BLOOD"; } | cksum | cut -d' ' -f1)" ] || return 0
  echo "; Linux' libraries here are not those of tools/linux/Containerfile: run tools/linux/box --$arch sysroot"
}

# Where an app for `arch` runs: `$within CMD...` is here or in the box, and `$desk` before a program puts it on the desktop that nobody
# sees. VEIN_X11=1 takes X11 for Wayland there. A Linux with a screen shows it on that, but for scripts and checks.
linux_place() {
  kind=--wayland; [ -z "${VEIN_X11:-}" ] || kind=--x11
  within=""; if [ "$(linux_here)" != "$arch" ] || ! command -v sway >/dev/null || ! command -v Xvfb >/dev/null; then within="tools/linux/box --$arch run"; fi
  desk="tools/linux/display $kind run"
  case $cmd in run | dev) if [ -z "$within" ] && [ -n "${WAYLAND_DISPLAY:-}${DISPLAY:-}" ]; then desk=""; fi ;; esac
}

# On a Linux with a screen, the app opens there. Elsewhere it opens in the box, and stays until Ctrl-C; tools/linux/act uses it.
run_linux() {
  build_linux >/dev/null; linux_place
  VEIN_RUN=1; export VEIN_RUN # beside one that is open, and not in its place
  [ -n "$desk" ] || exec "$bundle/$NAME"
  linux_unseen; linux_app
}
linux_unseen() { echo "vein: $NAME opens on a desktop without a screen. Beside it: ${within:+$within }tools/linux/act $kind shot build/shot.png" >&2; }
# For `vein dev`: the app beside this, as the process $pid, which ends with it and as it did.
open_linux() {
  rm -f "$out/live/app"
  VEIN_RUN=1 $within $desk sh -c '"$0" & echo $! > "$1/app.new"; mv "$1/app.new" "$1/app"; wait $!' "$bundle/$NAME" "$out/live" </dev/null & pid=$!
}
# It is asked to quit, as at the end of a session, so that it saves; one that does not answer is ended.
close_linux() {
  for _ in 1 2 3 4 5 6 7 8 9 10; do [ ! -f "$out/live/app" ] && kill -0 $pid 2>/dev/null || break; sleep 0.1; done
  if [ -f "$out/live/app" ]; then
    $within sh -c 'kill $1 2>/dev/null; for _ in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do kill -0 $1 2>/dev/null || exit 0; sleep 0.1; done; kill -9 $1' sh "$(cat "$out/live/app")" 2>/dev/null || true
  fi
  kill $pid 2>/dev/null || true; wait $pid 2>/dev/null || true
}
# Exits with 1 when the app ended before the last line of the script, too: host/linux/script.blood.
script_linux() {
  build_linux >/dev/null; linux_place
  VEIN_SCRIPT=$script VEIN_HAND="tools/linux/act $kind"; export VEIN_SCRIPT VEIN_HAND
  linux_app
}
# Runs the app in its place until it ends, and exits as it did. Docker answers 0 when it loses sight of what it runs, and leaves it
# running when it is stopped itself: so the app's end is written down in there, and whoever stops this stops the app.
linux_app() {
  at=$(mktemp -d "$out/run.XXXXXX")
  let_go() { [ ! -f "$at/pid" ] || $within kill "$(cat "$at/pid")" 2>/dev/null || true; rm -rf "$at"; }
  trap 'let_go; exit 130' INT TERM HUP
  $within $desk sh -c '"$0" & echo $! > "$1/pid"; wait $!; code=$?; echo $code > "$1/ended"; exit $code' "$bundle/$NAME" "$at" & wait $! || true
  code=$(cat "$at/ended" 2>/dev/null) || { let_go; die "lost sight of $NAME before it ended${within:+: the connection to the container broke}"; }
  rm -rf "$at"; exit "$code"
}
# The tests, on Linux itself.
test_linux() {
  linux_place
  if [ -n "$app" ]; then set -- "$app"; else set -- vein base trunk apps/pulse; fi
  if [ -z "$within" ]; then blood test "$@"; else $within sh -c 'blood pkg fetch >/dev/null && exec blood test "$@"' test "$@"; fi
}
