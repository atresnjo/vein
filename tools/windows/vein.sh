# The Windows half of bin/vein, which sources it for --windows.
. tools/windows/env.sh

# A line of the resource script: a text in it, with its quotes doubled.
rc() { printf %s "$1" | sed 's/\\/\\\\/g; s/"/""/g'; }

# FROM TO: icon.png as an .ico with the sizes Windows shows: bitmaps, and a PNG for the large one.
windows_icon() {
  if fresh "$2" "$1" tools/windows/vein.sh; then return; fi
  set=""
  for s in 16 20 24 32 40 48 64; do sips -z $s $s -s format bmp "$1" --out "$out/$s.bmp" >/dev/null; set="$set $out/$s.bmp"; done
  sips -z 256 256 -s format png "$1" --out "$out/256.png" >/dev/null; set="$set $out/256.png"
  perl -e '
    my ($to, @from) = @ARGV; my ($table, $all) = ("", "");
    for my $f (@from) {
      open my $in, "<:raw", $f or die "$f: $!"; local $/; my $d = <$in>; my $side = $f =~ /(\d+)\.\w+$/ && $1;
      if ($f =~ /bmp$/) {
        my ($at, $w, $h, $bits) = (unpack("x10V", $d), unpack("x18l<l<", $d), unpack("x28v", $d));
        $w == $side && abs($h) == $side && ($bits == 32 || $bits == 24) or die "$f is not as expected";
        my $row = int(($w * $bits + 31) / 32) * 4; my @rows = unpack("(a$row)$side", substr($d, $at));
        @rows = reverse @rows if $h < 0; # icons begin at the bottom
        if ($bits == 24) { $_ = substr($_, 0, 3 * $w) =~ s/(...)/$1\xff/gsr for @rows }
        $d = pack("VVVvvVVVVVV", 40, $w, 2 * $side, 1, 32, 0, 0, 0, 0, 0, 0) . join("", @rows) . "\0" x (int(($w + 31) / 32) * 4 * $side);
      }
      $table .= pack("CCCCvvVV", $side % 256, $side % 256, 0, 0, 1, 32, length $d, 6 + 16 * @from + length $all); $all .= $d;
    }
    open my $o, ">:raw", $to or die "$to: $!"; print $o pack("vvv", 0, 1, scalar @from), $table, $all; close $o or die' "$2.new" $set || die "no icon could be made of $1"
  rm $set; mv "$2.new" "$2"
}

# The types of files the app opens, by extension or by Apple's name, from CFBundleDocumentTypes in its PLIST.
windows_files() {
  case $PLIST in *CFBundleDocumentTypes*) ;; *) return 0 ;; esac
  printf '<?xml version="1.0" encoding="UTF-8"?><plist version="1.0"><dict>%s</dict></plist>' "$PLIST" |
    plutil -extract CFBundleDocumentTypes json -o - - | perl -MJSON::PP -0777 -ne '
      print join " ", map { my $t = $_; grep { /^[\w.+-]+$/ } $t->{CFBundleTypeExtensions} ? @{$t->{CFBundleTypeExtensions}} : @{$t->{LSItemContentTypes} || []} } @{decode_json $_}'
}

