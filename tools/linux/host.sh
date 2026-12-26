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
  # Files of host/win that know nothing of Windows, as they are: tools/linux/shared lists them. The folder is kept, so it may have
  # some of another branch or of an older list.
  if [ -d "$1/host/win" ]; then
    find "$1/host/win" -type f | while IFS= read -r f; do grep -qxF "${f#"$1/"}" tools/linux/shared 2>/dev/null || rm "$f"; done
  fi
  [ ! -f tools/linux/shared ] || rsync -a --files-from=tools/linux/shared ./ "$1/"
  # `win.Held`, which shared files of Windows derive: win/held.blood alone, as a package `win` of its own.
  mkdir -p "$1/win"; rsync -a win/held.blood "$1/win/"
  printf 'Package {\n    name: "win"\n    version: "0.1.0"\n    batches: [Batch { name: "win", include: ["win/held.blood"] }]\n}\n' > "$1/win/package.new"; put "$1/win/package.new" "$1/win/package.blood"
  for f in "$1"/host/*.blood; do case $f in */load.blood | */consts.blood | */package.blood) ;; *) [ ! -e "$f" ] || rm "$f" ;; esac; done
  {
    printf '/// `host` for Linux, put together by bin/vein: see docs/linux.md.\nPackage {\n    name: "host"\n    version: "0.1.0"\n'
    printf '    deps: [Dep { name: "gtk", allow_ffi: true }, Dep { name: "win" }]\n    ffi: .Some { value: Ffi { symbols: ["*", "@indirect"] } }\n'
    printf '    batches: [Batch { name: "host", include: ["host/*.blood", "host/**/*.blood"] }]\n}\n'
  } > "$1/host/package.new"; put "$1/host/package.new" "$1/host/package.blood"
  { printf 'namespace host\n\n// Written by bin/vein from host/shared/api.blood: the numbers the host and vein/ share.\n\n'; grep '^pub const' host/shared/api.blood; } > "$1/host/consts.new"
  put "$1/host/consts.new" "$1/host/consts.blood"
  echo 'Workspace { members: ["host", "gtk", "win"] }' > "$1/workspace.new"; put "$1/workspace.new" "$1/workspace.blood"
  {
    printf 'namespace host\n\n// Written by bin/vein: the `load` of every file of the host, host/linux/base.blood first.\n'
    printf 'pub fn load() needs { host.linux.All, std.Unsafe } {\n    if !gtk.first("host") { return }\n'
    (cd "$1/host" && echo linux/base.blood && find linux -name '*.blood' ! -path linux/base.blood | LC_ALL=C sort) | while IFS= read -r f; do
      if grep -q '^pub fn load()' "$1/host/$f"; then sed -n 's/^namespace \([a-z0-9_.]*\).*/    \1.load()/p' "$1/host/$f" | head -1; fi
    done
    echo '}'
  } > "$1/load.new"; put "$1/load.new" "$1/host/load.blood"
}

# The host as one static library, $1/libveinhost.a, for the processor $2, with the parts named in $3. Its runtime is its
# own (`--rt-prefix vein_hostrt`), beside the app's (`--rt-prefix vein_app`). The 64 zeros of `vein_ground`
# (gtk/rt.blood) are $1/ground.s, which the link assembles. tools/linux/vein.sh calls it, after env.sh found LLVM.
linux_host() {
  stage_linux "$1" "$3"
  perl tools/linux/names.pl "$1" || return 1 # two values of the process of one name would be one
  printf '\t.bss\n\t.globl vein_ground\n\t.hidden vein_ground\n\t.p2align 4\nvein_ground:\n\t.zero 64\n\t.size vein_ground, 64\n\t.section .note.GNU-stack,"",@progbits\n' > "$1/ground.s"
  (cd "$1" && blood build host --emit staticlib --target "linux-$2" --rt-prefix vein_hostrt --release --opt z -o libveinhost.new 2>&1 | grep -v '^### ') >&2
  [ -f "$1/libveinhost.new" ] || return 1
  mv "$1/libveinhost.new" "$1/libveinhost.a"
}
