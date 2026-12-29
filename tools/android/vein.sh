# Adapted from other work and changed; see THIRD_PARTY.md.
# Building for Android, sourced by bin/vein: docs/android.md.

# Puts together the package `host` for Android in the folder $1: host/android with the parts named in $2 (all of them
# for `*`), the constants of host/shared/api.blood, and host/load.blood, which calls the `load` of every file.
stage_android() {
  mkdir -p "$1/host"
  if [ "$2" = "*" ]; then parts=""; else parts="--exclude=/*/use/*"; fi
  set -f
  for u in $2; do [ "$u" = "*" ] || parts="--include=/*/use/$u.blood $parts"; done
  rsync -a --delete --include='*/' --include='*.blood' --exclude='*' jvm "$1/"
  rsync -a --delete --exclude=/java --exclude=/load.blood --exclude=/consts.blood --exclude=/package.blood $parts --include='*/' --include='*.blood' --exclude='*' host/android/ "$1/host/android/"
  set +f
  for f in "$1"/host/*.blood; do case $f in */load.blood | */consts.blood | */package.blood) ;; *) [ ! -e "$f" ] || rm "$f" ;; esac; done
  {
    printf '/// `host` for Android, put together by bin/vein: see docs/android.md.\nPackage {\n    name: "host"\n    version: "0.1.0"\n'
    printf '    deps: [Dep { name: "jvm", allow_ffi: true }]\n    ffi: .Some { value: Ffi { symbols: ["*", "@indirect"] } }\n'
    printf '    batches: [Batch { name: "host", include: ["host/*.blood", "host/**/*.blood"] }]\n}\n'
  } > "$1/host/package.new"; put "$1/host/package.new" "$1/host/package.blood"
  { printf 'namespace host\n\n// Written by bin/vein from host/shared/api.blood: the numbers the host and vein/ share.\n\n'; grep '^pub const' host/shared/api.blood; } > "$1/host/consts.new"
  put "$1/host/consts.new" "$1/host/consts.blood"
  echo 'Workspace { members: ["host", "jvm"] }' > "$1/workspace.new"; put "$1/workspace.new" "$1/workspace.blood"
  {
    printf 'namespace host\n\n// Written by bin/vein: the `load` of every file of the host, host/android/base.blood first.\n'
    printf 'pub fn load() needs { host.android.All, std.Unsafe } {\n    if !jvm.first("host") { return }\n'
    (cd "$1/host" && echo android/base.blood && find android -name '*.blood' ! -path android/base.blood | LC_ALL=C sort) | while IFS= read -r f; do
      if grep -q '^pub fn load()' "$1/host/$f"; then sed -n 's/^namespace \([a-z0-9_.]*\).*/    \1.load()/p' "$1/host/$f" | head -1; fi
    done
    echo '}'
  } > "$1/load.new"; put "$1/load.new" "$1/host/load.blood"
}