# Icon, manifest, version and the app's settings, as the resources of the .exe. The host reads the settings with
# FindResourceW(nullptr, L"VEIN", RT_RCDATA): UTF-8 lines `key=value`, by the names Info.plist takes its values from.
windows_resources() {
  icon=""
  if [ -f "apps/$app/icon.png" ]; then windows_icon "apps/$app/icon.png" "$out/app.ico"; icon='1 ICON "app.ico"'; fi
  {
    printf 'app=%s\nname=%s\nid=%s\nversion=%s\nbuild=%s\n' "$app" "$NAME" "$ID" "$VERSION" "$BUILD"
    printf 'width=%s\nheight=%s\nmin_width=%s\nmin_height=%s\nschemes=%s\n' "$WIDTH" "$HEIGHT" "$MIN_WIDTH" "$MIN_HEIGHT" "$SCHEMES"
    if [ -f "$out/languages" ]; then printf 'languages=%s\n' "$(paste -s -d ' ' "$out/languages")"; fi
    printf 'files=%s\n' "$(windows_files)"
  } > "$out/settings.new"; put "$out/settings.new" "$out/settings"
  numbers=$(echo "${VERSION%%[!0-9.]*}" | awk -F. -v build="${BUILD%%[!0-9]*}" '{ printf "%d,%d,%d,%d", $1, $2, $3, build }')
  cat > "$out/app.rc.new" <<R
#pragma code_page(65001)
$icon
1 24 "app.manifest"
VEIN RCDATA "settings"
1 VERSIONINFO FILEVERSION $numbers PRODUCTVERSION $numbers FILEOS 0x40004 FILETYPE 1
{
  BLOCK "StringFileInfo"
  {
    BLOCK "040904b0"
    {
      VALUE "FileDescription", "$(rc "$NAME")"
      VALUE "ProductName", "$(rc "$NAME")"
      VALUE "InternalName", "$(rc "$app")"
      VALUE "OriginalFilename", "$(rc "$NAME").exe"
      VALUE "FileVersion", "$(rc "$VERSION") ($(rc "$BUILD"))"
      VALUE "ProductVersion", "$(rc "$VERSION")"
    }
  }
  BLOCK "VarFileInfo" { VALUE "Translation", 0x409, 1200 }
}
R
  put "$out/app.rc.new" "$out/app.rc"; cp tools/windows/app.manifest "$out/app.manifest.new"; put "$out/app.manifest.new" "$out/app.manifest"
  if fresh "$out/app.res" "$out/app.rc" "$out/app.manifest" "$out/settings" ${icon:+"$out/app.ico"}; then return; fi
  (cd "$out" && "$rcc" /nologo /fo app.res app.rc) || die "the app's resources did not compile"
}

