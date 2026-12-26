# Puts the Blood of version $BLOOD first in PATH: that in the folder VEIN_BLOOD, or the one `blood toolchain install` keeps
# beside others, so that checkouts of Vein for different versions build on one Mac. Else the one that is the default.
for d in "${VEIN_BLOOD:-}" "$HOME/.blood/toolchains/v$BLOOD" "$HOME/.blood/bin"; do
  if [ -n "$d" ] && [ -x "$d/blood" ]; then PATH="$d:$PATH"; break; fi
done
export PATH