# The tools: the NDK, the SDK's platform and build tools, and a JDK. tools/android/setup installs them. android_find
# only looks for them, as `doctor` does; android_tools stops when there is no NDK.
android_find() {
  ndk=${ANDROID_NDK_HOME:-}
  [ -n "$ndk" ] || for d in /opt/homebrew/share/android-ndk "$HOME/.vein/android-ndk"; do [ -d "$d/toolchains" ] && ndk=$d && break; done
  sdk=${ANDROID_HOME:-}
  [ -n "$sdk" ] || for d in "$HOME/.vein/android-sdk" /opt/homebrew/share/android-commandlinetools; do [ -d "$d/platforms" ] && sdk=$d && break; done
  jdk=${JAVA_HOME:-/opt/homebrew/opt/openjdk}
}
android_tools() {
  android_find
  [ -n "$ndk" ] && [ -d "$ndk/toolchains/llvm/prebuilt/darwin-x86_64/bin" ] || die "there is no Android NDK: tools/android/setup installs one"
  llvm="$ndk/toolchains/llvm/prebuilt/darwin-x86_64/bin"
  export ANDROID_NDK_HOME="$ndk"
}
# The SDK's parts, needed from the Java on: they come through `sdkmanager`, which asks to accept Google's licence.
android_sdk() {
  [ -n "$sdk" ] || die "there is no Android SDK with a platform: tools/android/setup installs one (Google's sdkmanager asks you to accept its licence)"
  platform=$(ls -d "$sdk"/platforms/android-* 2>/dev/null | sort -t- -k2 -n | tail -1)
  tools=$(ls -d "$sdk"/build-tools/* 2>/dev/null | sort -V | tail -1)
  [ -f "$platform/android.jar" ] || die "$sdk has no platform: tools/android/setup"
  [ -x "$tools/aapt2" ] && [ -x "$tools/d8" ] && [ -x "$tools/zipalign" ] && [ -x "$tools/apksigner" ] || die "$sdk has no build tools: tools/android/setup"
  [ -x "$jdk/bin/javac" ] || die "there is no JDK at $jdk: brew install openjdk, or set JAVA_HOME"
  export JAVA_HOME="$jdk"
}

# The host as one library, $kept/libveinhost.so: host/android and the parts the app names in USES, with a runtime of its
# own beside the app's. The 64 zeros of `vein_ground` (jvm/state.blood) come from the assembler.
android_host() {
  find host/android jvm -name '*.blood' > "$kept/files.new"; put "$kept/files.new" "$kept/files"
  if fresh "$kept/libveinhost.so" "$kept/files" $(cat "$kept/files") host/shared/api.blood "$(command -v blood)" "$HOME/.blood/default" bin/vein tools/android/vein.sh; then return; fi
  stage_android "$kept" "$USES"
  printf '\t.bss\n\t.globl vein_ground\n\t.hidden vein_ground\n\t.p2align 4\nvein_ground:\n\t.zero 64\n\t.size vein_ground, 64\n\t.section .note.GNU-stack,"",@progbits\n' > "$kept/ground.s"
  "$llvm/clang" --target=aarch64-linux-android28 -c "$kept/ground.s" -o "$kept/ground.o" || return 1
  clang_with "$kept/clang" "$llvm/clang" "$ROOT/$kept/ground.o -llog -landroid"
  (cd "$kept" && BLOOD_CC="$PWD/clang" blood build host --emit cdylib --target android-arm64 --rt-prefix vein_hostrt -o libveinhost.new 2>&1 | grep -v '^### ') >&2
  [ -f "$kept/libveinhost.new" ] || return 1
  mv "$kept/libveinhost.new" "$kept/libveinhost.so"
}

# What an app needs of the device, by the names of USES.
android_uses() {
  echo INTERNET; echo ACCESS_NETWORK_STATE; echo POST_NOTIFICATIONS; echo USE_BIOMETRIC; echo RECEIVE_BOOT_COMPLETED
  { ! android_records || echo FOREGROUND_SERVICE
  for u in $USES; do
    case $u in
      camera) echo CAMERA ;;
      microphone | speech) echo RECORD_AUDIO ;;
      photos) echo READ_MEDIA_IMAGES; echo READ_MEDIA_VIDEO; echo READ_MEDIA_VISUAL_USER_SELECTED ;;
      location) echo ACCESS_COARSE_LOCATION; echo ACCESS_FINE_LOCATION ;;
      video) echo FOREGROUND_SERVICE; echo FOREGROUND_SERVICE_MEDIA_PLAYBACK ;; # sound that plays on behind other apps
      push) echo POST_NOTIFICATIONS ;;
    esac
  done; } | sort -u
}
# A recording that goes on in the background, when the app's MANIFEST names its permission: it needs the service below.
android_records() { case "$MANIFEST" in *android.permission.FOREGROUND_SERVICE_MICROPHONE*) return 0 ;; esac; return 1; }

# What those parts use of the device and an app can do without (a permission alone would keep it off devices that lack it), and
# the services of other apps it may see: the voices, and for `speech` what understands speech.
android_features() {
  for u in $USES; do
    case $u in
      camera) printf 'camera.any\ncamera\ncamera.autofocus\n' ;;
      microphone | speech) echo microphone ;;
      location) printf 'location\nlocation.gps\nlocation.network\n' ;;
    esac
  done | sort -u | while read -r f; do printf '  <uses-feature android:name="android.hardware.%s" android:required="false"/>\n' "$f"; done
  printf '  <queries>\n    <intent><action android:name="android.intent.action.TTS_SERVICE"/></intent>\n'
  case " $USES " in *" speech "*) printf '    <intent><action android:name="android.speech.RecognitionService"/></intent>\n' ;; esac
  printf '  </queries>\n'
}

android_manifest() {
  esc() { printf %s "$1" | sed 's/&/\&amp;/g; s/</\&lt;/g; s/"/\&quot;/g'; }
  cat <<M
<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="$ID">
M
  for p in $(android_uses); do printf '  <uses-permission android:name="android.permission.%s"/>\n' "$p"; done
  case " $USES " in *" photos "*) printf '  <uses-permission android:name="android.permission.READ_EXTERNAL_STORAGE" android:maxSdkVersion="32"/>\n  <uses-permission android:name="android.permission.WRITE_EXTERNAL_STORAGE" android:maxSdkVersion="28"/>\n' ;; esac
  printf '  <uses-permission android:name="android.permission.USE_FINGERPRINT" android:maxSdkVersion="28"/>\n'
  android_features
  [ -z "$MANIFEST" ] || printf '%s\n' "$MANIFEST"
  floats=; case " $USES " in *" video "*) floats=' android:supportsPictureInPicture="true"' ;; esac
  cat <<M
  <application android:label="$(esc "$NAME")" android:icon="@mipmap/ic_launcher" android:roundIcon="@mipmap/ic_launcher"
      android:extractNativeLibs="false" android:supportsRtl="true" android:enableOnBackInvokedCallback="true"
      android:theme="@android:style/Theme.Material.NoActionBar" android:allowBackup="true">
    <activity android:name="io.github.atresnjo.vein.VeinActivity" android:exported="true" android:launchMode="singleTask"
        android:configChanges="orientation|screenSize|screenLayout|smallestScreenSize|keyboard|keyboardHidden|navigation|uiMode|density|fontScale|locale|layoutDirection"
        android:windowSoftInputMode="adjustResize"$floats>
      <intent-filter><action android:name="android.intent.action.MAIN"/><category android:name="android.intent.category.LAUNCHER"/></intent-filter>
M
  for s in $SCHEMES; do
    printf '      <intent-filter><action android:name="android.intent.action.VIEW"/><category android:name="android.intent.category.DEFAULT"/><category android:name="android.intent.category.BROWSABLE"/><data android:scheme="%s"/></intent-filter>\n' "$s"
  done
  printf '    </activity>\n'
  serves=; case " $USES " in *" video "*) serves=mediaPlayback ;; esac
  ! android_records || serves="${serves:+$serves|}microphone"
  [ -z "$serves" ] || printf '    <service android:name="io.github.atresnjo.vein.VeinMediaService" android:exported="false" android:foregroundServiceType="%s"/>\n' "$serves"
  # A4's: the app's files for other apps, planned notices and their buttons, and the restart of the device.
  printf '    <provider android:name="io.github.atresnjo.vein.VeinSystemFiles" android:authorities="%s.vein.files" android:exported="false" android:grantUriPermissions="true"/>\n' "$ID"
  printf '    <receiver android:name="io.github.atresnjo.vein.VeinSystemAlarm" android:exported="false"/>\n'
  printf '    <receiver android:name="io.github.atresnjo.vein.VeinSystemBoot" android:exported="true"><intent-filter><action android:name="android.intent.action.BOOT_COMPLETED"/><action android:name="android.intent.action.MY_PACKAGE_REPLACED"/></intent-filter></receiver>\n'
  printf '  </application>\n</manifest>\n'
}

# The icon: the app's icon.png at the sizes of the densities, or Vein's own, drawn as a vector.
android_icon() {
  r="$out/res"; rm -rf "$r"; mkdir -p "$r/values"
  printf '<?xml version="1.0" encoding="utf-8"?>\n<resources><color name="vein_icon_back">#FF6750A4</color></resources>\n' > "$r/values/colors.xml"
  if [ -f "apps/$app/icon.png" ]; then
    for d in mdpi:48 hdpi:72 xhdpi:96 xxhdpi:144 xxxhdpi:192; do
      mkdir -p "$r/mipmap-${d%:*}"; sips -z ${d#*:} ${d#*:} "apps/$app/icon.png" --out "$r/mipmap-${d%:*}/ic_launcher.png" >/dev/null
    done
    return
  fi
  mkdir -p "$r/mipmap-anydpi-v26" "$r/drawable"
  printf '<?xml version="1.0" encoding="utf-8"?>\n<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n  <background android:drawable="@color/vein_icon_back"/>\n  <foreground android:drawable="@drawable/vein_icon"/>\n</adaptive-icon>\n' > "$r/mipmap-anydpi-v26/ic_launcher.xml"
  # A drop of blood, in the middle 66 of the 108 units an adaptive icon has.
  printf '<?xml version="1.0" encoding="utf-8"?>\n<vector xmlns:android="http://schemas.android.com/apk/res/android" android:width="108dp" android:height="108dp" android:viewportWidth="108" android:viewportHeight="108">\n  <path android:fillColor="#FFFFFFFF" android:pathData="M54,30 C54,30 38,50 38,61 A16,16 0 0,0 70,61 C70,50 54,30 54,30 Z"/>\n</vector>\n' > "$r/drawable/vein_icon.xml"
}

# An .apk of the app for arm64 phones, signed with the debug key, as $out/$NAME.apk. `vein package` signs with the
# app's own key instead: tools/android/commands.sh.
build_android() {
  android_apk
  key="$HOME/.android/debug.keystore"
  if [ ! -f "$key" ]; then
    mkdir -p "$HOME/.android"
    "$jdk/bin/keytool" -genkeypair -keystore "$key" -storepass android -alias androiddebugkey -keypass android -keyalg RSA -keysize 2048 \
      -validity 10000 -dname "CN=Android Debug,O=Android,C=US" >&2 || die "keytool failed"
  fi
  "$tools/apksigner" sign --ks "$key" --ks-key-alias androiddebugkey --ks-pass pass:android --key-pass pass:android --out "$out/$NAME.apk" "$out/aligned.apk" >&2 || die "apksigner failed"
  rm -f "$out/aligned.apk"
  echo "$ROOT/$out/$NAME.apk"
}

# Everything of the .apk but its signature, as $out/aligned.apk. What it is made of stays in $out, for a bundle.
android_apk() {
  android_tools
  seen=""; uses "$app"
  texts
  kept="build/host-android/blood$(printf %s "$USES" | tr -s ' ' '\n' | sort | sed '/./s/^/-/' | tr -d '\n')"; mkdir -p "$kept"
  android_host || die "the host did not build"
  lib="$out/lib/arm64-v8a"; mkdir -p "$lib"
  if [ ! -e "$lib/libveinapp.so" ] || ! fresh "$out/blood" $seen workspace.blood package.lock "$kept/libveinhost.so" "$(command -v blood)" "$HOME/.blood/default" bin/vein tools/android/vein.sh; then
    touch "$out/began"
    clang_with "$out/clang" "$llvm/clang" "-L$ROOT/$kept -lveinhost"
    (BLOOD_CC="$ROOT/$out/clang" turn "$app" --emit cdylib --target android-arm64 --rt-prefix vein_app ${mode:---release} -o "$lib/libveinapp.new" 2>&1 | grep -v '^### ') >&2
    [ -f "$lib/libveinapp.new" ] || die "the app did not build"
    mv "$lib/libveinapp.new" "$lib/libveinapp.so"
    mv "$out/began" "$out/blood"
  fi
  cp "$kept/libveinhost.so" "$lib/libveinhost.so"
  android_sdk
  # The Java layer: host/android/java and below, for Android 9 (API 28) and later.
  java=$(find host/android/java -name '*.java' | LC_ALL=C sort)
  if ! fresh "$out/dex/classes.dex" $java bin/vein tools/android/vein.sh; then
    rm -rf "$out/classes" "$out/dex"; mkdir -p "$out/classes" "$out/dex"
    "$jdk/bin/javac" --release 17 -Xlint:-options -encoding UTF-8 -classpath "$platform/android.jar" -d "$out/classes" $java >&2 || die "the Java layer did not compile"
    "$tools/d8" --min-api 28 --lib "$platform/android.jar" --output "$out/dex" $(find "$out/classes" -name '*.class') >&2 || die "d8 failed"
  fi
  android_manifest > "$out/AndroidManifest.new"; put "$out/AndroidManifest.new" "$out/AndroidManifest.xml"
  android_icon
  # What lies beside the code: the texts, fonts and the app's resources folder, as assets.
  rm -rf "$out/assets"; mkdir -p "$out/assets"
  [ ! -f "$out/locales.bin" ] || cp "$out/locales.bin" "$out/assets/"
  [ ! -d "apps/$app/fonts" ] || cp -R "apps/$app/fonts" "$out/assets/fonts"
  # Formulas (base/math) are set in STIX Two Math, which Android lacks: an app whose library names it gets it, as a font
  # of its own (VeinDrawGlyphs draws its glyphs by their names).
  if grep -q "STIX Two Math" "$lib/libveinapp.so" 2>/dev/null; then
    mkdir -p "$out/assets/fonts"; cp host/android/draw/math/STIXTwoMath-Regular.otf "$out/assets/fonts/"
  fi
  [ ! -d "apps/$app/resources" ] || rsync -a "apps/$app/resources/" "$out/assets/"
  "$tools/aapt2" compile --dir "$out/res" -o "$out/res.zip" >&2 || die "aapt2 compile failed"
  android_link -o "$out/base.apk"
  # The code: classes.dex compressed, the libraries stored, so that Android maps them from the .apk. What goes in here
  # goes into the bundle too: android_bundle in tools/android/commands.sh.
  (cd "$out/dex" && zip -q -9 "../base.apk" classes.dex)
  (cd "$out" && zip -q -0 base.apk lib/arm64-v8a/libveinapp.so lib/arm64-v8a/libveinhost.so)
  "$tools/zipalign" -P 16 -f 4 "$out/base.apk" "$out/aligned.apk" || die "zipalign failed"
  rm -f "$out/base.apk"
}
# The manifest, the resources and the assets linked into an .apk, or with --proto-format for a bundle.
android_link() {
  "$tools/aapt2" link "$@" -I "$platform/android.jar" --manifest "$out/AndroidManifest.xml" -A "$out/assets" \
    --min-sdk-version 28 --target-sdk-version 35 --version-code "$BUILD" --version-name "$VERSION" "$out/res.zip" >&2 || die "aapt2 link failed"
}
