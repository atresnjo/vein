# Vein on Android

The plan for Vein on Android phones, and the contract for whoever writes a part of it. A Vein app shows real Android
views there, as it shows real UIKit and AppKit views on Apple's systems. Most of the Android host is Java: about 36,000
lines in 127 files, against about 5,600 lines of Blood in `host/android` and 700 in `jvm/`.
[Why most of it is Java](#why-most-of-it-is-java) says why.

`bin/vein build gallery --android` makes `build/gallery-android/Gallery.apk`, 8.6 MB. **The Gallery has run on an
emulator**, Android 15 and Android 9, and not yet on a real phone: [the runs on an emulator](#the-runs-on-an-emulator)
say what was tried, what was fixed and what is still open. [The closing pass](#the-closing-pass) says how the parts were
read together before that, and what only a phone can confirm.

## How Blood gets there

**Blood 0.0.26, the version Vein is pinned to, builds for Android itself.** `blood build PKG --emit cdylib --target
android-arm64` compiles with the NDK's clang for API 28 and links an ELF shared library with 16 KB pages, as Android 15
wants. Blood finds the NDK by `ANDROID_NDK_HOME`. It has no other Android target: no x86_64, and no static library for Android. Emulators on a Mac
with Apple silicon are arm64, so that is no loss for now.

An app is **two shared libraries**, as it is two static libraries on Apple:

| Library | What | Built by |
|---|---|---|
| `libveinhost.so` | the host: `jvm/`, `host/android`, the parts the app names in `USES` | `blood build host --emit cdylib --target android-arm64 --rt-prefix vein_hostrt` |
| `libveinapp.so` | the app's Blood: `vein/`, `base/` and the rest, with `vein_open`, `vein_send`, `vein_take` | `blood build APP --emit cdylib --target android-arm64 --rt-prefix vein_app`, linked against `libveinhost.so` |

- Each has a runtime of its own, hidden inside, as on Apple. `--rt-prefix` gives each runtime's few exported names a
  prefix of their own, so that neither takes the other's: the app's are `vein_app_thread_leave`, `vein_app_last_trap_code`
  and so on.
- The app's library needs the eight `vein_host_*` functions of `vein/layout.blood`; the linker finds them in
  `libveinhost.so`, which becomes its `NEEDED`. Blood lets no package name such linker flags, so `bin/vein` names it a
  clang of its own in `BLOOD_CC`, a script of two lines that adds `-L… -lveinhost` when it links. Apps on Blood's `ui` are built that way too.
- The host finds the app's functions with `dlopen("libveinapp.so")` and `dlsym`, once Java loaded both
  (`host.android.loop.find_app`).
- A library has the `@export`s of its root package only, and Blood refuses to call an export from Blood. That is why the
  host is a package of its own, put together by `bin/vein` as on Apple, and why one library for both cannot be had.
- The state of the process (`jvm.Fixed`, `jvm.Table`) lives in a table whose address is in `vein_ground`: 64 zeros that
  `bin/vein` has the NDK's assembler make (`ground.o`), as `-sectcreate` makes them on the Mac. Blood has no globals.
- `liblog` for the log and `libandroid` are linked to the host. Nothing else of C is in it.

The Gallery's libraries: `libveinapp.so` 6.5 MB, `libveinhost.so` 0.6 MB, AArch64, `DYN`, segments aligned to 16 KB,
API 28 in `.note.android.ident`. Built from nothing in about 20 seconds, again in a few.

## Tools and the build

```sh
tools/android/setup                 # once: JDK and NDK by Homebrew, the SDK's platform, build tools and adb by sdkmanager
bin/vein build gallery --android    # build/gallery-android/Gallery.apk
bin/vein run gallery --android      # builds it, puts it on a connected phone or emulator and starts it
bin/vein package gallery --android  # Gallery-0.1.0.apk and Gallery-0.1.0.aab, signed with the app's own key
bin/vein doctor gallery --android   # are the tools there, and what signing needs
bin/vein host                       # checks the host's Blood for the Mac, iOS and Android
```

- **Homebrew**: `openjdk`, and the casks `android-ndk` (r30 here) and `android-commandlinetools`.
- **The SDK** goes to `~/.vein/android-sdk` (or `ANDROID_HOME`): `platforms;android-35`, `build-tools;35.0.0`, and
  `platform-tools` for `adb`, which only `run` needs. Only
  Google's `sdkmanager` gives them, under the **Android SDK License Agreement**. It shows the licence and takes running
  it as a yes, so `setup` asks you before it does. Without the SDK `bin/vein build APP --android` still builds both
  libraries, then stops and says so. A build of the Gallery without changes takes about 10 seconds.
- No Gradle. `bin/vein` (with `tools/android/vein.sh`) calls the tools itself:
  1. the host's library, when a file of the host changed; the app's, when its Blood did;
  2. `javac --release 17` against `android.jar`, then `d8 --min-api 28`: `classes.dex`;
  3. `AndroidManifest.xml`, the icon, and the assets (`locales.bin`, `fonts/`, the app's `resources/`);
  4. `aapt2 compile` and `aapt2 link` with `--min-sdk-version 28 --target-sdk-version 35`;
  5. `classes.dex` compressed and both libraries stored into the `.apk` (`extractNativeLibs="false"`: Android maps them
     from it), `zipalign -P 16 -f 4`, `apksigner` with the debug key `~/.android/debug.keystore` (made with `keytool`
     the first time, the password `android` on the command line, as Android's tools do).
- **Permissions follow `USES`**: always `INTERNET`, `ACCESS_NETWORK_STATE`, and for A4's services `POST_NOTIFICATIONS`
  (asked only when the app asks), `USE_BIOMETRIC`, `RECEIVE_BOOT_COMPLETED` and `USE_FINGERPRINT` up to API 28; `camera` → `CAMERA`; `microphone`,
  `speech` → `RECORD_AUDIO`; `photos` → `READ_MEDIA_IMAGES`, `READ_MEDIA_VIDEO`, `READ_MEDIA_VISUAL_USER_SELECTED`
  (only some photos, Android 14), `READ_EXTERNAL_STORAGE` up to API 32 and `WRITE_EXTERNAL_STORAGE` up to API 28;
  `location` → `ACCESS_COARSE_LOCATION`, `ACCESS_FINE_LOCATION`; `video` → `FOREGROUND_SERVICE`,
  `FOREGROUND_SERVICE_MEDIA_PLAYBACK`; `push` → `POST_NOTIFICATIONS`. `motion`, `web` and `map` need nothing more.
  An app that wants the place in the background names `ACCESS_BACKGROUND_LOCATION` in its own `MANIFEST`, and one that
  records there `FOREGROUND_SERVICE_MICROPHONE`, as `UIBackgroundModes` in `PLIST` does on iOS: see
  [In the background](#in-the-background).
- **The rest of A7 in the manifest**: with `video` the activity may float (`supportsPictureInPicture`) and there is the
  service `VeinMediaService` (`mediaPlayback`, with `FOREGROUND_SERVICE_MICROPHONE` in `MANIFEST` also or only
  `microphone`; not exported); the camera, microphone and location are features an app can
  do without (`uses-feature`, `required="false"`), so that stores offer it to devices without them; `queries` names the
  voices, and with `speech` the services that understand speech, which Android 11 and later hide otherwise.
- The manifest also names A4's provider of the app's files (`VeinSystemFiles`, authority `ID.vein.files`, not
  exported, granting addresses) and two receivers: `VeinSystemAlarm` (not exported: planned notices, their buttons, the
  share sheet's choice) and `VeinSystemBoot` (exported for `BOOT_COMPLETED` and `MY_PACKAGE_REPLACED` only).
- `MANIFEST` in `vein.conf` is XML for the manifest, inside `<manifest>`, as `PLIST` is for `Info.plist`.
- **The icon**: `apps/APP/icon.png` at the five densities (48 to 192 pixels), or else Vein's own adaptive icon, a white
  drop on violet, drawn as a vector.
- `SCHEMES` become intent filters of the activity for `VIEW` with those schemes.
- `--dev` builds the app's library with Blood's checks and names.

### Running, releasing and the doctor (A10)

`tools/android/commands.sh` has them; `bin/vein` sources it after `vein.sh`. They read and answer as their Mac and iOS
counterparts do, and say what to do when a tool, a device or a key is missing.

- **`run --android`** asks `adb devices` for the phone or emulator first: the one `VEIN_DEVICE` names, or else
  `ANDROID_SERIAL` (adb's own), or else the first that is ready; of several, it says which it took. One that is
  `unauthorized` is told to allow USB debugging. It has to run `arm64-v8a` and API 28 or later, or it says why not. Then
  it builds the `.apk` as `build` does, `adb install -r`, and `am start -S --activity-clear-task -n
  ID/io.github.atresnjo.vein.VeinActivity`: the one that runs is stopped first, as `run --ios` does in the simulator. It
  prints the command for the log (`adb logcat -s vein AndroidRuntime`). An installed app signed with another key (one
  from `package`), or with a higher `BUILD`, is never uninstalled by itself, for that deletes its data: it says the
  command.
- **`package --android`** makes `NAME-VERSION.apk`, to give out or for other stores, and `NAME-VERSION.aab`, Google
  Play's form, in `build/APP-android/`, from a release build (`--release`, libraries stripped as Blood leaves them).
  - The `.aab` is written without bundletool, as Gradle's `bundleRelease` lays it out: `aapt2 link --proto-format`,
    the module `base` (`manifest/AndroidManifest.xml`, `resources.pb`, `res/`, `assets/`, `dex/classes.dex`,
    `lib/arm64-v8a/` stored), `base/native.pb` for the ABI and `BundleConfig.pb` naming bundletool 1.18.1, whose defaults
    keep the libraries stored. Both `.pb` are a few bytes written by `printf`, commented with what they say.
  - The `.apk` is signed with `apksigner`, v3 (no v4 `.idsig`: that is for installs from a computer), and checked for
    its 16 KB alignment after; the `.aab` with `jarsigner`, as Google Play checks an upload.
  - Each is checked after signing (`apksigner verify`, `jarsigner -verify`), and **one signed with the debug key is
    thrown away**: naming `~/.android/debug.keystore` or `androiddebugkey` stops before, and a certificate
    `CN=Android Debug` stops after, also from `ANDROID_SIGN`.
  - **Without a key** both are made unsigned, `NAME-VERSION-unsigned.apk` and `.aab`, and it stops with an error, so
    that nothing unsigned passes for a release.
- **`doctor --android`**: Blood, the NDK, the SDK's platform and build tools, the JDK with `keytool` and `jarsigner`,
  `adb` and how many devices are ready; with an app, whether `ID` is a name Android takes, `BUILD` a version code, and
  what signs.
- **`dev`, `script`, `check` and `library`** say that they are not for Android; see [what A10 leaves out](#what-a10-leaves-out).

#### Signing

Vein has no key and makes none, asks for no password and keeps none. The app's author names theirs, in
`apps/NAME/vein.conf` or in the environment, which wins:

| Setting | In the environment | |
|---|---|---|
| `ANDROID_KEYSTORE` | `VEIN_ANDROID_KEYSTORE` | a keystore (`.jks`, `.p12`, `.keystore`): from the app's folder, `~/`, or a whole path. `keytool -genkeypair` makes one; keep it out of the repository |
| `ANDROID_KEY` | `VEIN_ANDROID_KEY` | the name (alias) of the key in it |
| | `VEIN_ANDROID_PASSWORD` | the keystore's password; only here, never in a file. Unset, `apksigner` and `jarsigner` ask for it in the terminal; with no terminal `package` stops |
| | `VEIN_ANDROID_KEY_PASSWORD` | the key's, when it is not the keystore's |
| `ANDROID_SIGN` | `VEIN_ANDROID_SIGN` | instead: a command that signs the file it is given in its place, an `.apk` with `apksigner`, an `.aab` with `jarsigner`. For keys on a token or in a cloud |

The passwords go to the tools as `env:` names, never on a command line. With Google Play App Signing, the key here is
the upload key; Google signs what phones get.

## Smallest Android version

**Android 9, API 28.** Blood's NDK target is API 28, and it brings what the host wants: `Typeface.create(family, weight,
italic)` for every weight, `StaticLayout.Builder`, display cutouts. The `.apk` targets API 35. Where newer Android has
better ways the Java asks for the version (`Build.VERSION.SDK_INT`): insets by type from 30, the back gesture's callback
from 33.

## The parts of the host

```
jvm/                                    the JNI for Blood: package `jvm`
host/android/*.blood                    the core: namespace host.android.*
host/android/<part>/*.blood             a part's Blood; <part>/use/NAME.blood only for apps with NAME in USES
host/android/java/io/github/atresnjo/vein/*.java     the Java layer, one package
tools/android/vein.sh, tools/android/setup           the build
```

`bin/vein` puts `jvm/`, `host/android` and the parts named in `USES` together in `build/host-android/blood…/`, with
`host/package.blood`, `host/consts.blood` (every `pub const` of `host/shared/api.blood`: the numbers the host and `vein/`
share, so there is one list of them) and `host/load.blood`, which calls the `pub fn load()` of every file,
`host/android/base.blood` first. A `.blood` file in `host/android` is built because it is there; the rules of
[the host in Blood](blood-host.md) for `load` and `namespace` hold: `pub fn load() needs { host.android.All, std.Unsafe } {`
at the start of a line, once per file.

Every function that talks to Java says `needs { host.android.All, std.Unsafe }`. An export provides both, in two steps,
as on Apple.

### Why most of it is Java

Counted on 2026-12-26: 127 Java files with about 36,000 lines (2,351 of them `VeinImageSymbols.java`, which
`host/android/draw/symbols/make.py` writes), and 72 Blood files under `host/android` with about 5,600 lines, besides the
700 of `jvm/`. On Apple the host is nearly all Blood; on Android it is the other way round, for these reasons:

- **Android's views are Java classes that are subclassed.** Drawing (`onDraw`), touches (`onTouchEvent`,
  `onInterceptTouchEvent`), measuring and placing (`onMeasure`, `onLayout`), the keyboard (`onCreateInputConnection`),
  scrolling, insets, accessibility nodes and drag and drop are methods a view overrides. Blood cannot subclass a Java
  class, so each kind of view, with what it does, is a Java class. On Apple Blood makes classes at run time with
  `objc.Add`; JNI has nothing like it.
- **Listeners and callbacks are Java interfaces**: animators, gestures, text watchers, `OnBackInvokedCallback`, media,
  location, sensors, the web view's clients. Each needs a Java object.
- **A call from Blood to Java is costly and long to write**: a method looked up once, then a call through `JNIEnv`'s
  table, local references, and an exception checked after each. Work that makes many small calls, such as drawing a
  path, laying out text with spans or following a finger, is cheaper and shorter as one Java method that Blood calls
  once.

Blood still decides what is shown: the loop, reading operations, the node tree, which view a node gets and what it is
told, colors of both looks, units, timers and files. Java holds how each kind of view draws itself and answers the
finger and the keyboard. The core's classes:

| Java | Why it is Java |
|---|---|
| `VeinActivity` | an app needs an `Activity`: life, insets, configuration, the back gesture |
| `VeinBox` | a `ViewGroup` that lays out nothing: children stay in the frames the host gives; fill, border, corners, presses |
| `VeinText` | a `View` that draws a `StaticLayout` |
| `VeinScroll` | the system's `ScrollView` or `HorizontalScrollView` around a box of the content's size |
| `Vein` | the native methods the host registers, and the static methods it calls; text measuring beside `VeinText` |

Each part has Java classes of its own for its views, listeners and callbacks, named by the part (below), in the same
package; the host calls their static methods through `jvm`.

### Blood calls Java: `jvm`

`jvm` is to Android what `objc/` is to Apple. Blood calls through the function tables of `JNIEnv` with `@indirect`
calls; there is no C.

- At load, a part finds its classes and methods once: `jvm.class(c"io/github/atresnjo/vein/VeinSwitch")` (a global
  reference, kept), `jvm.static_method(cls, c"make", c"(I)Landroid/view/View;")`, `jvm.method(…)`. Keep them in a
  `jvm.Fixed` of the part, as `host.android.Java` keeps the core's (`host/android/api.blood`). Look classes up in `load`
  or in a native method: other threads only see the system's classes.
- Calls: `jvm.static_v(cls, m, [jvm.obj(view), jvm.int(n), jvm.float(x)][..])`, and `static_z`, `_i`, `_j`, `_f`, `_d`,
  `_o`; `call_*` for an object's methods; `jvm.new(cls, ctor, args)`. Each argument is a `jvalue`: `jvm.int`, `uint`,
  `long`, `float`, `double`, `bool`, `obj`.
- After each call `jvm.caught()` has run: an exception is written to the log, cleared, and the call answers zero. A
  part never leaves one pending.
- **References.** What a call answers is a local reference, good until the native method that Java called returns.
  The loop gives each operation its own `jvm.frame(32, …)`, and the measuring functions one of 8, so references do not
  pile up; a part that makes many in one go opens a frame of its own. To keep an object, `jvm.keep(o)` gives a
  `jvm.Global` for a state, and `jvm.let_go(g)` ends it. The core keeps each node's view so.
- **Texts** go as UTF-16: `jvm.string(utf8)` makes a `String` with `NewString`, and `jvm.words(s)` reads one back.
  `NewStringUTF` is never used: it takes modified UTF-8, which emoji break.
- **Arrays**: `jvm.bytes_at`, `bytes_of`, `ints_of`, `floats`, `floats_of`, `objects`, `set_at`.
- **State of the process**: `jvm.fixed("android.part.name")` for one value, `jvm.table("…")` for a row of values by
  number (slots), `jvm.buffer("…")` for bytes. They start as zeros and hold only `Copy` values. `jvm.first(name)` is
  `dispatch_once`.
- `host.log(text)` writes to the log under the tag `vein`; `jvm.halt(why)` ends the app, for a mistake of the host only.

### Java calls Blood: native methods and hooks

Java's events reach Blood through the native methods of `Vein`, which `host/android/main.blood` registers in
`JNI_OnLoad` with `RegisterNatives`. Each is a Blood closure that captures nothing, made into a C function by
`jvm.Natives`:

| Native | When |
|---|---|
| `begin(activity, root, files, density)` | the activity made its root view |
| `room(float[])` | the size, the safe area, dark, the font scale, the direction, the zone, the version or the density changed |
| `event(kind, slot, a, b, byte[])` | an event of a node, `EV_*` of `vein/runtime.blood`, as the Apple hosts send them; private, see below |
| `timer(id)`, `frame(nanos)` | a timer of `Vein.after`, a frame of the `Choreographer` |
| `back()` | the back gesture; true when the app took it |
| `life(what)` | resumed 1, paused 2, stopped 3, low on memory 4, asleep in the background 5, awake again 6 |

A part that needs a native method of its own declares it `static native` in its Java class and registers it in its
`load` with `jvm.register(cls, [jvm.native(c"name", c"(I)V", jvm.Natives.v_i({ env, _cls, n => heard(env, n) }))][..])`.
The closure begins with `jvm.enter(env)`. A missing shape goes into `jvm.Natives` (`jvm/natives.blood`).

### Which node hears an event

The runtime finds the node of an event by its slot alone, and a slot whose node went is given to another node by a
later batch. A view that outlives its node (one that plays its exit, a dialog still open, a copy or a request that ends
later) must not reach the node that has the slot by then. So Java never tells a slot by its number: the native `event`
is private, and `Vein.java` has four ways to it.

| Way | For | Heard while |
|---|---|---|
| `Vein.event(view, kind, a, b, body)` | a node's view, or a holder's `inside()`, telling as itself | the view is its node's: `make` or `mark` made it so, `remove` ends it, also for a view that stays to play its exit |
| `Vein.later(ticket, kind, a, b, body)` | a source, a request, a timer or another thread, which has no view of the node | the ticket's generation is the slot's |
| `Vein.reply(request, status, body)` | `EV_REPLY` | always: a request is no slot |
| `Vein.app(kind, body)` | an event of no node, such as `EV_WORK` | always |

A ticket is `Vein.ticket(slot)`, a `long` with the slot and its generation, taken when the node comes: in the source's
`start`, in a facet, in `set`. Never take one when it tells, as that would be the generation of whoever has the slot
then. `host/android/node.blood` ends a slot's generation (`Vein.went`) when its node goes, before its `gone` runs, and
when a source starts again with other arguments. A bare slot passed as a ticket is never one, so a mistake tells
nothing rather than the wrong node. All of it runs on the main thread: what tells from another thread posts first, as
`VeinSystem.emit` and `VeinMedia.emit` do.

What a node says while it leaves by its own doing, such as a sheet swiped away telling `EV_CLOSE` at the end of its
exit, is heard: its view is still its node's until Blood takes the node away. Motion's own events (2300, `VeinMotion`)
are Blood's and go by its pool, which forgets the slot of what leaves.

## Registering

A part registers what it handles in its `load`, with closures made by `host.android.Hooks` (`host/android/api.blood`);
`host/android/plug.blood` keeps them. Nothing has to be listed anywhere else.

| What | Register | It gets |
|---|---|---|
| a facet | `plug.on_facet(id, Hooks.facet({ slot, view, move r => … }))` | the bytes; empty ones when the node lost it |
| a kind's view | `plug.on_kind(kind, Hooks.kind({ slot, kind => view }))` | its view; also sheets, overlays, windows |
| a kind's text, value | `plug.on_text(kind, Hooks.text(…))`, `plug.on_value(kind, Hooks.value(…))` | `OP_TEXT` as a `host.Text`, `OP_VALUE` |
| a component | `plug.on_native(name, plug.Component { made, set, size, gone })` | `made`: its view; `set`: all arguments each time; `size`: its natural size, `vein.pack`ed, for `vein_host_measure_native`; `gone` |
| a service | `plug.on_call(name, Hooks.call({ request, move r => … }))` | answered once, on the main thread, with `loop.reply(request, status, body)`; request 0 wants none |
| a source | `plug.on_source(name, plug.Source { start, gone })` | reports with `loop.emit(slot, code, b, body)`; stops in `gone` |
| the back gesture | `plug.on_back(Hooks.back({ => took }))` | first; false lets the activity do what Android does |
| after a batch | `plug.after_commit(Hooks.slot(…), slot)` | children exist and frames are set |
| every frame | `time.want_frames(key, Hooks.tick({ nanos => … }))`, `stop_frames(key)` | the `Choreographer`'s time |
| motion (A6 alone) | `plug.on_frame(Hooks.frame(…))`, `plug.on_paint(Hooks.slot(…))`, `plug.on_remove(Hooks.slot(…))` | a frame before it changes (true: motion draws it), a paint once applied, a node before it goes |

Ids, names and codes are those of the Apple hosts: read the iOS file that registers the same thing (`grep -rn
'VeinOnFacet(170' host/ios host/shared`) for its bytes and its behaviour.

**What nobody handles never crashes.** `plug.not_yet(what)` writes `vein: not on Android yet: <what>` once per name and
goes on: a facet does nothing, a component or kind is an empty box (a sheet, an overlay or a window is a box that is not
shown, so that what is in it has a place), a service answers status 127, a source never reports, an operation of the
app (running a program, picking a folder, watching folders) answers as the Mac answers a cancel. A part calls `not_yet`
for the parts of a facet it does not do yet.

## Threads and lifetime

- Everything runs on Android's main thread: Java calls the natives there, and Blood answers there. `vein_send` runs
  inside a native method, and `vein/layout.blood` measures text through the host while it does. Views are touched on
  the main thread only.
- Work on another thread gets its `JNIEnv` with `jvm.attach()` and gives it back with `jvm.detach()`; its result goes
  back by Java's `Handler` (a static method that posts to the main looper, then a native method). States are not locked.
- Events that come while a batch is applied, from listeners that Java calls during an operation, wait in the batch and
  go with the next round. That is safe for slots: the runtime gives a slot that went to another node only in the diff
  after the next round's events were routed.
- A node that goes (`OP_REMOVE`): Java takes its view out and answers the slots of every view inside it (`Vein.remove`,
  which knows the slots of the views it made and of those a part `mark`ed); each slot's generation ends (`Vein.went`), its
  `gone` runs (its component's or source's), then its global reference ends. A part that keeps something per slot drops it in its `gone`.
- Timers and frames stop with their nodes; `every` and `life` show how (`host/android/time.blood`).
- A trap in the app's Blood ends the app, after the log says which; it would go on with zeros, as on Apple.

### In the background

iOS suspends an app soon after it leaves the front, unless it holds something that goes on. Android lets its process run
on, so the host rests by itself: `VeinLife` knows whether the activity is in front (from `onStart` to `onStop`, so also
beside another app or floating) and what holds the app awake. On return all goes on where it was.

| What | In the background |
|---|---|
| frames (motion, `time.want_frames`, whole-window shaders) | none, also while something holds the app awake |
| `every` | waits while nothing holds the app awake; one that was due is heard once on return, as an iOS timer is |
| a web page | its timers and its own sound pause (`onPause`, `pauseTimers`) |
| `video`, `audio` | goes on for one the app lets play there, and holds the app awake with its service; others pause |
| the floating window | goes on; closed by the user, its video pauses |
| `recorder` | pauses and goes on in the same file; with `FOREGROUND_SERVICE_MICROPHONE` in `MANIFEST` it records on, with a service and its notice, and holds the app awake |
| `follow_location` | rests; with `ACCESS_BACKGROUND_LOCATION` in `MANIFEST`, and allowed by the user, it goes on and holds the app awake. `locate` ends what it began |
| the map's own dot | rests |
| motion sensors | rest while nothing holds the app awake |
| the camera | is given up, and taken again on return |
| the `work` thread, requests, `Cmds.after`, notices | go on for as long as Android leaves the process |

A part that has something to rest registers a `VeinLife.Life` with `VeinLife.on` (kept weakly): `life(front)` and
`awake(on)`. What must go on calls `VeinLife.hold(who, true)`, and `false` when it is over.

## Nodes and views

| Kind | Android view | Owner |
|---|---|---|
| `K_BOX`, `K_MATERIAL` (a box for now), the root | `VeinBox` | core |
| `K_TEXT` | `VeinText`, a `ViewGroup` that draws its words and holds the views among them | A1 |
| `K_SCROLL` | `VeinScroll` | core |
| `K_NATIVE` | the component's view, or an empty box | its part |
| `K_LISTEN` | none | core |
| `K_FIELD`, `K_AREA` | `VeinField`, `VeinArea`: `EditText`s with one `VeinFieldEntry` each | A1 |
| `K_BUTTON`, `K_SWITCH`, `K_SEGMENTS`, `K_SPINNER`, `K_TABS` | `Button`, `Switch`, a row of segments, `ProgressBar`, a bottom bar, each in a `VeinControl` | A2 |
| `K_ICON`, `K_CANVAS` | `VeinImageSymbol`, `VeinDraw`: `View`s that draw | A3 |
| `K_SHEET`, `K_OVERLAY`, `K_WINDOW`, `K_COMMAND`, `K_MENU_ITEM` | a bottom sheet, a layer above the root, the one window, menus | A5 |

## Layout, density and safe areas

- Blood speaks points, y down, each frame from the top left of its parent's inside. **A point is Android's `dp`**: pixels
  are points times `DisplayMetrics.density`. The host turns frames into pixels, rounding each edge by itself so that boxes
  side by side meet (`host.android.node.px`), and Java places the view at once with `measure` and `layout`; Android lays
  out nothing (`VeinBox.place`, `onLayout` only repeats the frames).
- The root view fills the window, **edge to edge**: the app draws under the status bar, the navigation bar and the cutout,
  and is told the safe area, as on an iPhone. The safe area is the system bars and the cutout, and at the bottom the
  keyboard when it is higher (`WindowInsets.Type.ime()`, `adjustResize`). The bars' icons follow light and dark.
- `room` sends pixels; `host/android/env.blood` writes the environment's bytes in points, with platform 4, and last the
  density, which only this host tells.
- **Another display size** while the app runs is another density: the activity stays (`density` is in `configChanges`),
  and what was turned into pixels is stale also where its points are the same. `vein/runtime.blood` then forgets what it
  measured and says every length again: frames, fills, texts, sizes of content, the arguments of components, and the
  facets of `has_length` in `vein/diff.blood`; scroll views and zooms are put back to their place in points. It creates
  nothing, and does not repeat the facets that ask for something once. **A new facet whose handler multiplies by the
  density belongs in `has_length`**; one that Java keeps in points and multiplies when it draws does not.
  Before that `VeinActivity.resized` has every view laid out and drawn again and closes the row whose actions show;
  motion sends its poses again and filters are made again (`host.android.env.read`). A part that keeps pixels of its own
  makes them again in `onConfigurationChanged`, or when it is set in another density: the bars, a map, a field's caret
  and room, the rich text editor, which asks for all its words again, the code editor and the terminal. A page, a sheet
  and a window tell their size again.
- Android's children clip by default; Vein's do not, as on Apple (`setClipChildren(false)`). A box clips with facet 206,
  and at its rounded corners unless it casts a shadow (`setClipToOutline`).

## Text and its measuring

- **One layout measures and draws.** Every text goes through `VeinTextSet.build`, which makes its words into spans on
  one string, and `VeinTextSet.lay`, a `StaticLayout` (no padding, simple breaks, no hyphens). `vein_host_measure`,
  `vein_host_measure_words` and `vein_host_measure_base` build and lay out the same way `VeinText` does when it draws,
  and answer pixels, which the host turns into points and rounds up.
- **A text that surely fits one line is not laid out for its height** (`Sizes.one_line` in `vein/layout.blood`):
  `vein_host_char` tells the width of a character and, for 0, how high a line of the font is, both by the same layout. All
  lines of a font are equally high here: the `StaticLayout` is not told to grow for letters that another font lends.
- **The bytes go to Java as Blood wrote them**: the UTF-8 of the text, the runs of `View.words` (with a `Type` that says
  so) or the bolder spans of plain text (28 bytes each), and the `Type` of facet 10. Java reads them in
  `VeinTextSet.In`. Before they go, `host/android/text.blood` resolves every color in them for both looks (`both`), so
  Java swaps colors by itself when the look turns, without asking Blood. A byte offset becomes a place in the string
  through the map `VeinTextSet.decode` makes; `bytesBefore` and `charsAt` go between both for fields.
- Size 0 is Android's body text, **16 points times the user's font scale** (`Configuration.fontScale`); other sizes are
  points, as on Apple. A `Type` with `max_scale` multiplies its sizes by its own scale instead. `Env.text_scale` tells
  the app the scale.
- **A `Type`**: families (below), italic, line height (`LineHeight`, every line that tall with its letters in the
  middle; in text of size 0 it grows with the user's font scale as the letters do), spacing (`setLetterSpacing` in ems),
  tabular and old digits and small caps (font features `tnum`, `onum`, `smcp`), lines under and through (`Rule`, drawn
  by `VeinText`: solid, double, dotted, dashed, thick, in their color, thickness and distance), letters (upper, lower,
  title, when that keeps the length), the cut (`TruncateAt` END, and START or MIDDLE on one line; none for `Clip`),
  justified (Android 8 and later), reading direction, shrinking (drawn smaller, down to `shrink`, before anything is
  cut: the layout at a wider width and the canvas scaled), selectable, the selection's color, the shadow
  (`setShadowLayer`).
- **A run**: colors, a box behind the letters with its corners (`Box`, as tall as the run's font), size, weight, mono,
  family, italic, spacing, lines, rise (`Rise`, which also grows its line), a picture, a view among the words, a link.
- **Links**: a text with links takes touches on them only (6 points of slop) and tells `ON_LINK` (11) with the name;
  anywhere else the touch is for what is behind it.
- **Views among words**: `Room` leaves their room; `vein_host_stand` and `vein_host_place` tell Blood where they go, by
  `Sits`. The views are children of the `VeinText`; one cut off is hidden (facet 630 says which is which).
- **Pictures among words** (`Run.picture`) are `VeinTextPictures`' own: from the web, a file, the app's assets or bytes,
  decoded off the main thread, kept for all texts in 32 MB; the text hears `ON_ATTACHED` (6301) when one is there, and
  one that failed is asked for again after half a minute. A picture of width 0 takes its own shape once it has loaded.
- **Cut** (facet 170): after drawing, whether the words were cut off or ran past the room, `ON_CUT` (2700) when that
  changes.
- **Fonts of the app**: every `.ttf`, `.otf` and `.ttc` under `assets/fonts` (the app's `fonts/` folder), known by the
  family inside the file (OpenType's `name`, weight and slant from `OS/2`), and those `Cmds.add_font` hands over
  (written to the app's cache, status 1 when the bytes are no font). `serif`, `monospace`, `sans-serif`, `system-ui`,
  `ui-rounded`, `cursive` are the system's, and any other name the system knows. A list falls back from one family to
  the next on Android 10 and later (`CustomFallbackBuilder`), the system's at the end; on Android 9 the first family it
  has is used. `Cmds.font` (`vein_host_font`) sets the families of text that names none, also for the core's plain
  paints (`Vein.paintFor`).

## Selecting text

`VeinTextSelect` selects texts nobody types in: a text whose `Type` is `selectable`, and the texts of a view that select
together (680, `select_together`; 530 and 531, the text view of base/md_view.blood). It hears every touch of the
activity first (`VeinActivity.dispatchTouchEvent`). A long press on such a text selects the word under it and the
finger then moves the end; whatever had the touch hears that it was cancelled. Two handles (`VeinTextHandle`, the
theme's drawables in popup windows) move either end, from one text to the next in reading order, and the system's
floating toolbar has Copy and Select all. Copy joins texts with a line break, and a view among words is the words it
stands for. A text view hears `6300` with the parts of its texts that are selected, as on iOS. A touch anywhere ends
the selection.

## Fields and areas

`VeinField` and `VeinArea` are `EditText`s; what they do is `VeinFieldEntry`'s.

- **The value is the app's.** Typing sends `EV_TEXT` with the whole text; what the app answers is written back while
  the edit is over, changing only what differs and keeping the caret, and never while an input method composes: then it
  waits until the composition ends. Return is `Input.enter`'s: a field submits (`EV_SUBMIT`) and, with `Auto` or
  `Leave`, gives up the focus; an area breaks the line unless it submits, and Shift or Alt with Return still breaks it.
- **`Input`** (171): keyboards (text, e-mail, URL, digits, decimal, signed numbers, phone; `Ascii` forces an ASCII
  keyboard), the action key, capitals, corrections (none for a password that shows), autofill hints for `fill`, the
  longest text in code points (cut between characters, never inside one, and what an input method composed is cut from
  before the caret once it is done), read only (selected and copied, no keyboard, no changes), secure, select all on
  focus, the caret hidden or in a color, the selection's color, the handles' tint and the placeholder's color (Android 10
  and later for caret and handles). Without `plain` a field has the system's look, a filled shape with rounded corners,
  14 points of room at its sides; `OP_PAINT` paints over it.
- **Selection** (172) is made after the batch, once the value is shown and the field has the focus. **What it hears**
  (173): the caret (`ON_CARET`, bytes, its place and height in points, and the width), pastes of files and pictures
  (`ON_PASTE` with the path of a copy in the cache; from Android 12 through `OnReceiveContentListener`), editing
  (`ON_EDIT`) and composing (`ON_COMPOSE`). Focus is also `ON_FOCUS`.
- The input method never goes full screen and never shows its own box (`IME_FLAG_NO_EXTRACT_UI`, `NO_FULLSCREEN`).
- **For other editors** (A9): `VeinFieldConnection` wraps any `InputConnection` and tells of each change of what is
  composed and of Return; `VeinFieldEntry` is the whole of a field for any `EditText`; a view that draws its own text
  takes part in selecting by being a `VeinText`, or can use `VeinTextHandle` and the toolbar of `VeinTextSelect`.

## Touch, scrolling, keyboard and back

- **Presses, drags and scrolling** are A6's: see [motion and gestures](#motion-and-gestures-a6). Without A6 a box
  with `F_TAP`, `F_DOUBLE` or `F_PRESS` takes the touch itself (`VeinBox.onTouchEvent`) and a scroll view is the system's
  own (`VeinScroll`).
- **The keyboard**: the safe area grows by it (the core). The source `mobile.keyboard` tells its height in points over
  the bottom of the window, and from Android 11 the seconds it moves (`WindowInsetsAnimation`); before that, at once.
- **Keys of a hardware keyboard** (facets 4 and 400): `VeinActivity.dispatchKeyEvent` gives each key to the nearest
  node from the view with the focus outward that takes its chord, before the focused view, as `ON_KEY` and
  `ON_KEY_UP`; a field keeps its letters, the arrows along its line, deleting, Return and its shortcuts. A box that takes
  `text` and `delete` brings up the keyboard on the screen when it has the focus and hears what is typed as `text:…`
  and `delete`; facet 300 makes that keyboard a pad of digits (`VeinBox.onCreateInputConnection`).
- **Back**: before Android 13, `onBackPressed` asks Blood (`back()`), where A5 registered with `plug.on_back`; when
  nothing takes it, Android does its own. From 13 on (the manifest has `enableOnBackInvokedCallback`) A5's
  `VeinNavBack` registers a callback only while something takes the gesture, so that Android shows its own preview of
  going home otherwise; from 14 on the top page or sheet follows the finger. See [navigation](#navigation-sheets-overlays-and-menus-a5).

## Navigation, sheets, overlays and menus (A5)

One activity, and Vein's own navigation inside it: Android has no navigation controllers outside Jetpack, so A5 writes
them (`host/android/nav/*.blood`, `VeinNav*`, `VeinSheet`, `VeinMenu*`), in Material 3's look, with the system's
widgets where it has them (`Toolbar`, `PopupMenu`, `SearchView`). Blood reads the bytes and resolves colors; Java does
the views, their layout, touches and motion.

| Vein | Android |
|---|---|
| `navstack`, `navpage` | pages in a stack under a top app bar (the system's `Toolbar`: back arrow, title, items, overflow), 64 dp or 112 dp with `large`; a bottom bar when the page has a toolbar. `Move.Default` is Android's shared axis, `Slide` a slide over the page below, `Fade`, `Shared` a container transform from the element with the same key (facet 460), `None` |
| `navtabs`, `navtab` | Material's navigation bar at the bottom; a navigation rail at the side from 600 dp across; badges, disabled tabs; the chosen tab fades through |
| `navsplit`, `navcolumn` | list and detail side by side from 600 dp across, the sidebar beside a content column from 1000; narrower, the front column alone, and back goes to the column before it |
| `navtoolbar`, `navitem` | in a page, the stack's bars; outside, a row of its own. Buttons are menu items of the bar, menus its submenus, segments Material's segmented buttons, search a `SearchView` |
| `K_SHEET`, facet 150 | a bottom sheet: detents, drag handle, corners (28 dp), scrim, undimmed detents, dragging with the throw, `block` asking, `cover`, `form` centered from 600 dp; the room inside (`ON_SHEET_SIZE`) shrinks with the keyboard |
| `K_OVERLAY`, facets 9, 411 | the layer above everything: placed against the anchor, the pointer, the middle or an edge, flipping, following the anchor every frame, swiped to its edge, a modal backdrop that hides what is under it from TalkBack |
| `K_MENU_ITEM` | a long press, or the mouse's other button, opens the entries in a `PopupMenu` at the finger |
| `K_COMMAND` | a shortcut of a hardware keyboard (Command is Ctrl or Meta); Android has no menu bar |
| `K_WINDOW`, facets 17, 470, 231, 410, 420 | a full screen page with its title and a close button; 231's `secret` is `FLAG_SECURE`; 410 reports a node's extent, 420 its direction |
| `share` | a button with the share glyph or its title, and Android's share sheet |

How it is built, for the other parts:

- **Holders.** A sheet, an overlay, a window, a page and the containers are `Vein.Holder`s (core): their node's
  children go into `inside()`, a `VeinBox`, which also takes the node's paint; Blood's frame goes to `frame()`, and the
  holder places itself. `Vein.order` leaves views that are not in the group alone, and `Vein.known(view)` tells a part
  `remove` from `order`. What the `inside()` tells, a tap on the sheet's box, is the holder's node's (`Vein.mark`).
- **Layers.** Sheets and windows live in one layer, overlays in one above it, both beside the root in the activity's
  content (`VeinNavLayer`). A layer takes only the touches its holders take. The overlays' layer sees where every touch
  goes down: `VeinNavLayer.touchX`, `touchY`, in pixels of the window.
- **Rooms.** A page, a tab or a column tells Blood its size and safe area (`ON_NAV_SIZE`): the room it is in, or the
  window's, and the bars of what holds it. The keyboard counts to the bottom; bars at the bottom stand on the
  navigation bar and the keyboard goes over them.
- **After a batch** Java hears `VeinNav.committed` once (from `host.android.nav.touch`), and rooms are told after what
  runs now (`VeinNav.changed`), never in a layout pass.
- **Leaving.** A page, sheet, overlay or window Blood takes away stays drawn until it has moved out
  (`startViewTransition`); its slots are gone at once, and it takes no touches.
- **Back**, front first: the top overlay that listens to it (`ON_DISMISS` with `GONE_ESCAPE`); in the sheet or window
  on top, or else the app, the innermost stack that can go back (`ON_NAV_POP`, or `ON_NAV_BACK`), columns collapsed past
  the first, tabs past the first (Android's way: back to the first tab); then the sheet (closes, or asks) or window (asks);
  last a node of the app that takes Escape (facet 4), as a key would find it from the view with the focus outward, or
  with no focus the outermost such node, so that one deep in a page that only hears the key does not keep the gesture.
  It hears Escape, and the focus leaves it. The Gallery's bar takes Escape on a phone to go to the list of pages.
  Escape on a hardware keyboard does the same for overlays, sheets and windows.
- **Motion** (agreed with A6): A5 moves what it holds itself: pages between each other and the back gesture's preview,
  tabs fading through, columns sliding, sheets coming, resting, following the finger and going, overlays fading in and
  out and flying off when swiped, windows coming and going. It moves the holders, never the nodes inside, and uses
  `ValueAnimator`, so Android's animation scale and "Remove animations" apply, as A6's Reduce Motion should. Frames,
  presence and the motion facets of nodes, also inside a sheet or overlay, are A6's.
- **Looks.** The activity's theme is the dark `Theme.Material`; A5 makes its system widgets on a context of
  `Theme.DeviceDefault` light or dark by the look, and makes bars again when the look turns.
- **Context menus** need the owner's long click: `VeinBox` calls a long click listener after a long press (core).
  A part that sets an `OnLongClickListener` on a box takes its menu away.
- **Buttons and symbols**: the bars use the system's `Toolbar` and A5's own buttons, not A2's. A5 draws some 30 glyphs
  itself (`VeinNavIcons`: back, close, more, menu, search, plus, check, share, trash, house, gear, person, star, heart,
  bell, list, grid, folder, calendar, mail, pencil, clock, info, photo, chat, chevrons, filter, refresh), found by the
  names of SF Symbols and Material's icons, for names A3's symbols do not have: `VeinNavIcons.named` asks those first. An
  item whose symbol neither knows shows its title.

What Android has no counterpart for, and what A5 does instead:

- iOS's large title that shrinks into the bar as the page scrolls: a medium top app bar, 112 dp, that stays; its scroll
  view does not keep clear by itself, so the safe area's top is the bar. Material's color change when the content
  scrolls under the bar is there; `Bar.ClearAtTop` follows it.
- The line under the bar (`Page.line`): Material has none. Back titles: Android's back arrow has no text (TalkBack
  says it). `Stack.pop_on_swipe` only turns the back gesture's preview off: the gesture itself is the system's.
- UIKit's zoom that a pinch follows: the container transform runs by itself.
- iOS 26's glass, `Tabs.minimize`, `Item.alone`, the search tab (an ordinary tab here), the iPad's tab sidebar (the
  rail stands in), the Mac's sidebar and tracking items, and showing or hiding a split view's sidebar by hand
  (`SplitChange.Sidebar` is never reported).
- Menus: one level of submenus; one deeper is a section. A mixed entry shows a check; a subtitle follows the title.
- Overlays' `material`: nothing in a window can blur what is under a view, so it is a translucent surface. `detach`
  means nothing in one window.
- Windows: Android shows the app in one window; size, least size, `fixed`, `floating` and what the user may do with a
  window (470) mean nothing; of 231 only `secret`.
- Commands: no menu bar, and Android's list of shortcuts (Meta and /) does not show them.

## Light and dark

- `uiMode`'s night bit is `Env.dark`. Each color of the app is a pair; the host picks one when it applies an operation
  (`host/android/color.blood`). When the look changes, every fill, border and text the host painted takes its other
  color (`host.android.node.recolor`); a part that resolved a color keeps the pair and does the same.
- The system colors 1 to 14 are Material's baseline in light and dark. From Android 12 they are the user's own colors
  (A4, `host/android/system/colors.blood`): from Android 14 the roles Android names (`system_primary_light`,
  `system_on_surface_dark`…), on 12 and 13 the tones of the palettes that Material 3 gives those roles. Red, green,
  orange and blue stay Material's. When the user picks other colors, every view takes them as for light and dark. Mixed colors of `plot/color.blood` are mixed
  in OKLab, as on Apple.

## Rotation, and when Android ends the process

- The activity keeps its views through turns, size changes, the display size, the look, the font scale and the language: its manifest
  names them in `configChanges`. It only tells Blood the new room, and the app lays itself out again.
- Should Android make another activity all the same (a second launch after the first one ended, with the process still
  there), the new one takes the views over: they are made on a `MutableContextWrapper` that follows the activity.
- **When Android ends the process** in the background, the next start is a new start: `init` runs, and what the app
  keeps it keeps with `c.save` and `c.load`, in the app's own folder (`Context.getFilesDir`), written whole or not at all.
  The activity's saved state (`onSaveInstanceState`) is not used. The `life` source tells the app when it goes to the
  background, the moment to save.

## System controls (A2)

`host/android/controls/` reads the arguments of `native/*.blood` and hands them to one Java class each, all
`VeinControl*`. A control is a view of its own that holds the system's widget (`VeinControl.inner`) in the frame Blood
gives it.

| Component or kind | What it is on Android |
|---|---|
| `button`, `K_BUTTON` | the system's `Button` or `ImageButton`: filled, tonal, borderless or in a circle by its look; loading shows a small `ProgressBar`; on/off by its fill |
| `button_menu` | the same with a second button beside it for the menu, which a long press on the first opens too |
| `popup`, `pulldown` | the system's spinner look with the chosen entry, or a button; both open a `PopupMenu`, the chosen entry checked |
| `path` | a borderless button with the last part of the path and a menu of the folders around it |
| `font` | a button with the family, and a dialog with Android's families, each in its own face |
| `checkbox`, `radio`, `switch`, `K_SWITCH` | `CheckBox`, `RadioButton`, `Switch`; a mixed checkbox shows a dash |
| `slider`, `stepper` | `SeekBar`; minus and plus in one pill, repeating while held, which TalkBack calls Decrement and Increment |
| `progress`, `spinner`, `gauge`, `K_SPINNER` | `ProgressBar`, running without end while the amount is unknown; a gauge is the bar in the color of its level, or stars |
| `pages` | a row of dots; a press on either side, or a swipe, asks for the next page |
| `segmented`, `K_SEGMENTS`, `K_TABS` | Material's outlined row of segments, and its bar at the bottom of an app, both put together here: the platform has neither |
| `wheel` | `NumberPicker` with the titles |
| `combo`, `search`, `tokens` | `AutoCompleteTextView` with a button for the whole list, `SearchView`, chips in front of an `EditText` |
| `date` | compact: buttons that open the system's dialogs; graphical: `DatePicker` and `TimePicker`; wheels: the older `DatePicker`, and `NumberPicker`s for times, months and durations |
| `color` | a round swatch that opens a dialog with a bar each for hue, saturation, brightness and opacity |
| `form`, `section`, `row`, `disclosure` | a ground, a rounded group with lines between its rows, a row as Android's settings have it, a row whose mark turns |
| `refresh` | no view to see: the scroll view around it is pulled to refresh, by A6's spinner in the control's color |
| `held` | a box whose content opens a menu by a long press or the mouse's other button, through A5's `VeinMenu` |
| `keyboard_bar` | a box over the app and its sheets that stands on the keyboard, or at the bottom with a hardware keyboard |

How it works, for the other parts:

- **The app's value.** A control shows what the app says. What the user does is reported, and the control goes back to
  the app's value until the app says otherwise; a slider under a finger waits for the finger. Listeners keep quiet while
  the host writes (`hush`). A field does not write into a word that an input method is composing; it waits, as A1's do.
- **Looks.** Widgets are made on `VeinControl.themed()`, `Theme.DeviceDefault` light or dark by the look (A5's
  `VeinNav.dark`), so they have the user's colors from Android 12. Android resolves a theme's colors once, so when the
  look, the size of text or the language changes, each control makes its widget anew and shows its value again
  (`VeinControl.stale`, called by `VeinActivity.looks`). Another class that wants this implements `VeinControlLook` and
  calls `VeinControl.looks(this)`.
- **Sizes.** `vein_host_measure_native` asks a spare control of each component, set up like the real one, for its
  natural size (`host.android.controls.fit`, `VeinControl.fitted`).
- **Paint.** A control gets its node's paint through `Vein.Painted` (core); `View.button` picks its look by it.
- **Menus** are read and opened by A5's `VeinNavBar.entries`; `VeinControlMenu` adds the chosen entry and menus of
  texts.
- **A finger.** A control says which ways it drags something of its own (`drags`): a slider sideways, a wheel up and
  down. `VeinGesture.took` tells the gestures, and A6's scroll views and swiping rows, A5's sheets and drawers and boxes
  that drag leave it those ways; the other ways they take the finger from it as from a box. A widget that keeps every
  way as the finger goes down (a `NumberPicker` does) keeps only those (`VeinControl.requestDisallowInterceptTouchEvent`). A long press that a part
  times itself takes the finger with `VeinGesture.finger()` and `takes(finger)`, as `held` does: the views hear a
  cancel.
- **The focus** of a control is its widget's or its field's (`requestFocus` hands it on). For the app it is the node's:
  facet 3, `ON_FOCUS` and the focus inside a container work as for a box, and Tab passes a control that is no stop.
- **Symbols.** `VeinControl.symbol` asks `VeinControl.symbols` first, A3's symbols by the names of SF Symbols;
  then the glyphs of `VeinControlIcon` and A5's `VeinNavIcons`. A symbol nobody draws shows its label.
- **A8** finds the widget in `VeinControl.inner`: labels and states of the system's widgets are there already, segments,
  dots and wheels say theirs themselves. A label or role from facet 2 has to go to `inner`, not to the control.
- **`Vein.above`** is how much a bar on the keyboard adds to the bottom, in pixels: the safe area, A5's rooms and A1's
  keyboard source count it.

### What Android has no counterpart for, in A2

- **Glass**: a glass button is the ordinary one. The Mac's help and disclosure buttons are a question mark and a
  chevron.
- **A picker of colors**: the dialog is Vein's own, and every look of the well (`color`'s second argument) is the
  swatch.
- **A picker of fonts**: Android gives apps no list of the device's families, so the dialog has the eleven that every
  Android has by name (`sans-serif`, `serif`, `monospace` and so on). The size cannot be picked in it: the app gets back
  its own.
- **A date's tint** colors the text of the compact look only: the calendar, the clock and the wheels take the theme's.
  Wheels show in the theme's own size; seconds only for a duration.
- **The tint of a wheel** needs Android 10, and so does the tint of a field's caret.
- **`held` lifts no preview** of what was pressed, as iOS does: the menu opens at the finger, as Android's do.
- **Menus**: small entries side by side are ordinary entries, a mixed entry shows a check, and submenus below the first
  level are sections (A5's reading).
- **Tokens** are chips made by Return or a comma, without the list of suggestions a Mac shows.
- **Segments of `View.segments`** with a symbol and a title show the symbol; the title is its tooltip, as on an iPhone.
- **`refresh`** shows no text; the pull is the scroll view's own.
- **Everything else listed for A2 is written.** `name`, once in the list of components, is no component of Vein.

### What has not been tried, in A2

All of it: nothing has run. In particular: how each control looks beside Material's own, light, dark and with the user's
colors, and on makers' themes (Samsung's `DeviceDefault`); whether natural sizes fit their texts at large font sizes;
controls made anew when the look turns while a menu, a dialog or the keyboard is open; the old `DatePicker` on wheels;
the parts of `SearchView`, found by their names; the suggestions of a combo box while the app writes back; chips deleted
by different keyboards; sliders, wheels and switches in lists, sheets and swiping rows; `held` over buttons, links,
fields and lists that lift; the bar on the keyboard while the keyboard moves, over a sheet, and with a hardware
keyboard; pull to refresh by the component; Tab and the focus of date pickers and segments; TalkBack on all of them.

## System services (A4)

`host/android/system/system.blood` registers every service, source and facet of A4 and hands each to `VeinSystem` as it
is: the name, the request or slot, and the argument bytes. Java reads them in the order system/*.blood wrote them
(`VeinSystem.In`), does the work, and answers through `Vein.event` (`EV_REPLY`, `EV_CUSTOM`) in the bytes
system/*.blood reads (`VeinSystem.Out`). These services are Android's Java with callbacks on threads, so Java does them;
Blood keeps the registry, `work`, the user's colors and the tickets other parts are answered by. Work that waits runs
away from the main thread: requests on a pool (`VeinSystem.net`), files one after the other on one thread
(`VeinSystem.disk`), the Keystore on one, the app's jobs on one; answers are posted to the main thread.

| What | How |
|---|---|
| files (`VeinSystemDisk`) | plain paths in `getFilesDir`, `cache:`, `temp:` (in the cache), `documents:` (`getExternalFilesDir(DOCUMENTS)`, which the Files app and a computer see), `app:` (assets, read only); whole paths; `content:` addresses the user picked, and `…/tree/…/name` in a picked folder; writes whole or not at all; `file.watch` by `FileObserver` on the file and its folder |
| pick, save, share (`VeinSystemShare`) | the document picker (`OPEN_DOCUMENT`, `OPEN_DOCUMENT_TREE`, `CREATE_DOCUMENT`), grants kept with `keep` and given back; the share sheet (`ACTION_SEND`) with the app's files as `content:` addresses of `VeinSystemFiles`, answered with the package the user chose or as cancelled |
| clipboard | text, HTML, a picture and data of a kind of the app's own as items of one clip (pictures and data as files of the cache behind `VeinSystemFiles`), files as addresses; the state from the clip's description, which reads nothing and shows no notice |
| settings, secrets, biometry (`VeinSystemSecret`) | settings in `SharedPreferences`; secrets encrypted by keys of the Android Keystore: `Unlocked` AES that works only while unlocked, `Started` AES, `Owner` RSA whose private half needs a finger, a face or (from Android 11) the device's code each time, wrapping an AES key per secret so that keeping asks nothing; `BiometricPrompt` |
| HTTP, events (`VeinSystemWeb`) | `HttpURLConnection` with the system's TLS and proxies, redirects followed here so that `Authorization` and cookies stay with their server, one cookie jar while the app runs, `HttpResponseCache` of 32 MB; `fetching` holds the network back while 1 MB waits for the app; server-sent events with `Last-Event-ID` and `retry` |
| WebSocket, TCP (`VeinSystemSocket`) | RFC 6455 written on `Socket` and the system's `SSLSocketFactory` (host name checked), pings as asked; TCP reads the next bytes once the app heard the last, at most 32 connections |
| network, power, locale, i18n (`VeinSystemState`) | `ConnectivityManager`'s default network and Data Saver; the battery, Battery Saver and the thermal status; the 24-hour setting, ICU's week, units and signs, the zone and `LocaleList`; the app's texts from `assets/locales.bin` |
| notices (`VeinSystemNotice`) | channels for sounds and quiet ones; later and again by `AlarmManager` (exact when allowed, else inexact), kept so that `VeinSystemAlarm` shows them without the app and `VeinSystemBoot` plans them again after a restart; buttons that open the app or not, with a reply field; taps wait for a view as on iOS |
| the app (`VeinSystemApp`) | `about`, `open`, links of `SCHEMES` (`onNewIntent`, the launch's intent), `appear` (VeinActivity asks the look), haptics by `performHapticFeedback`, the bars, turning, staying awake, the app's page in the settings, Custom Tabs for `mobile.browse` (an intent, no library), `locale.dates` by ICU |
| drop and drag out (`VeinSystemDrop`) | facet 13 by `OnDragListener` (dropped files are copies in the cache, as on iOS), facet 230 by `startDragAndDrop` after a long press, between apps side by side |
| monitor (`VeinSystemMonitor`) | the log once a second, as on iOS, from the window's `FrameMetrics` |
| work | one thread calls the app's `vein_send` without an app through the native `labor` (host/android/system/work.blood) |

**For other parts.**

- Pictures from the web (A3): Java `VeinSystemWeb.load(url, headers, patienceMs, Loaded)` answers on the thread that
  loaded, where a picture can be decoded; Blood `host.android.system.web.load(url, headers, tag, then)`.
- Permissions and results (A7): Java `VeinSystemAsk.allowed`, `ask` and `start`, answered once on the main thread;
  Blood `host.android.system.ask.allowed`, `permissions` and `activity`. States are mobile/permission.blood's `Allowed`.
- Files another app writes, as a camera's photo: `VeinSystemFiles.output(context, name)` gives a file and its address;
  `uriFor(context, file)` the address of any file of the app's.
- Facet 230 hears the view's touches through `VeinGesture.beside(view, detector::onTouchEvent)`: the view's touch
  listener is A6's `VeinGesture`, which hands every touch to the drag's detector as well, and starts the drag after a
  long press. A box or scroll view hears them in `dispatchTouchEvent`, those a view inside it takes too; the dock's
  tabs are heard so.
- Blood that waits for Java: `host.android.system.ticket(code, tag)`, where `code` is a `Hooks.facet`; Java answers with
  `VeinSystem.hand(ticket, bytes, object)`.

**What it needs of the core:** `jvm.Natives` has `v_ioo` and `j_ij`; `host.android.color.argb` takes
the user's colors for the system colors (`color.own`); `VeinActivity` asks `VeinSystemApp.dark` for the look, and hands
`onNewIntent` and each new activity to `VeinSystemApp`; tools/android/vein.sh writes A4's permissions, provider and
receivers into the manifest.

## Motion and gestures (A6)

`host/android/motion/` and `VeinMotion`, `VeinGesture`, `VeinGestureScroll`. Written and built, never run.

| File | What |
|---|---|
| `clock.blood` | curves, springs (as the Windows host has them: a spring of `a` seconds with a bounce `b`), the user's animation speed, `Number` |
| `moves.blood` | the motion of a node: frames, transform, colors and opacity travelling (6, 7, `Style.animate`), presence (11), shared elements (130), settled (131, event 2300), backdrop share (412), skew (613), hidden back (614), exits |
| `drive.blood` | drives by the clock, a scroll view or a drag (15), glides, stops; scroll views by id (413) |
| `scroll.blood` | `K_SCROLL` as `VeinGestureScroll`; facets 12, 210, 211, 212, 600; services `scroll`, `zoom` |
| `gesture.blood` | facets 5, 14, 16, 110 to 113, 401, 640 |
| `looks.blood` | the looks of states (1), their outlines and the look of focus inside (611), an outline (610) |
| `focus.blood` | focus (3), focus inside (641), services `tab`, `blur` (A1's `VeinFieldKeys.blur`) |

**Motion runs on the host's own clock**, the `Choreographer`'s frames through `host.android.time.want_frames`, as the
Windows host does it, not on Android's animators: a value in flight that is sent elsewhere goes on with its speed.
- A frame that travels is laid out again at each frame (`Vein.frame`); the core's frame hook (`plug.on_frame`) lets
  motion draw it. The transform is the view's translation, scale, rotation and rotation about x and y around its pivot;
  a slant goes through `setAnimationMatrix` (from Android 10). A drive's transform is added to the node's own:
  translations add, scales multiply, turns add.
- Colors travel in a fill and border of motion's own while they move (`VeinMotion.colors`), then the core's paint is
  back. Opacity is the paint's own, times presence and drive.
- **Reduce Motion is Android's "Remove animations"**, an animator duration scale of 0
  (`Settings.Global.ANIMATOR_DURATION_SCALE`, watched); other scales stretch every motion. With it, motion becomes a fade
  of a picture of the view (`VeinMotion.dissolve`), drags still follow the finger, as on Apple.
- **What leaves** with an exit stays: the core takes the view out, motion puts it back where it was after the batch
  (`VeinMotion.leaving`, `stay`), it plays its exit, takes no touch, and goes. A node without an exit of its own waits
  for the exits of those directly in it. Holders of A5 (`Vein.Holder`) leave by A5's own way.

**Who gets a finger** (`VeinGesture`). Every box that can be pressed, dragged or has a facet of these has
`VeinGesture` as its touch listener, which replaces `VeinBox.onTouchEvent`, and the window's callback is wrapped
(`Watch`), which hands everything on to the activity (A1's selection and keys come first there).
- A press looks pressed at once, or after Android's tap time inside a scroll view. A tap counts on release inside the
  view, its slop (14) and at least 48 points for a finger; a finger beside a small target is moved onto it for the
  whole touch. Double taps by Android's time; `clicks` counts taps in a row.
- Once the finger goes past the touch slop: what was pressed drags itself that way (`F_DRAG`, `F_DRAG_Y`, facet 5 with
  `MOVE` and its axis; an axis of 0 takes the finger at once); else a container around it that drags that way takes the
  finger and the views had a cancel; else a scroll view that scrolls that way; else nobody, and the press stays. A row
  with actions swipes before its list scrolls.
- Two fingers on a node with 112 or 113 take the touch from the views: `ON_PINCH` and `ON_TURN` steps.
- Containers with `pointer` heard of a press that a view inside took (DOWN, then UP for a tap or CANCEL), as Apple's
  recognizers do; with 640 they hear all of it, and CANCEL once a scroll view or a lifted row takes it.
- Holding (111) is `ON_HOLD` with a click of the haptics; a long press of a box with a long click listener (A5's
  context menus) or `F_MENU` calls `performLongClick`, and the mouse's other button does at once. The tap is off then.
- A drag that a drive follows is followed beside whoever has the finger, as on iOS.
- **The system's back gesture**: a node that drags sideways keeps the screen's edges under it for itself
  (`setSystemGestureExclusionRects`, from Android 10). So do a map that scrolls, code wider than its view, sliders,
  switches and pages, and the dock's tabs. Android grants 200 dp of each edge and takes the lowest of more, so
  `VeinGestureEdges` shares them out: the smallest views first, whole; one taller than what is left has it at its middle,
  and beside that a swipe from the edge goes back. Rows that swipe do not, nor does the terminal, which scrolls up and
  down only.
- Hovering of a mouse or a pen (110, the pointer's `HOVER`, hover looks) and the wheel (`WHEEL`) come from the window,
  for every node under the pointer, not only the innermost; the pointer's look (16) is a `PointerIcon`.
- A press slides through a menu (401): let go on another pressable node of such a container, that one is pressed.

**Scrolling** (`VeinGestureScroll` extends `VeinScroll`; the system's `ScrollView` inside is taken out): its place is
the view's scroll position, content insets are room past the ends. Both ways, flinging by `OverScroller` with the app's
deceleration, Android's edges (the stretch from 12 on) unless `STIFF`, pages and stops (`snap`, `align`, one stop at a
time), drawn bars unless `BARE`, `LOCKED`, pull to refresh with a spinner as Material draws it (event 3100, while
`REFRESHING`), the keyboard put away on a drag (1) or when the finger drags into it (2). A scroll view leaves a drag to
one inside it, under where the finger went down, that can scroll that way or is pulled to refresh at its top; a drag
past that one's end goes on in the scroll view around it that scrolls that way. Zoom (600) by two fingers or the service, with the content at its middle
when smaller. Headers stick (211). Rows swipe to their actions (212, event 3101) and, in a list that lifts (210), a long
press lifts a row to another place (3102), with the list scrolling near its ends. Right to left it starts at its right
end and counts from there (`getLayoutDirection`: A5's facet 420 sets the view's direction). Page up and down, Home, End,
Space and the arrows scroll the scroll view around the focus or the largest one (End and Home are 3105). The mouse's
wheel scrolls it. A focused view by the keyboard comes into sight. `canScrollVertically` and `canScrollHorizontally`
answer from its own range, which A5's sheets and overlays ask before they take a drag; like the system's scroll view
it delays its children's pressed state, and a view inside that keeps the finger from the start lifts no row.

**Focus by a hardware keyboard**: Tab and Shift+Tab go through the stops in the order of the tree, inside a trap; a
declared node is focusable, and a press focuses it; `ON_FOCUS` is 2 when the keyboard brought it. Enter and Space press
a focused box. The focus look shows while Android is out of touch mode; a node without a focus look keeps Android's
highlight.

**For other parts**
- **Draw where motion puts a view**: a part that moves a node's view itself (not its own holder) goes through
  `VeinMotion.state(v)` and `VeinMotion.place(v, state)`, with `shiftX`, `shiftY` for its offset, never
  `setTranslationX` alone: motion and the looks of states set translation, scale and turns from that state.
- **Touch listeners**: a part that wants every touch of a box calls `VeinGesture.beside(v, consumer)` instead of
  `setOnTouchListener` (A4's drag out does). A long click listener stays the part's: A6 calls `performLongClick`.
- **Numbers of a part's own**: `host.android.motion.clock` has `Way`, `spring`, `curve`, `comes`, `goes`, `Number`
  (`go`, `fling`, `value`, `speed`, `moves`) and `reduced()`, `paced(w)` for the user's speed.
- **The backdrop of an overlay** under a drive (412): `VeinMotion.backdrop`, a `BiConsumer<View, Float>`; A5's
  first overlay sets it, and the overlay around the node draws its backdrop by that share.
- **Scroll views**: `host.android.motion.scroll.around(view)` and `offset(slot)`; `VeinGestureScroll.around(view)` in
  Java. `VeinGesture.taken()` tells containers that hear presses that something took the finger.
- Text keeps `host.android.text.ink(slot, fg)`: a look with a text color gives the text its own back through it.

### What Android has no counterpart for, in A6

- **A turn about x and y** is Android's perspective, not Core Animation's flattened one; a slant needs Android 10.
  Poses of a drive and of the node are added up, not multiplied as matrices: a drive that scales a turned node may
  differ.
- **A text whose color travels** changes at once (Windows fades a picture of it; A1's `VeinText` has no such picture).
- **The tick of a drive** (iOS' selection feedback) is not felt.
- **Swipe actions** show A3's symbol over the title, or the symbol alone in a row under 56 dp.
- **Interactive keyboard dismissal** (iOS' keyboard following the finger): the keyboard goes once the finger reaches it.
- **Scroll indicators** are drawn by the scroll view, not the system's.
- **Hit-testing of a view with a drive's pose**: Android hits views by their properties, so what a slant shows is
  pressed where its unslanted frame is.
- **Facet 401 on phones** works with a finger, which iOS does not do.

### What has not been tried, in A6

All of it: nothing has run. In particular: that springs and curves match the Apple hosts' look; frames laid out at
each frame without jank; `dissolve`'s picture of a view with hardware layers; a leaving view put back after the batch;
the window's callback beside A1's activity overrides; who gets a finger between nested scroll views, sliders inside
lists, a sheet's drag (A5) and the back gesture; pinch takeover; hover with a mouse; stops and pages; the stretch of
edges drawn by a view of our own; pull to refresh; sticky headers with `translationZ`; swipe actions and lifting rows;
zoom; Tab order with fields and controls; the right-to-left start of a scroll view.

## Pictures and drawing (A3)

`host/android/draw/draw.blood` registers the kinds, components, facets and services of A3 and hands each to Java as it is:
the bytes `vein/` and `plot/` wrote are read where they are drawn, because a view draws again without Blood. Blood
answers one thing, the native `VeinDraw.color`: which color a pair of the app stands for. `draw/place.blood` has `place` and
`place.reveal`, which wait for the end of the batch, when the frames are set.

| What | How |
|---|---|
| pictures, `image` (`VeinImage`, `VeinImageDecode`) | `ImageDecoder` at the size a picture is wanted (JPEG, PNG, GIF, WebP, HEIF, BMP, AVIF from Android 12), pages of a PDF by `PdfRenderer`, SVG by a reader of its own (`VeinImageSvg`); on threads of their own, downloads by A4's `VeinSystemWeb.load`; decoded pictures and files kept in memory up to a bound, let go when memory runs low; ThumbHash and BlurHash (`VeinImageHash`), fades, parts of a picture, tints, blur (`VeinImageBlur`) |
| moving pictures | `AnimatedImageDrawable` from Android 11, and before it `Movie` for a GIF |
| `picture`, `picture.shrink`, `picture.kind` (`VeinImagePicture`) | one at a time on a thread of their own; PNG and JPEG |
| symbols, `K_ICON` and facet 190 (`VeinImageSymbol`) | 1,340 names of SF Symbols drawn as paths of Fluent UI System Icons ([where they come from](../host/android/draw/symbols/README.md)); names put together as SF Symbols' are (`.circle`, `.slash`, `.badge.…`, letters and numbers) are made of their parts; weights, layers in colors, a value, pulse, bounce and replacing |
| canvases, `K_CANVAS` (`VeinDraw`) | every operation of `vein/canvas.blood` on Android's `Canvas`; one drawing turns into the next when both have the same operations |
| charts, `plot` (`VeinDrawPlot`) | the marks of `plot/pen.blood`, known again by their keys and moved from where they are; it measures the labels of the axes |
| decoration, facets 8, 200 to 202, 204, 205, 612 (`VeinDrawDecor`) | a drawable below the children and one above them, by the view's size at each drawing; even corners are cut by the outline, others by a path |
| filters and blends, facet 203 | `RenderEffect` from Android 12; those that only change colors by the layer's paint, on every version |
| shaders, facet 207, `effect`, 601, 603 (`VeinDrawEffect`, `VeinDrawShader`) | the app's Metal source is changed to AGSL word by word; the children are drawn into a `RenderNode` with the shader as its effect; an effect of the window is one on the content of the activity |
| `color.shade` | gradients over a checkerboard |

**For other parts.**

- **Symbols**: `VeinImageSymbol.drawable(name, color)` is a `Drawable` of 24 dp, null for a name it does not have;
  `sized(name, px, color)` one of another size, as A2's controls take it (`VeinControl.symbols`); `has(name)` asks first; `draw(canvas, …)` draws one. `VeinImageSymbol.ink(view, color)` gives a `K_ICON` another color
  while a look holds, 0 its own back: A6's looks of states call it.
- **Pictures**: `VeinImage.load(…)`, as A1's `VeinTextPictures` uses it, answers on the main thread and can be cancelled.
- **Colors that Java keeps**: keep the pair, resolve it with `VeinDraw.argb(light, dark)` when drawing, and call
  `VeinDraw.looks(view)` once: the view draws again when the look or the user's colors change.
- **Fill, border and shadow of a view** that is no `VeinBox`: `VeinDrawDecor.plain(…)`, which `Vein.paint` calls. A view with a
  decoration has its background and foreground from it: who changes its fill calls `VeinDrawDecor.dress` as
  `VeinMotion.dress` does, never `setBackground`.
- **Coming and going through a shader** (facet 601): `VeinDrawEffect.passes(view, comes, then)` answers false when the view has
  none; A5's pages and overlays ask it.
- **The name of a scroll view** (facet 413) is A6's; `host.android.draw.scroll_named` hears it for effects.

**What it needs of the core and of other parts:** `jvm.Natives` has `i_iii`; `host.android.color` mixes in
OKLab; `node.recolor` calls `host.android.draw.relook`; `Vein.paint`, `VeinBox.decorate`, `outline`,
`press` and `dispatchDraw` ask `VeinDrawDecor` first; A4's web loader keeps headers of the caller's own off the disk and off
other servers, and its cache can be emptied; A1's pictures among words load here; A5's `VeinNavIcons` asks the symbols
first, its pages and overlays pass through shaders; A6's window hands the pointer to shaders, its looks reach symbols and
decorations, and its swipe actions show symbols; A2's controls draw the symbols through `VeinControl.symbols`.

### What A3 leaves out, or does differently

- **Blurring what is behind a node** (`backdrop`, glass, a material): a view cannot read what is under it in its window, so a
  translucent surface stands in, darker or lighter by the material and its blur. Behind the window: nothing.
  `sample_backdrop` in a shader is clear for the same reason.
- **Shaders before Android 13**: a change fades, a page moves as A5 has it, an effect shows its children and a shader fill
  nothing.
- **What AGSL does not have**, and such a source does not compile, which the log says: unsigned numbers and work on bits,
  `dfdx`, `dfdy` and `fwidth`, `while` and loops whose end is not a constant, arrays with their values, `#if`,
  `discard_fragment`.
- **The share of its pixels a shader is drawn at** (`Shading.scale`): always all of them.
- **Blur and drop shadow filters** before Android 12, and **some blend modes** on Android 9: Android has none there.
- **HEIC**: Android decodes it and has no simple way to write it; `picture` and `picture.shrink` answer `.Unsupported`.
- **Animated PNG**: its first frame. **SVG**: no filters, markers or text along a path.
- **Glyphs by their names** in a canvas: only in a font of the app's own and from Android 12 (`VeinDrawGlyphs` finds the
  name in the font's CFF charset and draws the glyph by its number); before that, letters only. Formulas need STIX Two
  Math, which Android lacks: the build puts it (0.8 MB, `host/android/draw/math`) into the `.apk` of an app whose library
  names it.
- **`clip_to`** (612) cuts what is drawn, not what is pressed, and its change does not travel.
- **Symbols** are Fluent's drawings, not Apple's; some are only near (the list is in the folder's README).
- **`image.headers`**: requests with an app's own headers still send the cookies the app has for that server.
- **`place.screen`** is the Mac's: empty here.
- **A page that comes through a shader** has arrived for the app when it begins to; the back gesture's preview stays A5's.
- **A shader's pointer** is that of the activity's window; a system dialog's touches do not reach it.

### What has not been tried, in A3

All of it: nothing has run. In particular: the look of symbols beside text and their weights; shadows without a layer cut at
alpha below 1; clips by a path with hardware layers; `RenderNode` effects that draw again when a child changes; the
translated shaders on real drivers (they compile only when they run); a window effect together with keyboard and system
bars; `PixelCopy`'s time for a change; the blur radius beside Apple's; pictures of many megapixels and lists of them while
flinging; `ImageDecoder` on AVIF and HEIF by device; `Movie` on Android 9 and 10; PDFs; that colors by A6 and decorations agree in
each frame; `place` in zoomed, right-to-left and nested scroll views.

## Accessibility (A8)

`host/android/access/access.blood` registers facets 2 and 180 to 188, the services `announce` and `access-focus` and the
source `assist`, and hands each to `VeinAccess` as its bytes. Java keeps what was said of each view and answers
Android's questions when Android asks: `VeinAccess` is the `View.AccessibilityDelegate` of every box, text and scroll
view (`Vein.make`, `Vein.mark`), of a control's widget, and of every view that gets one of these facets. Written and
built, never run.

| Java | What |
|---|---|
| `VeinAccess` | what was said of a view, its node info, its actions, live regions, linked views, test ids, `announce`, `access-focus`, what is modal |
| `VeinAccessText` | A1's texts: their words, reading by character, word, line and paragraph, the selection, links as actions |
| `VeinAccessScroll` | A6's scroll views: scrollable, positions in their events, scrolling by a page, bringing what TalkBack reads into sight |
| `VeinAccessParts` | elements that are no views: a view that draws several implements `Parts` |
| `VeinAccessAssist` | the source `assist` |
| `VeinAccessWords` | the words Android has no state for, in the app's language (as host/shared/words.blood has them) |

It works as host/shared/access.blood does on Apple's systems:
- **Roles** become the classes whose role TalkBack says (`Button`, `CheckBox`, `RadioButton`, `Switch`, `SeekBar`,
  `ProgressBar`, `ActionBar$Tab`, `TabWidget`, `ListView`, `GridView`, `Spinner`, `ImageView`, `EditText`, `TextView`);
  a link says "link" by the role description AndroidX uses; headings and column headers are headings. A box that is
  pressed is a button. Lists, tables and tab bars have their counts (`CollectionInfo`, facet 181 or counted), their
  items, rows and cells their places (`CollectionItemInfo`, facet 182 or by where they are on the screen).
- **Words**: a label is the content description; without one, Android gathers the words inside, as iOS does. A view
  with `one` is one element: its label, or all words in it, controls included; what is inside is no element of its own,
  and the presses of what is in it are its actions. A box with a role and a label that holds no controls is one
  element (`setScreenReaderFocusable`). The value, a mixed check and the current one are the state description from
  Android 11; on Android 9 and 10 they follow the name. Not accepted is `setContentInvalid` and the error "invalid data".
  The description (187), or the words of what explains it (186's `about`), is the tooltip, which TalkBack reads after.
  The hint names the press: TalkBack says "double tap to" it.
- **States**: checked, selected, disabled (a disabled view takes no press from TalkBack), opens a popup, expanded and
  collapsed as the actions to expand or collapse, ranges (`RangeInfo`) with steps (183) as scrolling forward and back.
- **Actions** (184) are custom actions by their names; `escape` is Android's dismiss, `magic tap` has no gesture here.
  A box's press by TalkBack or Switch Access is its tap (`EV_TAP`, or `EV_DOUBLE` for a box that only takes two), a
  long press is A6's hold (111) or the box's long click (A5's menus).
- **A6's lists**: a row's swipe actions (212) are actions of the row by their titles, and a row of a list that lifts
  (210) has "Move up" and "Move down" (left and right sideways), which Blood hears as `ON_MOVE` past the middle of the
  row it passes. A row with either is one element.
- **Scroll views** are A6's `VeinGestureScroll`: their events have the position and how far they go; forward, backward
  and the four directions scroll by four fifths of a page. What TalkBack goes to, or asks to show, comes into sight in
  every scroll view around it.
- **Texts** (A1): their words, a view among them as the words it stands for; TalkBack reads them by character, word,
  line (the lines of the `StaticLayout`) or paragraph; what is selected is the text selection; each link is an action
  by its words, which sends `ON_LINK`. A text tells A8 when its words change, and TalkBack hears it.
- **Live regions**: after a batch, the words of a node with `live`, or with the role `Alert` or `Status`, are compared
  with what it said last, and what is new is announced, as on iOS: `Assertive` and alerts interrupt.
- **Linked views** (185, 186): ids name views; while TalkBack is on a view or it has the focus, a change of its
  `active` item is read. `controls` has no counterpart on Android.
- **Test ids** (188) are the views' resource names, which UI Automator finds.
- **`announce`** is `announceForAccessibility` from the window, after the batch; an urgent one interrupts first.
  **`access-focus`** moves TalkBack to the first element in the node with that id once the frame is on screen, and
  answers 1 when there is none.
- **Modal**: what is behind a modal overlay, a sheet that dims, or a window is left out
  (`IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS` on the root and the sheets below), and TalkBack goes into a sheet
  or window that comes. A sheet or window on its way out, and a view that leaves by its exit (A6), is not read. Dialogs
  with a label are panes: TalkBack says when one comes.
- **Hidden** (2's `hidden`) leaves the view and what is in it out, and gives it back what it was after.
- **Symbols** (A3) are left out, unless the app labels one; a labelled canvas is an image. A button that shows only a
  symbol and has no label is called by what the symbol plainly means ("Close" for `xmark.circle.fill`, "Settings",
  "Share"…), or else by the symbol's name in words.
- **`assist`**: flags 1 when touches explore (TalkBack), 2 for "Remove animations" as A6 reads it, 4 for contrast above
  standard (Android 14), and how much larger body text is, after Android 14's nonlinear scaling. Told again when one
  changes.

**Keyboard and switch access.** Tab order, focus traps, Enter and Space on a focused box are A6's; Switch Access works
from the node info and actions above, as TalkBack does. Larger text is A1's (size 0 follows the font scale, `Type`'s
`max_scale`) and A2's (controls measured again).

**For other parts**
- **Elements that are no views** (a bar of tabs, dots, marks of a chart, stars): the view implements
  `VeinAccessParts.Parts` (`parts`, `part(i, info, bounds)`, `act(i, action, args)`), calls `VeinAccess.adopt(this)`,
  hands `dispatchHoverEvent` to `VeinAccessParts.hover` and calls `VeinAccessParts.changed` when they change. A5's tab
  bar does. When part `i` is not always the same thing, as in a view that scrolls, `id(i)` gives a number that stays with
  it, and TalkBack's focus stays with that; the view calls `VeinAccessParts.scrolled` as it scrolls.
- **Do not set a delegate** on a node's view: it would take A8's place (from Android 10 A8 leaves one that is there).
  Override `onInitializeAccessibilityNodeInfo` in the view's class instead, after `super`, as A2's controls do; a view
  that is no node may have its own. `VeinAccess.pressSays(view, words)` names the press of such a view.
- **A view whose words change** calls `VeinAccess.changed(view)`; A1's texts do.
- **Modal**: A5 calls `VeinAccess.modal()` when an overlay's or a sheet's modality changes or one leaves.
- A2's controls take labels and roles on `VeinControl.inner`; the system's widgets keep their own roles and states, and
  a field's label is its hint.

### What Android has no counterpart for, in A8

- **Levels** of headings and tree items, **busy**, and `controls` of linked views: Android has no field for them.
- **`magic tap`**: TalkBack has no such gesture.
- **A semantic group's label** is read when TalkBack goes into it only from Android 14 (`setContainerTitle`); before,
  a group with a label and elements in it says nothing of itself.
- **A mixed checkbox** says "mixed" in the state description from Android 11, after the name on 9 and 10, beside
  Android's "not checked".
- **Priorities of announcements**: an urgent one interrupts what is read; others wait in TalkBack's queue.
- **Setting a slider to a value** (`ACTION_SET_PROGRESS`): steps go one at a time, as `access_step` has them.
- **Selecting text by TalkBack** in a text nobody types in: the selection is told, not made.
- **Contrast** before Android 14 reads 0.

### What has not been tried, in A8

All of it: nothing has run. In particular: what TalkBack says for each role and state, in English and other languages;
the order of elements in boxes laid out by Blood rather than by Android; one element (`one`) with its children taken
out; live regions and their timing after a batch; `access-focus` and going into a sheet; modality with overlays above
sheets; reading texts by granularity and their links; the tab bar's parts and touch exploration over them; scroll
actions and bringing items into sight in nested scroll views; swipe actions and moving rows; Switch Access over all
of it; the `assist` source with TalkBack, "Remove animations", contrast and font scale changing; UI Automator finding
test ids.

### A7's and A9's views, in A8

- **A7's media**: the map's markers and credit are `VeinAccessParts`; the player's controls, the photo picker's button,
  picked photos and a marker without a title say words of `VeinAccessWords`, in its eleven languages.
- **A9's views**: the rows of the code editor and the terminal are `VeinAccessParts` and both say they are text that is
  typed in; the terminal takes TalkBack's double tap as a tap. TalkBack's focus stays with a line as they scroll: in the
  terminal by its number since the start, in the code editor by its row, so a line put in above moves it by one. TalkBack
  has no action that scrolls them. The rich text editor is an `EditText`, which Android
  reads itself; the app's label is its hint for TalkBack, so that what is written is still read.
- **A2's stepper** calls its buttons Decrement and Increment (`VeinAccessWords`), as Android's NumberPicker does.
- Open: see [what is left out](#what-is-left-out).

## Media and sensors (A7)

`host/android/media/media.blood` finds the class `VeinMedia` and calls six static methods of it: `make`, `set` and
`gone` for components, `call` for services, `start` and `stop` for sources, each with the name and the bytes Blood
wrote. `media.blood`, `sound.blood` and `pick.blood` are in every app; the files of `use/` only in apps with their name in
`USES`, so an app without `camera` has no camera at all. The Java needs no natives of its own: it answers with
`Vein.event`, as a reply or as an event of the slot. Its classes are in every app, and only named ones are reached.

| What | With | Java |
|---|---|---|
| `web` | Android's `WebView`; the page's `window.vein.postMessage`; downloads written by the view itself, with the page's cookies | `VeinMediaWeb` |
| `video`, `audio` | `MediaPlayer`, the picture on a `TextureView`; controls of Android's own buttons and seek bar, full screen, the floating window; a service in the foreground while sound plays on behind other apps | `VeinMediaPlayer`, `VeinMediaService` |
| `recorder` | `MediaRecorder`, AAC in MPEG-4 | `VeinMediaRecorder` |
| `camera` | Camera2 on a `TextureView`: light, zoom, `camera_shot` | `VeinMediaCamera` |
| `mobile.photo` | the system's camera app, which writes into a file of `VeinSystemFiles.output` | `VeinMediaCamera` |
| `map` | the pictures of a map server, below | `VeinMediaMap` |
| `mobile.locate`, `mobile.location`, the map's dot | `LocationManager`, without Google's services: its own mixing of satellites and networks from Android 12, both side by side before | `VeinMediaLocation` |
| `mobile.motion` | `SensorManager`, in iOS' units and directions | `VeinMediaMotion` |
| `mobile.speech` | `SpeechRecognizer` | `VeinMediaSpeech` |
| `speech.*` | `TextToSpeech` | `VeinMediaSpeech` |
| `sound.*` | `SoundPool`; a `MediaPlayer` for sounds of more than 5 seconds | `VeinMediaSound` |
| `mobile.pick` | the photo picker, which needs no permission; the picker of documents where there is none (before Android 11, and on some 11 and 12) | `VeinMediaPhotos` |
| `mobile.recent`, `thumbnail`, `load_photo`, `save_photo`, `change_photos`, `mobile.photos` | `MediaStore`, `ImageDecoder` | `VeinMediaPhotos` |
| `photos_picker` | a row of what is picked and a button that opens the system's picker | `VeinMediaPhotos` |
| `allow.*` | A4's `VeinSystemAsk` | `VeinMedia` |

- **Permissions** are asked for by `allow.*`, and by the camera, the recorder, `locate`, `follow_location` and
  `listen_speech` the first time. A permission the manifest does not name answers `.Unavailable`. `.Limited` is Android 14's
  "only some photos". Saving a photo needs nothing from Android 10.
- **Paths** are A4's (`VeinSystemDisk`): `temp:`, `cache:`, `documents:`, `app:`, and `content:` addresses. An asset that
  the `.apk` holds compressed is unpacked into the cache before a player reads it.
- **The map** draws tiles of 256 points and what lies on them, by itself. They come from **OpenStreetMap**, under its
  [tile usage policy](https://operations.osmfoundation.org/policies/tiles/): "© OpenStreetMap contributors" is always in
  the corner and opens the copyright page; the User-Agent is `APP/VERSION Vein (Android N; map)`, with the app's own
  name and version; pictures are kept in the app's cache (`maps`, 128 MB) as long as the server says, or a week; at most
  four load at a time, and only what is on the screen. **That server is a gift, not a service: an app with many users
  must name its own.** It does so in `resources/maps.txt`, as on Windows:

  ```
  standard=https://tiles.example.com/{z}/{x}/{y}.png
  standard.by=© Example
  standard.link=https://example.com/about
  standard.most=18
  standard.dark=https://tiles.example.com/dark/{z}/{x}/{y}.png
  ```

  The kinds are `standard`, `muted`, `satellite` and `hybrid`. Without an address of their own, dark and muted maps are the
  standard one in other colors, and satellite maps are the standard one.

**Good to know.**

- **Web**: the page's bridge reaches every frame in it, also those of other sites; `before` runs when the page starts
  and `after` when it is done, and a very quick page may run a script of its own before `before`. With `decide`, only
  navigations of the page itself are asked about, and one with a form's data is opened again without it. Addresses that
  begin with `http:` are refused by Android unless the app's `MANIFEST` allows them.
- **The floating window** is on Android the whole activity, made small; the video fills it while it floats.
- **Listening**: Android's recognizer ends at each pause. It is started again and goes on from the words it has until the
  app stops it, and ends by itself when nothing more is said.
- **`hold_speech`**: Android's voice can only stop, so it begins again with the word it was at; an engine that does not
  tell its words begins the piece again.
- **`take_photo`**'s `front` is a wish: Android has no word for it, and some camera apps do not listen. When Android ends
  the app while the camera app is in front, the photo is lost.
- What is picked in `photos_picker` can be read for as long as the app runs.
- **TalkBack**: each marker of the map and its credit is a button of A8's `VeinAccessParts`; the player's controls do not
  fade while an accessibility service is on.
- **For A2 and A3**: media views are `VeinMedia.Box`es, `FrameLayout`s; rounded corners are whatever `Vein.paint` gives them.

**What it needs of other parts:** `VeinSystemAsk.again` (A4) asks also for what is settled, which is how
Android 14 lets the user choose other photos; `tools/android/vein.sh` (A10) writes the manifest's lines above, and no
longer asks for `ACTIVITY_RECOGNITION`, which none of `on_motion`'s sensors needs.

## Rich text, code, terminal, diff and dock (A9)

`host/android/rich/` registers A9's components, facets, service and source and hands their bytes to Java as base/
wrote them; Java reads them as host/shared/*.blood does for the Apple hosts, draws, takes text, keys and touches, and
tells the app through `Vein.event`. Written and built, never run.

| File | Java | What |
|---|---|---|
| `rich.blood` | `VeinRich` | what they share: the app's colors through A3's `VeinDraw.argb` (asked when drawn), `In` and `Out` for Vein's bytes, `emit` |
| `term.blood` | `VeinTerm`, `VeinTermRow`, `VeinTermInput` | `term` and facet 570 (base/term_view.blood) |
| `code.blood` | `VeinCode`, `VeinCodeText`, `VeinCodeRow`, `VeinCodeFace`, `VeinCodeInput`, `VeinCodeKeys` | `code` and facets 540, 541, 542 (base/code_view.blood, base/code_editor.blood) |
| `editor.blood` | `VeinRichEdit`, `VeinRichEditText`, `VeinRichEditStyle`, `VeinRichEditNode`, `VeinRichEditGrip` | `rich`, `rich_node`, `rich_spot` and the service `rich_board` (base/rich_view.blood) |
| `diff.blood` | `VeinRichDiff` | the source `diff.advance` |
| `dock.blood` | `VeinRichDock` | facets 520, 521, 523 of `base.dock` |

Every editor takes typing through A1's `VeinFieldConnection`, so **a word the keyboard is still composing is never
overwritten**: what the app writes back waits until the composition ends, or the composition lives beside the text and
is drawn at the caret. English typing is what was aimed at; Japanese and Chinese keyboards were not a goal. Each keeps
the keys it uses before the nodes around it through `VeinFieldKeys.Editor` (below) and before A6's Tab, Enter and Space.
Their hand-drawn rows are elements for TalkBack (A8's `VeinAccessParts.Parts`), and a change of their words is told
(`VeinAccess.changed`). None sets a touch listener or a delegate on a node's view, and none moves one.

- **The terminal** (`VeinTerm`, a `View` of its own) draws every row, run, the cursor in its three shapes (an outline
  without the focus), the selection and what is composed as `Term.draw` describes them: the 16 colors of the look, the
  256 and RGB, bold, italic, dim, hidden, lines under and through; a wide or not-ASCII character sits in the middle of its
  cells. It scrolls by itself in whole rows (`OverScroller`), follows the end, and tells its size (6700) and what shows
  (6701) as iOS does, above the keyboard. The keyboard is `TYPE_TEXT_VARIATION_VISIBLE_PASSWORD |
  TYPE_TEXT_FLAG_NO_SUGGESTIONS`, so that it neither suggests nor corrects; what it commits is 6702 at once, Backspace
  with nothing composed is the program's `delete`. Arrows, Tab, Shift+Tab, Esc, Home, End, the pages, forward delete,
  F1 to F12, Control with letters and signs, Alt or Command with Left, Right and Delete are 6703 by the names of
  host/shared/term.blood's `chord`; Command+C, V and A copy, paste and select all. A tap takes the focus and brings the
  keyboard; a long press selects a word (6705) and the finger grows it; A1's `VeinTextHandle`s move its ends (6706); the
  floating toolbar has Copy (6708), Paste (6704) and Select all (6707). `ON_FOCUS` is A6's, which `base.term` declares.
- **Running programs**: Android lets an app run no shell or program of the system's, and the host answers `system.spawn`
  as cancelled (operation 20). The terminal shows what the app writes into its `Term` (a program's output that came
  over a socket, from a server over SSH or a WebSocket the app speaks, a recording, the app's own commands) and gives the
  app what the user types (`Term.news`); a program built into the app's own Blood can be driven the same way. It cannot
  start `sh`, `ls` or anything else on the device.
- **The code editor** (`VeinCode`, a `View` of its own) keeps a copy of the text (540, whole or by its changes, counted
  between bytes and UTF-16 by blocks; 6410, 6411, 6412 as on iOS), the look and the fonts of marks (541, 542; four
  styles each, without ligatures; their measures go back as 6401 and 6413), and draws the rows Blood sends with all
  host/shared/code.blood draws: runs, inserts, labels, boxes, ghosts and hints, guides, the gutter with numbers and
  folds, rulers, the strip of marks and blinking carets; rows that look the same keep their layout. It scrolls itself
  (drag, fling, the mouse's wheel) with thin bars, tells what shows (6400) and goes where the app asks, keeping the caret
  above the keyboard. The input method edits a window of about 2000 characters around the caret, which never moves while
  a word is composed; the composed word is the app's marked text. Return and Backspace are the editor's commands. A
  hardware keyboard has the whole key table of host/shared/code.blood; Control+A, C, X, V, Z and Y do what they do on
  Android, and otherwise Control stands for Command; after an Esc with nothing to do, Tab leaves. A tap, a double tap, a
  long press that selects by words as the finger moves, taps on numbers and folds, A1's handles, the floating toolbar or
  the app's own menu; a mouse presses, drags, clicks with its other button and hovers (6409) as on the Mac.
- **The rich text editor** (`VeinRichEdit`, a box around an `EditText`) holds the app's paragraphs as spans of its
  `Editable`, patched in place where they differ: fonts, sizes, weights, italic, code, colors, the box behind words,
  links, lines under and through, and paragraphs with their room, alignment, headings, quotes with their bars, boxes of
  the app, code blocks, rules, list markers and task boxes, drawn by spans of its own, and the hint. Typing is told as
  edits with the selection, as on iOS; an update of the app waits while the keyboard composes. Return, deleting across
  paragraphs or blocks, the kit's chords, undo and redo, Tab where the document takes it, Esc and arrows that leave the
  text go to the document as keys. It tells the selection and its box, the focus (6505), composing, its size for growing
  or scrolling, when it needs the document again, copy, cut and paste, taps on tasks (6508) and links (6509, and "Open
  Link" in the menu while editing), clicks with their count, the grip pressed and dragged (6514, 6511; it tells A6's
  gestures it drags up and down), text carried inside it (6510), and drops from other apps. Mentions are words; atoms
  (pictures among them) leave room as large as their views, `rich_node`, which are placed with `VeinMotion`'s shift and
  follow scrolling, as `rich_spot`s do. `rich_board` writes one clip of plain text, HTML and the document's own JSON (an
  intent's extra named `io.github.atresnjo.vein.rich`), and pasting reads it back; pasted pictures become files of the
  cache. The pictures are the app's own views, so the editor has no joint with A3's pictures.
- **The diff view**'s column (`diff.advance`): the advance of `0` in the first family named, or the system's font for
  code, answered once after the batch as 6603. Facet 560, a drag that selects lines' text across rows, base asks only on
  the Mac.
- **The dock**: a panel that is placed but not shown (520) is invisible and left out for TalkBack, with all it holds still
  laid out. A tab (521) hears a finger's long press and its moves (`ON_DOCK_HOLD`, 6200, with `ON_POINTER`'s bytes) and
  the list around it no longer scrolls with it, and letting go is no tap (`VeinGesture.untap`); a mouse starts at once and its click still reaches the tab; it hears the
  touches through A6's `VeinGesture.beside`. An area (523) hears how far the keyboard covers it from below and the status
  bar from above (6202), at each step of the keyboard's motion from Android 11 and once more when it ends, before that
  after each layout. Facet 522, where the mouse button goes up for a tab torn off the window, is the Mac's: Android has
  one window, and base.dock asks it only on a pointer's platform.

**What it needs of the core**: `VeinFieldKeys.Editor { boolean keeps(KeyEvent e) }`: a focused view
of another part that implements it keeps the keys it answers true for before the nodes around it take them, as a field
keeps its own. The code editor, the terminal and the rich text editor implement it.

### What Android has no counterpart for, in A9

- **Running programs** in the terminal: above.
- **The terminal and the code editor**: no glow or stretch at their ends, no scrolling by itself while a selection is
  dragged past an edge (the terminal), no loupe and no single handle at the caret (the code editor). The size of the
  words is the app's, in points, and does not follow the font scale, as on iOS.
- **The rich text editor**: the room at the right of boxes and quotes (Android has no span for an indent at the end, so
  the text runs to the edge); justifying one paragraph (Android 9 justifies a whole view); a selection that leaves a
  table's cell (6513: Android's handles cannot be followed out of the view); the system's writing tools and its own undo
  (undo and redo are the document's); light or dark keys (`key_look`), which are the input method's.
- **Zoom** (facet 600) is A6's, and `assist` is A8's.

### What has not been tried, in A9

All of it: nothing has run. In particular: typing in English with Gboard and Samsung's keyboard in each editor
(composing, suggestions and autocorrect in the rich text editor and the code editor, Backspace as a key or as deleting
text, Return, the keyboard of the terminal, voice input), the code editor's window around the caret restarting the input
method, hardware keys in order (nodes' chords, then the editor, then A6), the handles and the toolbar where they show,
flinging, how far the keyboard covers the views, monospaced fonts whose advance is not a whole cell, measured and drawn
text of the code editor agreeing; in the rich text editor the room above and below paragraphs and the caret's height
with it, spans across a paragraph laid out again by `DynamicLayout`, Android's own drag of text known by the name of its
private class, atoms' views at their places, handles inside a scroll view around it; the dock's held tab beside A6's
press, and its keyboard's steps; TalkBack on the rows of the code editor and the terminal.

## Who owns what

Parts are numbered A0 to A10. **A0 is the core**. A part keeps to its own folder `host/android/<part>/` and
Java files with its prefix; a change to a file of the core or of another part is a small commit of its own. Every part
builds `bin/vein host` and `bin/vein build gallery --android`, and both Apple builds.

| Part | Folder, Java | Needs |
|---|---|---|
| A0 core | `host/android/*.blood`, `jvm/`, `Vein`, `VeinActivity`, `VeinBox`, `VeinScroll`, `tools/android` | |
| A1 text and input | `host/android/text/`, `host/android/text.blood` (taken over), `VeinText`, `VeinField*`, `VeinArea*` | A0 |
| A2 system controls | `host/android/controls/`, `VeinControl*` | A0 |
| A3 pictures and drawing | `host/android/draw/`, `VeinDraw*`, `VeinImage*` | A0 |
| A4 system services | `host/android/system/`, `VeinSystem*` | A0 |
| A5 navigation, overlays, menus | `host/android/nav/`, `VeinNav*`, `VeinSheet*`, `VeinMenu*` | A0 (its bars use the system's `Toolbar`, not A2) |
| A6 motion and gestures | `host/android/motion/`, `VeinMotion*`, `VeinGesture*` | A0 |
| A7 media and sensors | `host/android/media/` (`use/` by `USES`), `VeinMedia*` | A0, A4 for permissions |
| A8 accessibility | `host/android/access/`, `VeinAccess*` | A0; the delegate of every node's view, small hooks in A1 to A6 |
| A9 rich text, code, terminal | `host/android/rich/`, `VeinRich*`, `VeinCode*`, `VeinTerm*` | A1, A3 |
| A10 build and tools | `tools/android/`, the Android parts of `bin/vein` | A0 |

### Operations (`vein/diff.blood`, `vein/runtime.blood`)

| Op | What | Owner |
|---|---|---|
| 1 to 5, 8 to 13 | create, remove, order, frame, paint, content, facets, components, sources | A0 |
| 6, 7 | text and value: text nodes A0 (then A1); other kinds the part of the kind | A0, A1, A2 |
| 20, 25, 32, 33 | programs, picking a folder, watching folders, environment variables: answered as cancelled | not on Android |
| 21, 22 | load and save the app's files | A0 |
| 23 | timer | A0 |
| 24 | haptic, `performHapticFeedback` | A0 |
| 26, 27, 30 | copy, open a URL, title | A0 |
| 28 | focus | A0, then A1 for the keyboard |
| 29, 31 | reveal, scroll to | A0 |
| 40 | call a service | A0 |

### Facets

| Facets | What | Owner |
|---|---|---|
| 7, 206, 615, 616 | transform (2D), clip, unseen, text padding | A0 |
| 12 | scrolling: plain in A0; paging, refreshing, both ways and the rest | A6 |
| 1, 611, 610, 3, 641 | looks for hover, press and focus, rings, outline, focus stops | A6 |
| 4, 400 | keys (a hardware keyboard) | A1 |
| 5, 14, 16, 110, 111, 112, 113, 401, 640 | pointer, slop, cursor, hover, hold, pinch, turn, sliding presses, presses inside | A6 |
| 6, 11, 15, 130, 131, 412, 413, 613, 614 | motion, presence, drive, shared, settled, backdrop fade, scroll id, skew, back | A6 |
| 8 | corners, sides and dashes of the border | A3 |
| 210, 211, 212, 600 | list sides, sticky items, swipe actions, zoom | A6 |
| 10, 170, 171, 172, 173, 630, 530, 531, 680, 681, 440 | text, cut, input, selection, hearing, views in text, across, words, selection together | A1 |
| 300 | the keypad of a field | A1 |
| 190, 200 to 205, 207, 208, 612, 601, 603 | symbols, fill, edge, shadows, filters, backdrops, masks, shaders, morphs, insets, effects | A3 |
| 9, 411, 150, 460 | overlays, carry, sheets, navigation | A5 |
| 2, 180 to 188 | accessibility | A8 |
| 13, 230, 220 | drop, drag out, share anchors | A4 |
| 17, 470, 231, 410, 420 | windows, what a window may do, its look, extent, direction | A5 (one window) |
| 520, 521, 523, 540 to 542, 570 | dock, code editor, terminal; 522 and 560 are asked only on the Mac | A9 |

### Components (`View.native`)

| Names | Owner |
|---|---|
| `button`, `button_menu`, `checkbox`, `radio`, `switch`, `slider`, `stepper`, `segmented`, `popup`, `pulldown`, `combo`, `search`, `tokens`, `date`, `color`, `font`, `gauge`, `progress`, `spinner`, `refresh`, `disclosure`, `path`, `pages`, `wheel`, `held`, `row`, `section`, `form`, `keyboard_bar` | A2 |
| `navstack`, `navpage`, `navtabs`, `navtab`, `navsplit`, `navcolumn`, `navtoolbar`, `navitem`, `share` | A5 |
| `image`, `plot`, `effect`, `color.shade` | A3 |
| `web`, `video`, `audio`, `recorder`, `camera`, `map`, `photos_picker` | A7 |
| `rich`, `rich_node`, `rich_spot`, `code`, `term` | A9 |

### Services (`Cmds.call`, `View.tell`)

| Names | Owner |
|---|---|
| `scroll`, `tab`, `blur`, `zoom` | A6 |
| `font` | A1 |
| `image.size`, `image.headers`, `image.prefetch`, `image.clear`, `picture`, `picture.kind`, `picture.shrink`, `place`, `place.reveal` | A3 |
| `clipboard.read`, `clipboard.write`, `file.*`, `http`, `http.cancel`, `socket.*`, `tcp.*`, `setting.*`, `secret.*`, `biometry`, `biometry.confirm`, `notice.*`, `open`, `about`, `pick`, `pick.save`, `pick.release`, `pick.reopen`, `share`, `locale.dates`, `monitor`, `appear`, `haptic`, `host`, `name` (no part of Vein asks for it), `i18n.language`, `locale`, `power`, `network`, `clipboard`, `work`, `mobile.awake`, `mobile.badge`, `mobile.browse`, `mobile.settings`, `mobile.review`, `mobile.push*`, `mobile.status_bar`, `mobile.home_indicator`, `mobile.turn` | A4 |
| `media.do`, `sound.*`, `speech.*`, `allow.*`, `mobile.locate`, `mobile.speech.stop`, `mobile.pick`, `mobile.photo`, `mobile.load_photo`, `mobile.save_photo`, `mobile.thumbnail`, `mobile.change_photos`, `mobile.recent`, `mobile.scan` | A7 |
| `access-focus`, `announce` | A8 |
| `rich_board` | A9 |
| `vein.warn` | A0: written to the log |

### Sources (`View.listen`)

| Names | Owner |
|---|---|
| `every`, `life` | A0 |
| `file.watch`, `http`, `socket`, `tcp`, `events`, `monitor`, `i18n`, `link`, `notice`, `host`, `mobile.pushed`, `name` (no part of Vein listens), the states `clipboard`, `locale`, `network`, `power` | A4 |
| `mobile.keyboard` | A1 |
| `mobile.location`, `mobile.motion`, `mobile.photos`, `mobile.speech` | A7 |
| `assist` | A8 |
| `diff.advance` | A9 |
| `program` | not on Android |

### Functions Blood calls

| Function | Owner |
|---|---|
| `vein_host_measure`, `vein_host_measure_words`, `vein_host_measure_base` (plain text), `vein_host_char` | A0 |
| the same for runs and `Type`; `vein_host_stand`, `vein_host_place`, `vein_host_font` | A1 |
| `vein_host_measure_native` | A0, with each component's `size` |
| `JNI_OnLoad`, the natives of `Vein`, `vein_open` / `vein_send` / `vein_take`, traps | A0 |

## What the parts do next

Each can start now, beside the others; the files do not overlap.

- **A1 text and input**: written (above: [text](#text-and-its-measuring), [selecting](#selecting-text),
  [fields and areas](#fields-and-areas), the keyboard and keys).
- **A2 system controls**: written ([system controls](#system-controls-a2)).
- **A3 pictures and drawing**: written ([pictures and drawing](#pictures-and-drawing-a3)). Left: a real blur behind nodes.
- **A4 system services**: written ([system services](#system-services-a4)).
- **A5 navigation, overlays, menus**: written; see [above](#navigation-sheets-overlays-and-menus-a5).
- **A6 motion and gestures**: written ([motion and gestures](#motion-and-gestures-a6)).
- **A7 media and sensors**: written ([media and sensors](#media-and-sensors-a7)), but for reading codes.
- **A8 accessibility**: written ([accessibility](#accessibility-a8)), also over A7's and A9's views.
- **A9 rich text, code editor, terminal, diff**: written ([rich text, code, terminal, diff and dock](#rich-text-code-terminal-diff-and-dock-a9)).
- **A10 build and tools**: written (above: [running, releasing and the doctor](#running-releasing-and-the-doctor-a10));
  x86_64 once Blood has it, and `dev`, `script` and `check` once a run on a device can be had.

## What has not been tried

Written before the first run. [The runs on an emulator](#the-runs-on-an-emulator) settled the start, JNI from Blood, the
linker namespace, frames and text measuring, the safe area with the keyboard, and the back key; the rest of this list
still holds for a real phone, and much of it for the emulator too. These were only compiled and linked then:

- the whole host: JNI from Blood (`@indirect` calls through the tables, `RegisterNatives` with closures), the process
  table in `vein_ground`, `dlopen` of the app's library from the host's;
- the Java layer, compiled against API 35 for API 28 and later; every native method and static method the host names has
  been compared with the signatures in the classes (`javap`), and all are there;
- the `.apk`: manifest, permissions, icon, assets, `classes.dex`, both libraries stored and aligned to 16 KB, signed
  with the debug key (scheme v3, as API 28 takes); never installed;
- whether Android's linker namespace lets the host `dlopen("libveinapp.so")` by its name (it should: both are the app's
  own libraries);
- frames in pixels rounded per edge, text measured and drawn by one `StaticLayout`, the safe area with the keyboard,
  the back gesture before and after Android 13, a second activity taking over the views.
- A1, text and input: typing in English with Gboard and Samsung's keyboard (suggestions, autocorrect, composing a word
  and the app writing back while it does), other input methods (pinyin, Japanese), Return and the action key in fields
  and areas, a hardware keyboard, passwords, autofill, the length limit with emoji, pastes of files and pictures before
  and after Android 12; whether measured and drawn text really agree with runs, line heights, rises, pictures and views
  among words, and how areas that grow agree with Blood's measure (an `EditText` lays out by itself); the long press, the
  handles and the toolbar of selecting, across texts and in a scroll view; links under the finger; fonts of the app
  and the fallback between families; the keyboard's height and its seconds before and after Android 11.

- A5, all of it: pages and their moves, the bars and their items (the system's `Toolbar` with submenus and a
  `SearchView`), tabs, columns, rooms and their safe areas (`ON_NAV_SIZE`), sheets and their dragging, overlays and
  their placing, touches through the layers, context menus at the finger, shortcuts, windows, share; the back callback
  only while something takes it, and the preview of Android 14; the status bar and rotation of the page on top; the
  layers following a second activity. The Java was compiled, and every static method Blood names compared with the
  compiled class (`javap`).

### What Android has no counterpart for, in A1

- `Input.key_look`: the keyboard's light or dark keys are the input method's own.
- The selection running over items of a list that scrolled away, and Select all of a whole list (`copies_all`, facets
  680 with 2 and 681): only texts that are there are selected.
- Turning letters upper, lower or title case when that changes their length: then they stay as written.
- Cutting at the start or in the middle of a text of more than one line: `StaticLayout` cuts only one line so.
- Lines under the letters of a field or area in their own style, color or thickness: Android's own single line.
- The selection's color in a field before Android 10 tints the highlight only, not the caret or the handles.
- Falling back from one family to the next on Android 9: the first family found is used.

### What has not been tried, in A10

`run --android` was written and never tried: there was no `adb`, and no device or emulator was started. Only its
stop for a missing `adb` ran. Untried with it: choosing among devices, the states `unauthorized` and `offline`, reading
the ABI and API level, `adb install -r` and its failures, `am start -S --activity-clear-task`, and the app starting
from it.

`package --android` ran on the Gallery without a key (unsigned `.apk` and `.aab`, then the stop), and with a key made for
the moment and deleted after: `apksigner verify` took the `.apk` (v3) and `zipalign -c -P 16` its alignment, and
`jarsigner -verify` the `.aab`. Naming the debug keystore stopped before signing, and an `ANDROID_SIGN` that signed with
the debug key was thrown away. Untried: the `.aab` in bundletool or Google Play (neither was there), its `.pb` against
Google's own reading, an `.apk` from it on a phone, and a password asked in a terminal.

`doctor --android` ran here without `adb`, and with an app.

### What A10 leaves out

- **`dev --android`**: code taken by a running app needs a side in the host that loads it (`host/shared/dev.blood` is
  Apple's, reading a folder of the Mac) and a line from the phone to the Mac, as Windows has; Android has neither yet.
  `run` builds and starts the app anew instead.
- **`script` and `check --android`**: they drive a running app with a script and read its accessibility tree; nothing in
  `host/android` reads `VEIN_SCRIPT`. A8's delegate gives the tree (roles, words, states, test ids as resource names)
  that they would read through UI Automator. They come once a run on a device can be had.
- **`library --android`**: a Vein app inside another Android app (an `.aar`) has no host side yet.
- **x86_64**: Blood has no x86_64 Android target, so only `arm64-v8a` is built; `run` refuses a device without it.
  Emulators on a Mac with Apple silicon are arm64.
- **`--fps` and `VEIN_RUN`**: `am start` gives an app no environment, and the host reads no extra for them; `run --fps`
  says so.

### What has not been tried, in A4

Everything that talks to the system: requests, redirects and uploads, server-sent events, WebSockets against real servers
(the handshake, frames in parts, pings, closing), TCP and its holding back; the document picker, grants after a restart
and folders the user picked; the share sheet and which app was chosen; the clipboard in each format and its state;
secrets under each guard, the prompt for the owner's, and biometry on Android 9 and 10; notices now, later, again and
after a restart, with buttons and replies, and a tap that starts the app; links of `SCHEMES`; the network's, power's
and the locale's changes; the user's colors on Android 12, 13 and 14 and when the wallpaper changes; drag and drop
between apps; the monitor's numbers; `work` on its thread. (`vein_hostrt_thread_leave` is the host runtime's name for
leaving a thread: `llvm-nm -D` finds it in `libveinhost.so`, beside the app's `vein_app_thread_leave`.)

### What Android has no counterpart for, in A4

- **Push** (`mobile.push*`, `mobile.pushed`): it needs Google's Firebase and an account, left out; the calls answer
  `.Unsupported` and the source never reports.
- **A review** (`mobile.review`): Android asks only through Google Play's library; nothing happens.
- **A number on the app's icon** (`mobile.badge`): launchers mark apps that show notices; the number goes with the notices
  shown after it, for launchers that show numbers.
- **The network's `cellular`** (iOS' restricted cellular data) is unknown; `constrained` is Data Saver.
- **Vein's own share of a frame** in the monitor reads 0, and the pill and the panel show nothing: the log alone, as on iOS.
- **A destructive look** for a notice's button, and the **message and button words** of the document picker.
- **Files and folders in one pick**: the picker takes files, or one folder.
- **`host`** and **`name`**: an app on its own has nobody around it; no part of Vein asks for `name`.
- **Cookies after the app ends**: the jar lives while the app runs; the cache stays.
- **The app's own look** (`appear`) changes Vein's views and the bars; the system's own dialogs keep the system's.

### Parts of Vein that are not on Android yet

An app that uses them builds and runs here all the same. The build leaves out `GROUP`, `extensions/` and `swift/` of the
app, and names in `USES` that only Apple's systems know (`alarms`, `time-sensitive`) ask Android for nothing. The log says
`not on Android yet: …` once for each name.

| What | What the app gets on Android |
|---|---|
| Alarms and timers ([alarms.md](alarms.md)) | every call answers `.Unsupported`; `permission` and `alarm_way` say `.Unavailable`, `alarms` is empty; `on_alarm` never tells |
| `get_notices` | answers `.Unsupported`; `notices` is empty |
| `Notice.picture`, `badge` and `importance` | the notice shows without them: a `.Passive` one sounds as any other (`silent` works), and `mobile.badge` sets the number of the notices shown after it |
| `mobile.push_buttons` | nothing happens, as with all of push |
| `mobile.open_notice_settings` | the app's page in the settings, as `open_settings`; its notifications are one press further |
| `set_shared`, `get_shared`, `on_shared` ([extensions.md](extensions.md)) | nothing is kept; `get_shared` answers `.Unsupported`, `settings` is empty; `on_shared` never tells |
| Files under `group:` | a place in the app's own folder: what the app writes there it can read, and nobody else |
| `native.swift` | an empty box: of the size its style gives, else without any |
| `ask_swift` | answers `.Unsupported` |
| Tests of the interface ([ui-tests.md](ui-tests.md)) | run on the Mac, with `platform: .Android` in the window's `Env` as an Android app sees itself |

An app that has something else to offer asks for `v.env.platform == .Android`, or reads the answer.

### What has not been tried, in A7

All of it only compiled. Each call that is newer than Android 9 was compared with the SDK's own list and asks for the
version first. Only a device can tell: the camera's picture upright and undistorted on phones, tablets and foldables, in
each rotation, front and back, and its photos too; light and zoom; the camera given up to another app and taken back;
the system's camera of several makers, and whether it heeds `front`; video of the web and of the `.apk`, its fit, full
screen, the floating window and coming back from it, sound behind other apps and on the locked screen, calls and
headphones; recording and its levels; web pages with downloads, uploads, full screen and a page whose process ends;
the map's tiles, gestures, momentum, dark colors and memory, and TalkBack on its markers; location with satellites
indoors, with only the approximate place, and with location turned off; the sensors' signs against an iPhone's; speech
recognition with Google's and other services, its pauses and its sounds at each start; voices, holding them, long texts;
short sounds' delay; the photo picker on Android 9 to 15, its order and limit, choosing other photos on Android 14, saving
on Android 9, and changes of the library.

### What Android has no counterpart for, in A7

- **HLS in fMP4 parts**: Android's own player (`MediaPlayer`) takes HLS only in MPEG-TS parts with AAC sound. A
  stream with fMP4 parts (`EXT-X-MAP`) fails with error -1007, malformed (its HLS reader logs "Unable to parse ID3
  tag", on Android 9 and 15 alike), and the TS variant of Apple's advanced sample, with other kinds of sound, stops the
  media server on Android 15. Playing those needs a player of its own, as Media3's ExoPlayer, which is a library. The
  Gallery plays Apple's plain BipBop stream on Android for that reason.
- **Reading codes** (`mobile.scan`, the camera's `codes`): Android reads none without a library (Google's ML Kit, or
  ZXing), and none was added. `scan` answers `.Unsupported`, and a camera with `codes` shows its picture and says once
  that codes cannot be read.
- **Maps**: there is no system map without Google's services. This one does not turn or tilt, so it has no compass, and
  has no satellite pictures of its own.
- **`Web.incognito`**: Android keeps one store for all of an app's web views. Such a view keeps no cache
  and takes no other site's cookies, but shares the app's cookies and storage.
- **`Web.swipes`**: no swipes to go back and forward; Android's back gesture is the app's.
- **`PhotosPicker.show`**: Android's picker cannot show only live photos or screenshots; all are shown.
- **The photo picker inside the app's layout**: API 35, which this is built with, has none; a row and a button stand in.
- **Live photos** come as their picture.
- **What a call or another app did to the sound** is told as `.Playing`; there are no buttons for it on the locked screen.

## The closing pass

The ten parts were written apart. On 2026-12-25 they were read together, at their seams, and what was wrong at them
fixed; nothing ran, as before. How they were checked:

- **Java from Blood, by class**: every `jvm.class` with each method found on it (240 of them, static or not as Blood
  calls it) and the 13 natives Blood registers on `Vein`, `VeinDraw`, `VeinMotion` and `VeinSystem`, against `javap` of
  the compiled classes. All match, and no class declares a native nobody registers.
- **Registering**: every name and id a part registers, across the parts: no facet, component, service or source is
  registered twice, but facets 7 and 12, which A6 takes over from the core on purpose (the core's files load after the
  parts' by name, and `scroll.blood` steps aside). Every component, service and source the Blood of `vein/`, `base/`,
  `native/`, `system/`, `mobile/` and `plot/` asks for is registered, but `alert` and `print` (the Mac's) and
  `program.*` (not on Android); every facet the iOS host registers by its number has an Android one. One `assist`, A8's.
- **API levels**: Android's own lint (`NewApi`, `InlinedApi`, from Google's command-line tools, run by hand, not part of
  the build) over the Java with API 28 as the least: nothing newer is called unguarded.
- **The rules** of the parts: views are moved through `VeinMotion` (the core's facet 7 and A5's own holders aside),
  touches of a box heard through `VeinGesture.beside`, fills of decorated views changed through `VeinDrawDecor`, and no
  delegate on a node's view but A8's; the share button broke the fill rule and no longer does.
- **Paths**: A7 reads every path through A4's `VeinSystemDisk.place`, so `temp:`, `documents:`, `cache:`, `app:` and
  relative paths are the same in both; so are A3's pictures.
- What was fixed: who gets the finger, leaks through weak maps, timers, controls
  made anew at each turn, a second activity, the app's own look, decorations of fields, overlays' backdrops, words for
  TalkBack, dead slots of controls. A second round did the same for the background, TalkBack in the code editor and the
  terminal, changes of look and display size there, the screen's edges, and three rare faults: a `jvm.frame` without
  memory, a new text with its last one's flags, and requests under an emptied cache. A third made every event find its
  node by its view or a ticket (see [which node hears an event](#which-node-hears-an-event)), in the host alone.

### What is left out

Found and not changed, because the change would be large, or the fault is doubtful or rare:

- **A page's sound in the background** pauses with the page: a web page has no way to say that it should go on.
- **A scroll view's position reaches motion at once** (`VeinMotion.heard` from `onScrollChanged`), also while Blood is
  itself calling Java. Read, and no fault: motion puts what it knows away before each call that can scroll, but for a
  node's own step, which reads the drive again after the call.
- **A view a part fails to make** (an exception, logged) leaves its children to be put on the root.
- **How far a finger moves before it scrolls** stays as it was in a scroll view, a sheet and the code editor made before the
  display size changed: they read it once, and the difference is a few pixels.
- **Emptying the web cache** (`image.clear`) waits for the requests that use it; until the last is over, others do
  without it.
- **Smaller leftovers when a second activity takes over**: A1's selection may leave its pre-draw listener on the old
  root; A7's full-screen dialog and speech recognizer are made on the activity that was.
- What each part leaves out because Android has no counterpart is in its own section above.

### What only a phone can confirm

Written before the first run. The emulator has since confirmed 1 and 2, most of 3 (not a fold or a cutout), much of 4
and 5 as far as `adb input` and the AOSP keyboard go, part of 7 (the floating window, a recording, a followed place),
dark mode, font scale and display size, and 9 over a few rounds of all pages; see
[the runs on an emulator](#the-runs-on-an-emulator). A real phone is still needed for all of it, in this order:

1. **The start**: `System.loadLibrary` of both libraries, `JNI_OnLoad` with every part's `load`, `RegisterNatives`,
   the host's `dlopen("libveinapp.so")` by name, the first `room` and the first frame of the Gallery.
2. **JNI from Blood at all**: `@indirect` calls through the tables, local frames, exceptions cleared and logged, and
   the global references of views let go (watch the count of global references while pages come and go).
3. **Layout**: frames in pixels rounded per edge, text measured and drawn by one `StaticLayout`, the safe area with the
   bars, the cutout and the keyboard, rotation and a fold.
4. **The finger** in the Gallery's pages: sliders, wheels, switches and date pickers in lists, rows that swipe, sheets
   dragged with a scrolled list in them, pages and the back gesture, a map and a web page in a list, a swipe from the
   edge beside and over a map, the editors and the terminal selecting in a sheet, rows lifted in a list.
5. **Typing** with Gboard and Samsung's keyboard in fields, areas, the rich text editor, the code editor and the
   terminal: composing, suggestions, the app writing back.
6. **TalkBack** over a page of each part, in English and one other language.
7. **The background**: a page, a recording, a followed place, a video with and without leave to go on, the floating
   window closed, and what each does on return.
8. **Looks**: dark mode and the app's own look while a bar, a dialog or the keyboard is open; font scale; the display
   size changed in the settings and back, with a scrolled list, a sheet, a field and an editor open; the user's colors; a
   second activity after the first one ended.
9. **Memory** over a long session of pages coming and going (the leaks fixed here were found by reading only).
10. Then each part's own list above.

## The runs on an emulator

The Gallery has run on the Android emulator of a Mac with Apple silicon, without a window, five times: first on
2026-12-25, then four more rounds on 2026-12-26. Not on a real phone yet.

- **Android 15** (API 35): the image `system-images;android-35;default;arm64-v8a`, plain AOSP, without Google's apps:
  every ARM64 image with Google APIs from Android 10 on comes under a licence of its own, the Android SDK ARM DBT licence,
  which `sdkmanager` writes down as accepted without asking. A 1080 × 2400 screen at 420 dpi, CheckJNI on
  (`setprop dalvik.vm.checkjni true` and a restart of the zygote, as root). Three-button navigation in the first run,
  gesture navigation in the third; the emulator's virtual scene as the back camera, sound and the microphone on with no
  device of the Mac's behind them (`QEMU_AUDIO_DRV=none`), a place set with `adb emu geo fix`.
- **Android 9** (API 28), the oldest Vein supports: `system-images;android-28;google_apis;arm64-v8a`.

How to run it again:

```sh
sdkmanager --install emulator platform-tools "system-images;android-35;default;arm64-v8a"
emulator -avd NAME -no-window -no-boot-anim -gpu host -camera-back virtualscene
VEIN_DEVICE=emulator-5554 bin/vein run gallery --android
adb exec-out screencap -p > shot.png         # what it shows
adb shell uiautomator dump                    # the accessibility tree, with every view's bounds
adb shell dumpsys activity top                # the views, as Android has them
adb shell input motionevent DOWN|MOVE|UP X Y  # a finger held, moved and lifted, as for a long press and a drag
adb emu geo fix 13.405 52.52                  # a place
```

Two fingers (a pinch) need `sendevent` on the touch screen's device, as root. A trap in Blood ends the process with
exit code 101, and its message goes to standard error, which Android drops. On an emulator (a `userdebug` system)
`adb shell setprop wrap.ID logwrapper` starts the app through `logwrapper`, and the message, with the function it was
in, appears in `adb logcat`. It makes the start slower; Android 9 refuses it. `uiautomator dump` waits for the window to
rest, so it fails on a page with a spinner or an endless progress bar, as the forms page has.

### What works

Tried by finger and keyboard on Android 15, and where said on Android 9:

- The start: both libraries load, `JNI_OnLoad` registers everything, the host finds the app's library by its name, and
  the first frame shows. JNI from Blood with CheckJNI on gave no complaint, on either version.
- All pages, 40 since the fifth run, open one after the other in one process, and none crashes, on Android 15 and on
  Android 9. The first 37 were also seen in light and dark. Visited again and again in one process (35 of the pages, four rounds), the views Android counts stay at 189
  and the global references at 2,131 after each round; the memory in use levels off (147.8, 150.4, 151.4 and 151.7 MB
  after the rounds).
- On Android 9, a short run: all pages, and a list inside the lists page taking the finger, scrolling and pulled
  to refresh while the page stays.
- Rotation, dark mode, the font scale and the display size changed while it runs; going to the background with the home
  key or a notice and coming back, with the page as it was; a new start after Android ended the process.
- Taps, scrolling, dialogs, sheets, popovers, menus, toasts, a page pushed in a stack and popped with the back key and
  with the back gesture, whose preview shrinks the page as it follows the finger; back on a phone from a page to the list
  of pages, and from the list out of the app with Android's own preview of going home.
- Lists and scroll views inside a scrolling page: each takes the finger when it can go that way, hands the rest to the
  page at its end, and a horizontal list inside a vertical page scrolls sideways while the page scrolls up and down.
  Pull to refresh inside such a list. A grid, a list that keeps its end, a scroll view both ways, one that pages.
- Rows swiped to their actions and an action pressed; rows held and dragged to another place.
- Zoom with two fingers in and out, past its limits and back, and a double press to come closer.
- The dock: tabs pressed, a tab held and dragged to another place in its bar, the list of tabs scrolled sideways.
- Typing with the on-screen keyboard in fields, the code editor, the rich text editor (paragraphs, composing) and the
  terminal; Return and the action key; copy and paste by keys and by a long press and the system's menu; a hardware key
  moving the focus; typing with Gboard on Android 9.
- Notices: the permission asked and given, one at once, one in five seconds, its actions, an answer typed into it and
  heard by the app, opening the app from it in the background, and taking them all back.
- Video: Apple's BipBop stream plays, pauses, seeks, plays at double speed, fills its box, floats in a window of its own
  (picture in picture) and comes back from it. A sound of the system loaded and played, a sound from the web played to
  its end; haptics.
- The microphone: the permission, a recording made and played back (silence: the emulator's sound goes nowhere).
- The camera: the permission, the system's camera app with the virtual scene, the photo back in the app, and saved to
  the photo library.
- Location: the permission, the place set on the emulator, and following it as it changes.
- The map by finger: dragged, pinched in, pressed twice to come closer, a pin pressed to show its name, a move to
  another city, the user's place shown and following the emulator's; a drag on the map moves the map, not the page.
- Speech: Android 15's AOSP image has no recognizer and no voices, and the app says so. Android 9's image with Google's
  apps speaks with Google's voices and lists them; its recognizer starts and then fails, with no microphone and no
  signed-in network service on the emulator, which the app reports.
- The floating video window's own button pauses and plays the video, and shows which it will do.
- The accessibility tree: controls have names and roles.

### What was fixed

Each is a commit of its own on the `android` branch. All are in `host/android` but those named.

In the first run:

- a pixel more for measured text, which frames rounded per edge cut to an ellipsis ("drawi…");
- fields and areas could not be made: `TextView` asks `onCheckIsTextEditor` before the field's entry is there;
- scroll views did not clip what they scroll, so it showed over the bar above;
- shadows were elevation, which drew a box over the siblings after it (the selected tab hid its words); now drawn;
- a clipped text (`Cut.Clip`) broke onto a second line over the next text;
- a scroll view's border moved with what it scrolled;
- canvases drew nothing (their operations are the node's data, not its text) and heard no finger;
- a line of a set height did not grow for views among its words, which cut display formulas;
- what has the focus did not come above the keyboard; the code editor kept scrolling for a keyboard that no longer
  covered it;
- a search field shown open in a bar took the focus and brought up the keyboard when its page opened;
- stacks and tabs inside what scrolls took the window's safe area; their frame's border and corners were under their bars;
- a page popped from a stack stayed drawn over it for good;
- the system's fill of a field stayed light in dark mode;
- sticky headers left a listener on the window's observer, which kept every list they were in (about 500 views a visit);
- a system button with only a symbol had no name for TalkBack;
- the navigation bar's buttons were light on a light look before Android 11;
- in the Gallery (`apps/gallery/effects.blood`), the glow shader multiplied an `int` by a `float`, which AGSL refuses.

In the second run:

- the rich text editor's lines were far apart and its highlights and tables out of place: each line is now as tall as
  its own letters and atoms, and a paragraph's looks no longer grow over the next ones while the text is put together;
- formulas lacked grown brackets and big operators, which are glyphs by name: STIX Two Math goes into the `.apk` of an
  app that uses formulas (0.8 MB, under the SIL Open Font License), and its glyphs are drawn by their numbers, from
  Android 12;
- the navigation page kept about 200 views each visit: a holder was known by its inside strongly;
- back on a phone closed the Gallery instead of going to the list: a node that takes Escape takes the back gesture too,
  and the Gallery's bar takes it on Android (`apps/gallery/gallery.blood`);
- the web view on Android 9 was not at fault: it loads, slowly under the emulator's software drawing.

In the third run, after `main` was merged in:

- a list inside a scrolling page never got the finger: the page took every drag first, so pull to refresh and inner
  lists did not work;
- a tab of the dock held long never lifted, and was pressed when let go: a box's touch listener heard only touches that
  nothing inside took. A box or scroll view now hears every touch in `dispatchTouchEvent`;
- the camera app could not write the photo, so Take a photo said cancelled: the folder for other apps' files was
  compared by its path as the app names it with the file's whole one, through a link;
- coming back from the floating video window crashed the app, and then left the picture still: the window's stage was
  taken away while Android told every view of the new size, and the player kept the stage's surface after it went;
- the font scale changed while the app ran reached only texts that were described again (`vein/runtime.blood`, with a
  test in `vein/vein_tests.blood`: on a host that measures text itself, another text size says every text again);
- the back gesture on a page with a node that only hears Escape (the press page) never left the page: Escape now goes
  as a key would, from the focus outward, or else to the outermost node that takes it, and the focus leaves it;
- in the Gallery on Android, the sound to load is one of Android's own (`apps/gallery/system.blood`), and the sample
  video is a stream Android's player takes (`apps/gallery/media.blood`).

In the fourth round:

- at a font scale of 1.3, a run of a set size among words ("larger", 19 points) stood smaller than the words of 16 around
  it: text in the body's size follows the user's font scale when the app sets no scale of its own, and its runs' sizes,
  spacing, rises and pictures now grow as much;
- the floating video window had no button: it now has one to pause and play, which follows the video;
- saving a photo answered with nothing to show, on iOS too, so the Gallery says itself that the photo went into the
  library (`apps/gallery/mobile.blood`);
- the Gallery's sound was not found on Android 9, which keeps the system's sounds in `/system`: it tries there when
  `/product` has none (`apps/gallery/system.blood`).

In the fifth run, after `main` was merged in with Blood 0.0.23, parts of the host, notifications, alarms and extensions:

- the app's library needed `vein_host_char`, which layout asks for the height of a line since then: see
  [text and its measuring](#text-and-its-measuring);
- a list inside a scrolling page lost the finger to the page for good once a toast, a dialog or a sheet had been shown:
  their layers stay over the window, and the search for the views under the finger ended in them. A layer, an overlay
  and a sheet now say whether a touch there is theirs (`VeinGesture.Covers`). The first pull that stretched the page
  instead of refreshing its list, seen once on Android 9 before, was most likely this;
- the pages for alarms, notifications and rows, and Tally, an app with extensions and Swift, were used on Android 15: what
  is [not on Android yet](#parts-of-vein-that-are-not-on-android-yet) answers as listed there, and nothing crashes.

### What is still open

- Android's own player takes no HLS in fMP4 parts, and stops its media server on the TS variant of Apple's advanced
  sample: see [what Android has no counterpart for, in A7](#what-android-has-no-counterpart-for-in-a7).
- On Android 9, leaving the terminal page brings up the keyboard over the list of pages; back puts it away. Android 15
  does not do it.
- The back gesture's preview shrinks the page of a stack, but not its bar.
- A map pinched to a zoom between two of its levels shows the tiles of the lower level, enlarged.

### What was not tried

TalkBack (the AOSP image has none), Samsung's keyboard and other input methods, a hardware keyboard beyond moving the
focus and copy and paste, speech actually recognized (neither image offers it on the emulator), sound heard (the
emulator's sound goes nowhere), push notices (no Google services), fingerprint and face, recording or following a place
in the background, and a fold, a cutout or a real GPU.

### What only a real phone can show

Typing with Gboard's suggestions and Samsung's keyboard; TalkBack; speech recognized; sound and haptics as felt and heard; the camera's
real pictures and its front side; a GPS fix with satellites; push notices; fingerprint and face; a real GPU's speed and
the frames a page drops; a fold, a cutout, a stylus; the background over hours with a recording, a followed place or
sound; and memory over a long day of use.
