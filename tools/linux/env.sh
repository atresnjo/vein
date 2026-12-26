# Sourced by bin/vein and the tools here: the compiler, the linker and the system's libraries for `arch` (arm64 or x64).
# On a Linux of that processor they are its own; elsewhere the libraries are those `tools/linux/box sysroot` copied, and on a Mac LLVM is
# Homebrew's. `linux_cc` is clang with the flags for both.
linux_llvm() { # PROGRAM: its path
  for d in ${VEIN_LLVM:+"$VEIN_LLVM/bin"} /opt/homebrew/opt/llvm@22/bin /opt/homebrew/opt/lld@22/bin /opt/homebrew/opt/llvm/bin /opt/homebrew/opt/lld/bin /usr/lib/llvm-*/bin; do
    if [ -x "$d/$1" ]; then echo "$d/$1"; return; fi
  done
  command -v "$1" || { echo "vein: no $1; on a Mac: brew install llvm@22 lld@22, on Ubuntu: apt install clang lld llvm" >&2; return 1; }
}
linux_here() { # the processor of this Linux, nothing elsewhere
  [ "$(uname -s)" = Linux ] || return 0
  case $(uname -m) in aarch64 | arm64) echo arm64 ;; x86_64) echo x64 ;; esac
}
linux_arch() { # arm64 | x64
  case $1 in
    arm64) triple=aarch64-linux-gnu deb=arm64 ;;
    x64) triple=x86_64-linux-gnu deb=amd64 ;;
    *) echo "vein: Linux runs on arm64 and x64, not $1" >&2; return 1 ;;
  esac
  sysroot=""
  if [ "$(linux_here)" != "$1" ]; then
    sysroot="${VEIN_LINUX:-$HOME/.vein/linux}/$1"
    [ -d "$sysroot/usr/lib/$triple" ] || { echo "vein: no libraries of Linux for $1 in $sysroot; run tools/linux/box --$1 sysroot" >&2; return 1; }
  fi
  libs="$sysroot/usr/lib/$triple"
  [ -f "$libs/libgtk-4.so.1" ] || { echo "vein: GTK 4 is not installed; docs/linux-build.md names the packages" >&2; return 1; }
  linker=$(linux_llvm ld.lld) && cc=$(linux_llvm clang) && ar=$(linux_llvm llvm-ar) && nm=$(linux_llvm llvm-nm) && objcopy=$(linux_llvm llvm-objcopy) && strip=$(linux_llvm llvm-strip) || return 1
  export BLOOD_LLVM_BIN="$(dirname "$ar")" # where Blood looks for llvm-ar
}
linux_cc() { "$cc" --target=$triple ${sysroot:+"--sysroot=$sysroot"} "$@"; }
# FILES AND FLAGS...: a program of them, with what tools/linux/libs names `with`.
linux_link() {
  linux_cc "--ld-path=$linker" -pie -Wl,-z,relro,-z,now -Wl,--gc-sections -Wl,--build-id=sha1 -Wl,--allow-shlib-undefined -Wl,--hash-style=gnu \
    "$@" -Wl,--as-needed $(awk -v at="$libs" '$1 == "with" && $2 !~ /^lib[cm]\.so/ { print at "/" $2 }' tools/linux/libs) -lm -lpthread
}
