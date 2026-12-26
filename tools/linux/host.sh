# The Linux host, sourced by bin/vein: docs/linux.md. How an app is built, run and packaged for Linux is in
# docs/linux-build.md.

# Puts together the package `host` for Linux in the folder $1: gtk/, host/linux with the parts named in $2 (all of them
# for `*`), the constants of host/shared/api.blood, and host/load.blood, which calls the `load` of every file.
stage_linux() {
  mkdir -p "$1/host"
  if [ "$2" = "*" ]; then parts=""; else parts="--exclude=/*/use/*"; fi
  set -f
  for u in $2; do [ "$u" = "*" ] || parts="--include=/*/use/$u.blood --include=/*/use/${u}_*.blood $parts"; done
  rsync -a --delete --include='*/' --include='*.blood' --exclude='*' gtk "$1/"
  rsync -a --delete --exclude=/load.blood --exclude=/consts.blood --exclude=/package.blood $parts --include='*/' --include='*.blood' --exclude='*' host/linux/ "$1/host/linux/"
  set +f
  for f in "$1"/host/*.blood; do case $f in */load.blood | */consts.blood | */package.blood) ;; *) [ ! -e "$f" ] || rm "$f" ;; esac; done
  {
    printf '/// `host` for Linux, put together by bin/vein: see docs/linux.md.\nPackage {\n    name: "host"\n    version: "0.1.0"\n'
    printf '    deps: [Dep { name: "gtk", allow_ffi: true }]\n    ffi: .Some { value: Ffi { symbols: ["*", "@indirect"] } }\n'
    printf '    batches: [Batch { name: "host", include: ["host/*.blood", "host/**/*.blood"] }]\n}\n'
  } > "$1/host/package.new"; put "$1/host/package.new" "$1/host/package.blood"
  { printf 'namespace host\n\n// Written by bin/vein from host/shared/api.blood: the numbers the host and vein/ share.\n\n'; grep '^pub const' host/shared/api.blood; } > "$1/host/consts.new"
  put "$1/host/consts.new" "$1/host/consts.blood"
  echo 'Workspace { members: ["host", "gtk"] }' > "$1/workspace.new"; put "$1/workspace.new" "$1/workspace.blood"
  {
    printf 'namespace host\n\n// Written by bin/vein: the `load` of every file of the host, host/linux/base.blood first.\n'
    printf 'pub fn load() needs { host.linux.All, std.Unsafe } {\n    if !gtk.first("host") { return }\n'
    (cd "$1/host" && echo linux/base.blood && find linux -name '*.blood' ! -path linux/base.blood | LC_ALL=C sort) | while IFS= read -r f; do
      if grep -q '^pub fn load()' "$1/host/$f"; then sed -n 's/^namespace \([a-z0-9_.]*\).*/    \1.load()/p' "$1/host/$f" | head -1; fi
    done
    echo '}'
  } > "$1/load.new"; put "$1/load.new" "$1/host/load.blood"
}

# llvm-ar for Blood's static libraries, from Homebrew's LLVM.
linux_llvm() {
  for d in ${VEIN_LLVM:+"$VEIN_LLVM/bin"} /opt/homebrew/opt/llvm@22/bin /opt/homebrew/opt/llvm/bin; do
    [ -x "$d/llvm-ar" ] && { export BLOOD_LLVM_BIN="$d"; return 0; }
  done
  die "there is no LLVM with llvm-ar: brew install llvm"
}

# The Blood triple of $1, arm64 or x64.
linux_triple() { case $1 in x64) echo x86_64-unknown-linux-gnu ;; *) echo aarch64-unknown-linux-gnu ;; esac; }

# The host as one static library, $1/libveinhost.a, for the processor $2, with the parts named in $3. Its runtime is its
# own (`--rt-prefix vein_hostrt`), beside the app's (`--rt-prefix vein_app`). The 64 zeros of `vein_ground`
# (gtk/rt.blood) are $1/ground.s, which the linker on Linux assembles.
linux_host() {
  linux_llvm
  stage_linux "$1" "$3"
  printf '\t.bss\n\t.globl vein_ground\n\t.hidden vein_ground\n\t.p2align 4\nvein_ground:\n\t.zero 64\n\t.size vein_ground, 64\n\t.section .note.GNU-stack,"",@progbits\n' > "$1/ground.s"
  (cd "$1" && blood build host --emit staticlib --target "$(linux_triple "$2")" --rt-prefix vein_hostrt --release --opt z -o libveinhost.new 2>&1 | grep -v '^### ') >&2
  [ -f "$1/libveinhost.new" ] || return 1
  mv "$1/libveinhost.new" "$1/libveinhost.a"
}
