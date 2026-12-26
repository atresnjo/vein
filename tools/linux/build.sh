# What tools/linux/vein.sh and tools/linux/hello/try share: programs for Linux out of Blood's archives. Sourced after env.sh.

# The functions each library of tools/linux/libs has, in build/linux-ARCH/symbols, for late.pl.
linux_symbols() {
  symbols="build/linux-$arch/symbols"; mkdir -p "$symbols"
  # What is there now, with sizes and dates: one of them may have been installed since.
  (cat tools/linux/libs; cd "$libs"; ls -lL $(awk '$1 == "with" || $1 == "use" { print $2 }' "$OLDPWD/tools/linux/libs") 2>/dev/null || true) > "$symbols/made-of.$$"
  if cmp -s "$symbols/made-of.$$" "$symbols/made-of"; then rm "$symbols/made-of.$$"; return; fi
  for so in $(awk '$1 == "with" || $1 == "use" { print $2 }' tools/linux/libs); do
    # One that this machine lacks has none, and what calls it does not link.
    if [ -e "$libs/$so" ]; then "$nm" -D --defined-only --format=posix "$libs/$so" > "$symbols/$so" || return 1; else : > "$symbols/$so"; fi
  done
  cp tools/linux/libs "$symbols/libs"; mv "$symbols/made-of.$$" "$symbols/made-of"
}

# DIR PROGRAM ARCHIVE...: links PROGRAM of archives and files of an assembler, which begins at `vein_main(argc, argv)`. In DIR stays what it is made of, with late.used, the
# libraries it looks for only when it calls them. Its names go to PROGRAM.debug, for crash reports.
linux_program() {
  dir=$1 program=$2; shift 2
  linux_symbols || return 1
  for a in "$@"; do case $a in *.s) continue ;; esac; "$nm" --format=posix "$a" || return 1; done > "$dir/symbols" 2>/dev/null
  perl tools/linux/late.pl "$arch" "$symbols" "$dir/late" "$dir/symbols" || return 1
  linux_cc -c "$dir/late.s" -o "$dir/late.o" || return 1
  linux_link -Wl,--defsym=main=vein_main "$@" "$dir/late.o" -o "$dir/linked" || return 1
  "$objcopy" --only-keep-debug "$dir/linked" "$program.debug" && "$strip" --strip-unneeded -o "$dir/stripped" "$dir/linked" && "$objcopy" "--add-gnu-debuglink=$program.debug" "$dir/stripped" || return 1
  mv "$dir/stripped" "$program"; rm "$dir/linked" "$dir/symbols"
}
