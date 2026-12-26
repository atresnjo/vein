# Sourced by bin/vein and the tools here: where LLVM and Microsoft's headers and libraries are, and the flags for `arch`
# (arm64 or x64). `windows_flags` is for C and C++, `windows_link` for lld-link.
WINSDK=${VEIN_WINSDK:-$HOME/.vein/winsdk}
windows_llvm() { # PROGRAM: its path
  for d in ${VEIN_LLVM:+"$VEIN_LLVM/bin"} /opt/homebrew/opt/llvm@22/bin /opt/homebrew/opt/lld@22/bin /opt/homebrew/opt/llvm/bin /opt/homebrew/opt/lld/bin; do
    if [ -x "$d/$1" ]; then echo "$d/$1"; return; fi
  done
  echo "vein: no $1; run tools/windows/setup" >&2; return 1
}
windows_arch() { # arm64 | x64
  case $1 in
    arm64) wtriple=aarch64-pc-windows-msvc; wdir=aarch64 ;;
    x64) wtriple=x86_64-pc-windows-msvc; wdir=x86_64 ;;
    *) echo "vein: Windows runs on arm64 and x64, not $1" >&2; return 1 ;;
  esac
  [ -f "$WINSDK/sdk/include/um/Windows.h" ] || { echo "vein: no Windows headers in $WINSDK; run tools/windows/setup" >&2; return 1; }
  [ -f "$WINSDK/webview2/lib/$wdir/WebView2LoaderStatic.lib" ] || { echo "vein: no WebView2 in $WINSDK; run tools/windows/setup" >&2; return 1; }
  # Windows 11's API, UTF-16 calls (CreateWindow is CreateWindowW), and the C++ library inside the .exe, so that
  # nothing has to be installed with it.
  windows_flags="--target=$wtriple -fms-runtime-lib=static -DUNICODE -D_UNICODE -DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0A00 -DNTDDI_VERSION=0x0A000010"
  for d in crt/include sdk/include/ucrt sdk/include/um sdk/include/shared sdk/include/winrt sdk/include/cppwinrt webview2/include; do windows_flags="$windows_flags -isystem $WINSDK/$d"; done
  windows_link="/nologo /machine:$1 /libpath:$WINSDK/crt/lib/$wdir /libpath:$WINSDK/sdk/lib/um/$wdir /libpath:$WINSDK/sdk/lib/ucrt/$wdir /libpath:$WINSDK/webview2/lib/$wdir"
  # Windows has the C library (ucrt) itself; the compiler's own part and the C++ library go into the program.
  windows_link="$windows_link /nodefaultlib:libucrt.lib /defaultlib:ucrt.lib /stack:8388608 /opt:ref /opt:icf /Brepro /ignore:4099"
  # Windows' editions without its media (N) lack these: an app starts there all the same, and says so when it plays something.
  windows_link="$windows_link /delayload:mfplat.dll /delayload:mfreadwrite.dll /delayload:mf.dll delayimp.lib"
}

# IR OBJECTS [shared | host [FLAGS]]: compiles what `blood build --emit-ir` left in IR and names the objects in OBJECTS/list. Objects
# are kept by what is in them, so only code that changed is compiled again. With `shared` the code can also go into a .dll beside
# a program that has it (tools/windows/shared.pl); such a .dll has the object named in OBJECTS/own for the one in OBJECTS/rt.
# With `host` it can stand beside other Blood in one program (tools/windows/host.pl). FLAGS go to the compiler after Blood's own.
windows_blood() {
  how=$(sed -n 's/^cflags: //p' "$1/MANIFEST.txt")
  [ -n "$how" ] || { echo "vein: Blood left no code in $1" >&2; return 1; }
  how="$how${4:+ $4}"
  key=$(printf %s "$how $(windows_llvm clang)${3:+ $(shasum < "tools/windows/$3.pl")}" | shasum | cut -c1-12)
  mkdir -p "$2/$key"; : > "$2/stale"; : > "$2/list.new"; : > "$2/own"
  sed -n 's/^\([0-9]*-[^ ]*\.ll\) [0-9]* \([0-9a-f]\{64\}\)$/\1 \2/p' "$1/MANIFEST.txt" | while read -r ll sum; do
    o="$2/$key/$sum.obj"; echo "$o" >> "$2/list.new"
    part=as-it-is; case ${3:-} in shared) part=code ;; host) part=host ;; esac
    if [ $part = code ] && [ "${ll%-rt.ll}" != "$ll" ]; then
      part=rt; echo "$o" > "$2/rt"; echo "${o%.obj}.own.obj" > "$2/own"
      [ -f "${o%.obj}.own.obj" ] || printf '%s\0%s\0own\0' "$1/$ll" "${o%.obj}.own.obj" >> "$2/stale"
    fi
    [ -f "$o" ] || printf '%s\0%s\0%s\0' "$1/$ll" "$o" "$part" >> "$2/stale"
  done
  [ ! -s "$2/stale" ] || clang=$(windows_llvm clang) how="$how" xargs -0 -n 3 -P "${VEIN_JOBS:-8}" sh -c '
    from=$1
    case $3 in
      as-it-is) ;;
      host) from="$2.$$.ll"; perl tools/windows/host.pl "$1" "$from" || exit 1 ;;
      *) from="$2.$$.ll"; perl tools/windows/shared.pl "$3" "$1" "$from" || exit 1 ;;
    esac
    "$clang" $how -c "$from" -o "$2.$$" && mv "$2.$$" "$2" && { [ "$from" = "$1" ] || rm "$from"; }' vein < "$2/stale" || return 1
  find "$2" -name '*.obj' | grep -vxF -f "$2/list.new" | grep -vxF -f "$2/own" | while read -r o; do rm "$o"; done
  rm "$2/stale"
  if cmp -s "$2/list.new" "$2/list"; then rm "$2/list.new"; else mv "$2/list.new" "$2/list"; fi
}
# What Blood's own runtime and library call.
windows_libs="libcmt.lib libvcruntime.lib ucrt.lib oldnames.lib kernel32.lib synchronization.lib bcrypt.lib ws2_32.lib legacy_stdio_definitions.lib"
