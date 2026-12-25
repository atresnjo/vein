# Adapted from other work and changed; see THIRD_PARTY.md.
# `vein run`, `package` and `doctor` for Android, sourced by bin/vein after vein.sh: docs/android.md.

ACTIVITY=io.github.atresnjo.vein.VeinActivity

# adb, from the SDK's platform-tools or the PATH.
android_adb() {
  adb=""
  [ -z "$sdk" ] || [ ! -x "$sdk/platform-tools/adb" ] || adb="$sdk/platform-tools/adb"
  [ -n "$adb" ] || adb=$(command -v adb 2>/dev/null) || adb=""
}

# The phone or emulator to run on, as $serial: the one VEIN_DEVICE or ANDROID_SERIAL names, or else the first that is
# ready. It has to run arm64 and Android 9 or later.
android_device() {
  android_adb
  [ -n "$adb" ] || die "there is no adb, which puts apps on a phone: tools/android/setup installs Google's platform-tools"
  listed=$("$adb" devices | tr -d '\r' | awk -F '\t' 'NF == 2 && $1 != "" { print $1 " " $2 }')
  wanted=${VEIN_DEVICE:-${ANDROID_SERIAL:-}}
  connected="adb devices lists ${listed:-none}"
  if [ -n "$wanted" ]; then
    state=$(printf '%s\n' "$listed" | awk -v s="$wanted" '$1 == s { print $2 }')
    [ -n "$state" ] || die "no Android device $wanted is connected; $(echo $connected)"
    serial=$wanted
  else
    ready=$(printf '%s\n' "$listed" | awk '$2 == "device" { print $1 }')
    if [ -z "$ready" ]; then
      [ -n "$listed" ] || die "no Android phone or emulator is connected: connect a phone with USB debugging on, or start an emulator"
      serial=$(printf '%s\n' "$listed" | head -1 | cut -d' ' -f1)
      state=$(printf '%s\n' "$listed" | head -1 | cut -d' ' -f2)
    else
      serial=$(printf '%s\n' "$ready" | head -1); state=device
      n=$(printf '%s\n' "$ready" | wc -l | tr -d ' ')
      [ "$n" = 1 ] || echo "vein: $n Android devices are ready, and $NAME goes to $serial; VEIN_DEVICE picks another: $(echo $ready)" >&2
    fi
  fi
  case $state in
    device) ;;
    unauthorized) die "$serial does not let this Mac in yet: allow USB debugging in the dialog on its screen" ;;
    *) die "$serial is $state, not ready; $(echo $connected)" ;;
  esac
  abis=$("$adb" -s "$serial" shell getprop ro.product.cpu.abilist | tr -d '\r')
  case ",$abis," in
    *,arm64-v8a,*) ;;
    *) die "$serial runs ${abis:-no ABI it names}, and Vein builds for arm64-v8a only: Blood has no other Android target yet (emulators on a Mac with Apple silicon are arm64)" ;;
  esac
  level=$("$adb" -s "$serial" shell getprop ro.build.version.sdk | tr -d '\r')
  [ "$level" -ge 28 ] 2>/dev/null || die "$serial has Android API ${level:-?}; Vein needs Android 9 (API 28) or later"
}

# Builds the app, puts it on the device and starts it afresh, as `run --ios` does in the simulator.
run_android() {
  android_tools
  android_device
  path=$(build_android)
  said=$("$adb" -s "$serial" install -r "$path" 2>&1) || {
    said=$(printf '%s\n' "$said" | grep -v '^[[:space:]]*at ' | tail -3)
    case $said in
      *INSTALL_FAILED_UPDATE_INCOMPATIBLE*) die "$serial has $ID signed with another key, as one from vein package is. Uninstalling it deletes its data: $adb -s $serial uninstall $ID" ;;
      *INSTALL_FAILED_VERSION_DOWNGRADE*) die "$serial has a newer $ID than BUILD $BUILD: raise BUILD in apps/$app/vein.conf, or uninstall it, which deletes its data: $adb -s $serial uninstall $ID" ;;
      *INSTALL_FAILED_INSUFFICIENT_STORAGE* | *"not enough space"*) die "$serial has no room for $NAME: free some space on it" ;;
      *) die "adb could not install $NAME on $serial: $said" ;;
    esac
  }
  # -S stops the one that runs first, and the task starts empty.
  said=$("$adb" -s "$serial" shell am start -S --activity-clear-task -n "$ID/$ACTIVITY" 2>&1 | tr -d '\r')
  case $said in *Error* | *Exception*) die "Android did not start $NAME on $serial: $said" ;; esac
  echo "$NAME runs on $serial. Its log: $adb -s $serial logcat -s vein AndroidRuntime"
}

