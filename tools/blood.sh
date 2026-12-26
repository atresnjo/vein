# Puts Blood $BLOOD first in PATH: the one in the folder VEIN_BLOOD, or the one that `blood toolchain install` keeps beside other
# versions, whichever is the default. So checkouts of Vein for different versions build on one Mac.
for d in "${VEIN_BLOOD:-}" "$HOME/.blood/toolchains/v$BLOOD" "$HOME/.blood/bin"; do
  if [ -n "$d" ] && [ -x "$d/blood" ]; then PATH="$d:$PATH"; break; fi
done
export PATH
case $(blood -V 2>/dev/null) in "" | "blood $BLOOD" | "blood $BLOOD "*) ;;
  *) echo "vein: Blood $BLOOD is not installed, and another version may not build this: blood toolchain install $BLOOD" >&2 ;;
esac