# DIR ROOT FLAGS FILE...: C++ as objects in DIR, their names in DIR/list. Files that do not exist are skipped.
compile() {
  dir=$1; from=$2; how=$3; shift 3
  mkdir -p "$dir"; : > "$dir/list.$$"; : > "$dir/stale.$$"
  newest=$(ls -t bin/vein tools/windows/env.sh tools/windows/vein.sh $(find host/win "$from/native/win" -name "*.h" 2>/dev/null) | head -1) # only what is there: ls may order the rest wrongly beside a missing one
  for f in "$@"; do
    [ -f "$f" ] || continue
    o="$dir/$(echo "${f#"$from"/}" | tr / -).o"
    echo "$o" >> "$dir/list.$$"
    if [ ! -f "$o" ] || [ "$f" -nt "$o" ] || [ "$newest" -nt "$o" ]; then printf '%s\0%s\0' "$f" "$o" >> "$dir/stale.$$"; fi
  done
  # Written beside its place and moved there, so two builds at once cannot spoil each other's objects.
  # An empty list is asked for first: Linux's xargs runs its command once with nothing.
  [ ! -s "$dir/stale.$$" ] || cxx="$cxx" how="$how" xargs -0 -n 2 -P "${VEIN_JOBS:-8}" sh -c '"$cxx" $how -c "$1" -o "$2.$$" && mv "$2.$$" "$2"' vein < "$dir/stale.$$" || die "the host did not compile"
  rm "$dir/stale.$$"; put "$dir/list.$$" "$dir/list"
}

windows_tools() {
  windows_arch "$arch" && linker=$(windows_llvm lld-link) && rcc=$(windows_llvm llvm-rc) && cxx=$(windows_llvm clang++) && nm=$(windows_llvm llvm-nm) || exit 1
}

# The app's Blood as objects, when a source or the compiler changed.
windows_code() {
  if fresh "$out/blood" $seen workspace.blood package.lock "$(command -v blood)" "$HOME/.blood/default" bin/vein tools/windows/env.sh tools/windows/shared.pl && [ -f "$out/obj/list" ]; then return; fi
  touch "$out/began"
  turn "$app" --emit cdylib --emit-ir --target "$wtriple" $mode -o "$out/ir" >&2 || return 1
  windows_blood "$out/ir" "$out/obj" ${mode:+shared} || { echo "vein: Blood's code did not compile for Windows" >&2; return 1; }
  mv "$out/began" "$out/blood"
}

# The host's Blood as objects, named in $kept/obj/list, when a source changed. It has a runtime of its own beside the app's,
# as on the other systems. Always as a job of its own.
windows_host() {
  exec 9> "$kept/turn"; perl -MFcntl=:flock -e 'open my $turn, ">&=9" or die; flock $turn, LOCK_EX' # builds of several apps make the same
  find host/win win -name '*.blood' > "$kept/files.new"; put "$kept/files.new" "$kept/files" # one that is gone counts too
  if fresh "$kept/blood" host/package.blood "$kept/files" $(cat "$kept/files") "$(command -v blood)" "$HOME/.blood/default" bin/vein tools/windows/env.sh tools/windows/host.pl && [ -f "$kept/obj/list" ]; then return; fi
  touch "$kept/began"
  stage "$kept" win "$USES"
  host_code "$kept" --emit cdylib --emit-ir --target "$wtriple" -o ir 9>&- || return 1
  windows_blood "$kept/ir" "$kept/obj" host "$whole" 9>&- || return 1
  mv "$kept/began" "$kept/blood"
}

# For `vein dev`: what a .dll with new code takes from the program, Blood's runtime and the C functions Blood calls.
windows_exports() {
  {
    "$nm" --defined-only --extern-only --format=posix "$(cat "$out/obj/rt")" $(cat "$objs/list" "$out/use/list" "$kept/obj/list") | awk '$1 ~ /^_*blood/ || $1 ~ /^vein_/ { print $1 }'
    [ ! -s "$out/native/list" ] || "$nm" --defined-only --extern-only --format=posix $(cat "$out/native/list") | awk '$2 == "T" && $1 ~ /^[A-Za-z][A-Za-z_0-9]*$/ { print $1 }'
  } 2>/dev/null | LC_ALL=C sort -u | sed 's|.*|/export:&|'
}

# IMAGE: the app's Blood as it is now, as a .dll for the program that `vein dev` started.
reload_windows() {
  windows_code || return 1
  { grep -vxF -f "$out/obj/rt" "$out/obj/list"; cat "$out/obj/own"; } > "$out/link.dll"
  "$linker" $windows_link /dll "/out:$1" "/implib:$out/reload.lib" "@$out/link.dll" "$out/app.lib" $windows_libs || return 1
}

# The font formulas are drawn in: macOS and iOS have it, Windows does not. Apps whose code sets formulas get this Mac's, whose
# measures are in base/math_font.blood. Its license, the SIL Open Font License, stands in the file.
math_font() {
  font=/System/Library/Fonts/Supplemental/STIXTwoMath.otf; to="$res/fonts/${font##*/}"
  if ! grep -qs "STIX Two Math" "$out"/ir/*.ll; then [ -f "apps/$app/fonts/${font##*/}" ] || rm -f "$to"; return; fi
  if [ -f "apps/$app/fonts/${font##*/}" ]; then return; fi
  [ -f "$font" ] || { echo "vein: this Mac has no STIX Two Math, so formulas on Windows lack their large signs" >&2; return; }
  mkdir -p "$res/fonts"; cmp -s "$font" "$to" || cp "$font" "$to"
}