#### vein package --android

# Who signs, from vein.conf or the environment: the app's own key in ANDROID_KEYSTORE, or the command ANDROID_SIGN.
# Vein makes no key, keeps no password, and never signs a release with the debug key.
android_signer() {
  signer=""; store=""
  if [ -n "$ANDROID_SIGN" ]; then signer=command; return; fi
  [ -n "$ANDROID_KEYSTORE" ] || return 0
  case $ANDROID_KEYSTORE in /*) store=$ANDROID_KEYSTORE ;; "~/"*) store="$HOME/${ANDROID_KEYSTORE#\~/}" ;; *) store="apps/$app/$ANDROID_KEYSTORE" ;; esac
  [ -f "$store" ] || die "there is no keystore at $store (ANDROID_KEYSTORE)"
  [ -n "$ANDROID_KEY" ] || die "ANDROID_KEY names the key in $store to sign with: keytool -list -keystore $store shows them"
  if [ "$(cd "$(dirname "$store")" && pwd -P)/$(basename "$store")" = "$(cd "$HOME/.android" 2>/dev/null && pwd -P)/debug.keystore" ] || [ "$ANDROID_KEY" = androiddebugkey ]; then
    die "$store is the debug key, which no release is signed with: name the app's own key"
  fi
  # Without a password in the environment, apksigner and jarsigner ask for it themselves.
  [ -n "${VEIN_ANDROID_PASSWORD:-}" ] || [ -t 0 ] || die "set VEIN_ANDROID_PASSWORD to the keystore's password, or run vein package in a terminal, where it is asked for"
  signer=keystore
}

# FILE: refuses what the debug key signed, or what has no signature.
android_signed() {
  case $1 in
    *.apk) certs=$("$tools/apksigner" verify --print-certs "$1" 2>&1) || { rm -f "$1"; die "$(basename "$1") has no signature apksigner accepts: $certs"; } ;;
    *) certs=$("$jdk/bin/keytool" -printcert -jarfile "$1" 2>&1) && "$jdk/bin/jarsigner" -verify "$1" 2>&1 | grep -q 'jar verified' || { rm -f "$1"; die "$(basename "$1") has no signature jarsigner accepts: $certs"; } ;;
  esac
  case $certs in *"CN=Android Debug"*) rm -f "$1"; die "$(basename "$1") was signed with the debug key, and is thrown away: sign with the app's own key" ;; esac
}

# IN OUT: signs a copy of IN as OUT, an .apk with apksigner, an .aab with jarsigner, or either with ANDROID_SIGN.
android_sign() {
  rm -f "$2"
  if [ $signer = command ]; then
    cp "$1" "$2.new"
    sh -c "$ANDROID_SIGN"' "$1"' vein-sign "$2.new" >&2 || { rm -f "$2.new"; die "ANDROID_SIGN did not sign $(basename "$2")"; }
  else
    pass=""; [ -z "${VEIN_ANDROID_PASSWORD:-}" ] || pass=1
    keypass=""; [ -z "${VEIN_ANDROID_KEY_PASSWORD:-}" ] || keypass=1
    case $2 in
      *.apk)
        "$tools/apksigner" sign --ks "$store" --ks-key-alias "$ANDROID_KEY" --v4-signing-enabled false ${pass:+--ks-pass env:VEIN_ANDROID_PASSWORD} \
          ${keypass:+--key-pass env:VEIN_ANDROID_KEY_PASSWORD} --out "$2.new" "$1" >&2 || { rm -f "$2.new"; die "apksigner could not sign $(basename "$2")"; } ;;
      *)
        cp "$1" "$2.new"
        "$jdk/bin/jarsigner" -keystore "$store" -digestalg SHA-256 ${pass:+-storepass:env VEIN_ANDROID_PASSWORD} \
          ${keypass:+-keypass:env VEIN_ANDROID_KEY_PASSWORD} "$2.new" "$ANDROID_KEY" >&2 || { rm -f "$2.new"; die "jarsigner could not sign $(basename "$2")"; } ;;
    esac
  fi
  rm -f "$2.new.idsig" # for incremental installs from a computer only
  android_signed "$2.new"
  mv "$2.new" "$2"
}

# An Android App Bundle of what android_apk made, unsigned, as $1: the module `base` with the manifest and resources
# linked in aapt2's protobuf format, the libraries' ABI in base/native.pb and BundleConfig.pb, as Google Play reads
# them. Written without bundletool.
android_bundle() {
  android_link --proto-format -o "$out/proto.apk"
  b="$out/bundle"; rm -rf "$b"; mkdir -p "$b/base/manifest" "$b/base/dex" "$b/base/lib/arm64-v8a"
  (cd "$b/base" && unzip -q ../../proto.apk) || die "the linked resources could not be read"
  mv "$b/base/AndroidManifest.xml" "$b/base/manifest/AndroidManifest.xml"
  cp "$out/dex/classes.dex" "$b/base/dex/"
  cp "$out/lib/arm64-v8a/libveinapp.so" "$out/lib/arm64-v8a/libveinhost.so" "$b/base/lib/arm64-v8a/"
  # NativeLibraries { directory { path: "lib/arm64-v8a" targeting { abi { alias: ARM64_V8A } } } }, files.proto.
  printf '\012\025\012\015lib/arm64-v8a\022\004\012\002\010\003' > "$b/base/native.pb"
  # BundleConfig { bundletool { version: "1.18.1" } }, config.proto: the version picks how Google Play makes the
  # .apks, with the libraries stored as here.
  printf '\012\010\022\0061.18.1' > "$b/BundleConfig.pb"
  rm -f "$1"
  (cd "$b" && zip -q -r -9 -X -D "$ROOT/$1" . -x 'base/lib/*' && zip -q -0 -X -D "$ROOT/$1" base/lib/arm64-v8a/*.so) || die "the bundle could not be packed"
  rm -rf "$b" "$out/proto.apk"
}

# A release of the app: $NAME-$VERSION.apk, for any store or to give out, and $NAME-$VERSION.aab, for Google Play, both
# signed with the app's own key. Without one, both are made unsigned and it stops.
package_android() {
  android_tools
  android_signer
  android_apk
  apk="$out/$NAME-$VERSION.apk"; aab="$out/$NAME-$VERSION.aab"
  android_bundle "$out/bundle.aab"
  rm -f "$apk" "$aab" "$out/$NAME-$VERSION-unsigned.apk" "$out/$NAME-$VERSION-unsigned.aab"
  if [ -z "$signer" ]; then
    mv "$out/aligned.apk" "$out/$NAME-$VERSION-unsigned.apk"; mv "$out/bundle.aab" "$out/$NAME-$VERSION-unsigned.aab"
    echo "vein: built unsigned as $ROOT/$out/$NAME-$VERSION-unsigned.apk and .aab, which Android and Google Play refuse" >&2
    die "no key to sign $NAME with: set ANDROID_KEYSTORE and ANDROID_KEY in apps/$app/vein.conf, or ANDROID_SIGN; docs/android.md tells how"
  fi
  android_sign "$out/aligned.apk" "$apk"
  "$tools/zipalign" -c -P 16 4 "$apk" >/dev/null || die "$(basename "$apk") lost its alignment when it was signed"
  android_sign "$out/bundle.aab" "$aab"
  rm -f "$out/aligned.apk" "$out/bundle.aab"
  echo "$ROOT/$apk"
  echo "$ROOT/$aab"
}

#### vein doctor --android

doctor_android() {
  android_find
  if [ -n "$ndk" ] && [ -d "$ndk/toolchains/llvm/prebuilt/darwin-x86_64/bin" ]; then
    good "Android NDK $(sed -n 's/^Pkg.Revision *= *//p' "$ndk/source.properties" 2>/dev/null) at $ndk"
  else bad "the Android NDK: tools/android/setup"; fi
  platform=""; tools=""
  if [ -n "$sdk" ]; then
    platform=$(ls -d "$sdk"/platforms/android-* 2>/dev/null | sort -t- -k2 -n | tail -1)
    tools=$(ls -d "$sdk"/build-tools/* 2>/dev/null | sort -V | tail -1)
  fi
  if [ -n "$platform" ] && [ -f "$platform/android.jar" ]; then good "SDK platform $(basename "$platform") at $sdk"
  else bad "the SDK's platform: tools/android/setup (Google's sdkmanager asks you to accept its licence)"; fi
  for t in aapt2 d8 zipalign apksigner; do
    [ -n "$tools" ] && [ -x "$tools/$t" ] || { bad "$t of the SDK's build tools: tools/android/setup"; continue; }
  done
  [ -z "$tools" ] || [ ! -x "$tools/aapt2" ] || good "SDK build tools $(basename "$tools")"
  if got=$("$jdk/bin/javac" -version 2>&1); then good "$got at $jdk"; else bad "a JDK at $jdk: brew install openjdk, or set JAVA_HOME"; fi
  for t in keytool jarsigner; do [ -x "$jdk/bin/$t" ] || bad "$t, a part of the JDK"; done
  for t in zip unzip rsync sips; do command -v $t >/dev/null || bad "$t, a part of macOS"; done
  android_adb
  if [ -n "$adb" ]; then
    good "$("$adb" version 2>/dev/null | head -1), for vein run"
    good "$("$adb" devices 2>/dev/null | tr -d '\r' | awk -F '\t' 'NF == 2 && $2 == "device"' | wc -l | tr -d ' ') Android devices ready"
  else bad "adb, for vein run: tools/android/setup installs Google's platform-tools"; fi
  echo "--    Blood builds for arm64-v8a only: phones, and emulators on a Mac with Apple silicon"
  if [ -n "$app" ]; then
    if printf %s "$ID" | grep -Eq '^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z][A-Za-z0-9_]*)+$'; then good "$NAME is $ID, version $VERSION ($BUILD)"
    else bad "$ID is no name Android takes for an app: two or more words of letters, digits and _, with dots between; ID in apps/$app/vein.conf"; fi
    case $BUILD in "" | *[!0-9]* | 0) bad "BUILD $BUILD: Android's version code is a whole number from 1, higher with each release" ;; esac
    if [ -n "$ANDROID_SIGN" ]; then good "ANDROID_SIGN signs the releases"
    elif [ -n "$ANDROID_KEYSTORE" ]; then
      case $ANDROID_KEYSTORE in /*) store=$ANDROID_KEYSTORE ;; "~/"*) store="$HOME/${ANDROID_KEYSTORE#\~/}" ;; *) store="apps/$app/$ANDROID_KEYSTORE" ;; esac
      if [ -f "$store" ]; then good "the keystore $store"; else bad "the keystore $store (ANDROID_KEYSTORE)"; fi
      if [ -n "$ANDROID_KEY" ]; then good "the key $ANDROID_KEY in it"; else bad "ANDROID_KEY, the name of the key in $store"; fi
      [ -n "${VEIN_ANDROID_PASSWORD:-}" ] || echo "--    VEIN_ANDROID_PASSWORD is not set: vein package asks for the password in the terminal"
    else echo "--    neither ANDROID_KEYSTORE nor ANDROID_SIGN is set: vein package --android builds unsigned and stops"; fi
  fi
}