build_windows() {
  [ "$TOOLKIT" != ui ] || die "$app is for the Mac"
  windows_tools
  res="$bundle/resources"; exe="$bundle/$NAME.exe"; mkdir -p "$res"

  seen=""; uses "$app"
  texts
  objs="build/host-windows-$arch"
  # `vein dev` is a part of the host that --dev names: host/win/core/use/dev.blood and dev_*.blood.
  [ -z "$mode" ] || USES="$USES dev"
  kept="$objs/blood$(printf %s "$USES" | tr -s ' ' '\n' | sort | sed '/./s/^/-/' | tr -d '\n')"; mkdir -p "$kept"
  # Blood gives the compiler a small function only where it is called, not where one that went in there calls it: `n.kind()`
  # would be calls to read one word. So the linker puts the host's files together, but only functions this small (10), or the
  # program grows by a sixth, and all keep their names, or a crash report would name another. Not for `vein dev`, which links often.
  whole=""; [ -n "$mode" ] || whole=-flto=thin
  windows_host & host_job=$!
  windows_code || exit 1

  # As on the other systems: the host's files, the parts an app names in USES, and the app's own in native/win.
  # The names and lines for the .pdb change nothing in the program.
  flags="$windows_flags -std=c++20 -O2 -gcodeview -gline-tables-only -fdebug-compilation-dir=. -Wall -Ihost -Ihost/win"
  compile "$objs" host "$flags" host/win/*.cpp host/win/*/*.cpp
  parts=""; for u in $USES; do parts="$parts host/win/*/use/$u.cpp host/win/*/use/${u}_*.cpp"; done
  compile "$out/use" host "$flags" $parts
  compile "$out/native" "apps/$app" "$flags" "apps/$app"/native/win/*.cpp
  wait $host_job || die "the host's Blood did not compile"
  lists="$objs/list $out/use/list $out/native/list $kept/obj/list"
  all=$(cat $lists)

  windows_resources
  if ! fresh "$exe" "$out/obj/list" $lists $all "$out/app.res" bin/vein tools/windows win/api/libs; then
    # The symbols lie beside the app, not in it: $NAME.pdb names the places in a crash report.
    cat $lists "$out/obj/list" > "$out/link"
    # A .dll that takes something from the program looks for it by this name.
    mkdir -p "$out/linked"; new="$out/linked/$NAME.exe"
    if [ -n "$mode" ]; then windows_exports >> "$out/link"; fi
    # 4217: with --dev the program, too, asks for the runtime's variables as if they were another's.
    "$linker" $windows_link /ignore:4217 ${whole:+/opt:lldlto=3 /mllvm:-import-instr-limit=10 /mllvm:-enable-lto-internalization=false /opt:lldltojobs=${VEIN_JOBS:-8} "/lldltocache:$kept/link"} /subsystem:windows /debug "/pdb:$out/$NAME.pdb" "/pdbaltpath:%_PDB%" "/out:$new" "/implib:$out/app.lib" "@$out/link" "$out/app.res" $windows_libs $(cat win/api/libs 2>/dev/null) || die "the app did not link"
    mv "$new" "$exe"
  fi
  folder fonts
  math_font
  if [ ! -f "$out/locales.bin" ]; then rm -f "$res/locales.bin"; elif ! cmp -s "$out/locales.bin" "$res/locales.bin"; then cp "$out/locales.bin" "$res/locales.bin"; fi
  resources
  # Where a copy of it on Windows finds this Mac.
  if [ -n "$mode" ]; then perl tools/windows/dev.pl file "$out/dev.key" "$bundle"; fi
  echo "$ROOT/$bundle"
}

#### vein package

# FILE: signs a program for others, with what the one who builds has set; docs/windows-build.md tells how. Without that it is
# left as it is.
windows_sign() {
  if [ -n "$WINDOWS_SIGN" ]; then
    # A command of theirs, for a certificate in a cloud or on a token.
    $WINDOWS_SIGN "$1" >&2 || die "WINDOWS_SIGN did not sign $1"
  elif [ -n "$WINDOWS_CERT" ]; then
    case $WINDOWS_CERT in /*) cert=$WINDOWS_CERT ;; *) cert="apps/$app/$WINDOWS_CERT" ;; esac
    [ -f "$cert" ] || die "no certificate at $cert"
    command -v osslsigncode >/dev/null || die "WINDOWS_CERT needs osslsigncode: brew install osslsigncode"
    # The password goes by a file of ours alone, as others may see what a program was started with.
    secret=$(mktemp "${TMPDIR:-/tmp}/vein.XXXXXX"); printf %s "${VEIN_WINDOWS_PASSWORD:-}" > "$secret"
    ok=1; osslsigncode sign -pkcs12 "$cert" -readpass "$secret" -h sha256 -n "$NAME" -ts "$WINDOWS_STAMP" -in "$1" -out "$1.signed" >"$out/sign.log" 2>&1 || ok=0
    rm -f "$secret"
    [ $ok = 1 ] || { rm -f "$1.signed"; cat "$out/sign.log" >&2; die "could not sign $1"; }
    mv "$1.signed" "$1"
  else return 0; fi
  # Where the fifth entry of a program's directories points, its signature lies.
  perl -e 'open my $f, "<:raw", $ARGV[0] or die; local $/; my $d = <$f>; my $pe = unpack "x60V", $d; exit !(unpack("V", substr $d, $pe + 24 + 112 + 32, 4) && unpack("V", substr $d, $pe + 24 + 112 + 36, 4))' "$1" || die "$1 has no signature"
}

# The installer's Blood as objects, named in $installer/obj/list, the same for every app.
windows_installer() {
  installer="build/installer-windows-$arch"; mkdir -p "$installer"
  exec 9> "$installer/turn"; perl -MFcntl=:flock -e 'open my $turn, ">&=9" or die; flock $turn, LOCK_EX' # packages of several apps make the same
  stage_installer "$installer"
  { host_code "$installer" --emit cdylib --emit-ir --target "$wtriple" -o ir && windows_blood "$installer/ir" "$installer/obj" host; } 9>&- || die "the installer did not compile"
  exec 9>&-
}

# An installer with the app in it, or with --zip only the app, as its updates want it.
package_windows() {
  build_windows >/dev/null
  copy="$out/package"; rm -rf "$copy"; mkdir -p "$copy"; cp -R "$bundle" "$copy/$NAME"
  windows_sign "$copy/$NAME/$NAME.exe"
  zip="$out/$NAME-$VERSION-$arch.zip"; rm -f "$zip"
  # What Windows' own tar unpacks, with names in UTF-8 and nothing of the Mac's.
  COPYFILE_DISABLE=1 tar --format zip --options zip:hdrcharset=UTF-8 --no-xattrs --no-mac-metadata --uid 0 --gid 0 --exclude .DS_Store -C "$copy" -cf "$zip" "$NAME" || die "the app could not be packed"
  file=$zip
  if [ $pack != zip ]; then
    mkdir -p "$out/setup"; cp "$out/app.manifest" "$out/settings" "$out/setup/"; [ ! -f "$out/app.ico" ] || cp "$out/app.ico" "$out/setup/"
    cp "$zip" "$out/setup/app.zip"; rm "$zip"
    { sed "s/VALUE \"FileDescription\", \"\(.*\)\"/VALUE \"FileDescription\", \"\1 Setup\"/; s/VALUE \"OriginalFilename\", .*/VALUE \"OriginalFilename\", \"$(rc "$NAME-$VERSION-$arch" | sed 's/[\/&]/\\&/g').exe\"/" "$out/app.rc"; echo 'APP RCDATA "app.zip"'; } > "$out/setup/setup.rc"
    (cd "$out/setup" && "$rcc" /nologo /fo setup.res setup.rc) || die "the installer's resources did not compile"
    windows_installer
    file="$out/$NAME-$VERSION-$arch.exe"
    # 0x800: what it needs of Windows comes from Windows' folder, never from the one it was downloaded to.
    "$linker" $windows_link /subsystem:windows /dependentloadflag:0x800 "/out:$file" "@$installer/obj/list" "$out/setup/setup.res" $windows_libs $(cat win/api/libs) || die "the installer did not link"
    rm "$out/setup/app.zip" "$out/setup/setup.res"
    windows_sign "$file"
  fi
  [ -n "$WINDOWS_SIGN$WINDOWS_CERT" ] || echo "vein: not signed, so Windows warns whoever starts it. Set WINDOWS_CERT or WINDOWS_SIGN; docs/windows-build.md tells how" >&2
  echo "$ROOT/$file"
}
