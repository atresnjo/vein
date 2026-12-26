# Building for Linux

Vein apps for Linux run on Ubuntu 24.04 and what is newer: GTK 4.14, on Wayland and X11, for x64 and ARM64. They are built on a Mac or on a
Linux machine, for both processors. Nothing needs a screen: a container has Linux, and in it a desktop that nobody sees, where an app
starts, takes made-up mouse and keyboard input, and is photographed. How the host works is in [linux.md](linux.md).

```sh
bin/vein build gallery --linux          # ARM64: build/gallery-linux-arm64/Gallery; --x64: build/gallery-linux-x64/Gallery
bin/vein run gallery --linux            # builds it and opens it: on this Linux' screen, or on the desktop that nobody sees
bin/vein dev gallery --linux            # the same, and builds and starts it anew after every save
bin/vein script gallery my.script --linux
bin/vein host --linux                   # checks the host's Blood
bin/vein test --linux                   # the tests, on Linux
bin/vein check gallery --linux          # every page of the Gallery, on Wayland, X11 and right to left
bin/vein package gallery --linux        # a .deb and a .tar.gz
bin/vein doctor gallery --linux         # is all there that this needs?
```

On a Linux, `--linux` may be left out. The processor is the machine's own unless `--x64` or `--arm64` says otherwise. `VEIN_X11=1` takes X11 instead
of Wayland on the desktop that nobody sees.

`dev` starts the app anew after a save, so it opens as after any start; on the Mac the new code goes into the running app. A save that does not
build shows its errors, and the app from before stays open. `dev` ends when the app's window is closed, and the app when `dev` is stopped.

## Once per machine

**On a Mac**, with Apple silicon: LLVM and a program for containers.

```sh
brew install llvm@22 lld@22 colima docker
colima start vein --activate=false --ssh-config=false --vm-type vz --vz-rosetta --cpus 6 --memory 10 --mount "$HOME/projects:w"
tools/linux/box --arm64 sysroot         # the system's headers and libraries, to ~/.vein/linux
tools/linux/box --x64 sysroot
```

- `--mount` names the folder your checkouts are in; only that is seen inside. Any Docker or Podman does as well, and is taken when there is no machine `vein`.
- `--activate=false` leaves your own Docker as it is. The tools find the machine `vein` by themselves; for `docker` commands of your own set
  `DOCKER_CONTEXT=colima-vein`.
- x64 runs under Apple's Rosetta there. `softwareupdate --install-rosetta` installs it where it is missing.
  It calculates Ed25519 wrongly in what Blood builds with `--release`: there an x64 app refuses the signature of every update. A processor of
  x64 (and QEMU) gets it right, and so does Rosetta with `--dev`.
- The first `box` of each processor downloads some 2 GB and takes about ten minutes.

**On Linux**, either the same container (Docker or Podman), with `clang`, `lld` and `llvm` outside it, or no container at all: the packages
that `tools/linux/Containerfile` names, on Ubuntu 24.04 or Debian 13. For the machine's own processor the build uses its libraries; for the
other one it wants `tools/linux/box --x64 sysroot` too. Blood 0.0.23 goes into `~/.blood/toolchains/v0.0.23`, or name its folder in `VEIN_BLOOD`.

## Is all well?

```sh
tools/linux/hello/try                   # Wayland; --x11, and --x64 or --arm64 for the other processor
```

This builds `tools/linux/hello`, a window in Blood without Vein, clicks its button, types into its field, and says `ok` with the name of a picture.

## The box

`tools/linux/box` runs a command in the container, in this checkout, which is `/vein` there. The container starts by itself and stays; each checkout has its own.

```sh
tools/linux/box run gcc --version       # --x64 or --arm64 before `run`; else this machine's
tools/linux/box shell
tools/linux/box stop                    # ends it and all that runs in it
```

Variables that begin with `VEIN_`, `GTK_`, `GSK_` or `GDK_` go along: `GSK_RENDERER=cairo tools/linux/box run …`.
Blood for Linux is in it, so `blood check` and builds work inside as well; from a Mac, building outside is faster.

## A desktop without a screen

`tools/linux/display` starts one, and `tools/linux/act` is its mouse, keyboard and camera. Both are for inside the box, or for a Linux that has sway.

```sh
tools/linux/box shell
display start                           # Wayland (sway); display --x11 start: X11 (Xvfb and openbox), beside it
display run build/linux-arm64/hello/hello &
act windows                             # 0,0 480x320 io.github.atresnjo.vein.hello Hello
act click 240 18                        # points from the top left, where the window lies
act key ctrl+a
act type "Hello, Linux"
act wheel 200 200 3                     # notches down; swipe: points, as two fingers do
act shot build/a.png                    # act shot build/a.png 0 0 480 320: a part
display stop
```

`act notices` tells the notices an app has sent, `act press-notice 1 default` presses one, and `act tray` tells its tray icons: `tools/linux/shell` takes them
in place of a desktop's panel.

`act -` reads steps from its input, one on each line, and does them faster than one by one. `act` alone tells them all. For X11 say `--x11` first, to
both. `display --size 1280x800 --scale 2 --dark --rtl --fresh start` is another desktop, in place of the one that runs. A program gets there
what a desktop has: a D-Bus of its own, settings, the portals, an open keyring (`secret-tool`), accessibility (AT-SPI), and a sound server without a loudspeaker. There is no graphics card: OpenGL and Vulkan are drawn by the processor (Mesa).

What goes wrong at the start is in `$XDG_RUNTIME_DIR/vein-wayland/log`, or `vein-x11`.

## Checking an app

`bin/vein check APP --linux` opens every page that `apps/APP/checks` names, does its steps, and compares what the app shows, on Wayland, on X11 and right to
left: about two minutes. It fails with the pages and steps where the app crashed, hung, complained or lacks a text, and with all that is `not on Linux yet`.

The steps are a script (`VEIN_SCRIPT`), which the app carries out itself (`host/linux/script.blood`); `bin/vein script APP FILE --linux` runs one of yours,
and fails when the app ended before the script's last line.
Taps on named controls go straight into the app, as on the other systems. Nothing else is pretended: keys, clicks, pulls and pictures come from
`tools/linux/act` over the display server, and `ax FILE` writes the accessibility tree as a screen reader gets it, over AT-SPI. `act tree FILE` does the
same by hand.

## Blood for Linux

```sh
blood build hello --emit staticlib --release --target linux-arm64 --rt-prefix vein_app -o libhello.a   # or linux-x64
```

works on a Mac as it is, when `BLOOD_LLVM_BIN` names LLVM's folder (`/opt/homebrew/opt/llvm@22/bin`), where Blood looks for `llvm-ar`.
`--rt-prefix` hides Blood's runtime inside, so the app's Blood and the host's go into one program, each with its own.
`linux_program` in `tools/linux/build.sh` links such archives with the system's libraries.

- **A program begins at `@export("vein_main") pub fn vein_main(argc: i32, argv: u64) -> i32`**, for Blood keeps `main` to itself.
- An x64 program needs a processor with AVX2, an ARM64 one ARMv8.2 with dot products, as Blood compiles for those.
- A callback for the system is an `@export`, whose address comes from `@c_symbol("its_name") fn its_name() -> std.ffi.CFn<fn(u64, u64) -> ()>;` in an
  `extern service`; `tools/linux/hello/hello.blood` has three. A closure cannot take the host's services along.

## Libraries

**A function of the system is only declared**, in an `extern service`; the build finds the library that has it. `tools/linux/libs` lists those there are:

- `with`: GTK 4 and what it stands on. The program does not start without them, but every desktop with GTK 4 has them.
- `use`: WebKitGTK, GStreamer, libsecret, GtkSourceView and others that only some apps need. **They are called just the same**, and yet the program starts without them:
  the first call loads the library. Before that, ask whether it is there: each has a function that loads it and answers 0 when it is missing.

```blood
extern service Web {
    fn there() -> u64 = "vein_has_webkit";                       // vein_has_ and the last name on its line in tools/linux/libs
    fn view() -> Option<Widget> = "webkit_web_view_new";
}
```

A call without the library ends the app with a line in its log, so ask first, and show in plain words what is missing. Only functions can be loaded so;
the link says when a variable is asked for. A function that is missing in Ubuntu 24.04's version does not link. New libraries go into `tools/linux/libs`, with
their package, and into `tools/linux/Containerfile`; then `box sysroot` again.

## What a build makes

```
Gallery/
  Gallery         the program, with the app's Blood and the host's
  app.conf        who the app is
  icon.png
  resources/      locales.bin, fonts/, and what lies in the app's resources folder
```

It runs from wherever it is copied to; the host finds the rest beside `/proc/self/exe`. `app.conf` has UTF-8 lines `key=value`, by the names the
Windows build uses: `app`, `name`, `id`, `version`, `build`, `width`, `height`, `min_width`, `min_height`, `schemes`, `languages` and `files`, the last
three with blanks between. `id` has to be the name of the program for GTK (`g_set_prgname`) and of its windows, or the desktop finds neither its icon
nor its notices.

`build/gallery-linux-arm64/link/names/Gallery.debug` has the names of all functions, for crash reports: `gdb` finds it beside the program.

## Packages

`bin/vein package gallery --linux` makes two, for one processor:

- **`gallery_0.1.0_arm64.deb`** for Ubuntu, Debian and what comes of them: `sudo apt install ./gallery_0.1.0_arm64.deb`. What it needs is worked out from the
  program; the libraries it only loads later, such as WebKitGTK, are recommended, so `apt` installs them and one can do without. GStreamer and its codecs
  are among them only for an app with `video`, `camera` or `microphone` in `USES`, or one that plays a sound.
- **`gallery-0.1.0-linux-arm64.tar.gz`** for all others: unpack it and run `./install`. It installs for one person, below `~/.local`, asks for no password, says what is
  missing, and `./install --remove` takes it away, also the one in `~/.local/share/gallery-app/current`. Only an app installed so [updates itself](#updates).

An AppImage would be one file instead, but it would have to bring GTK and all below it, or need the system's as this does; it needs a program
of others in front of the app and FUSE 2, which Ubuntu 24.04 does not install. The archive is only the app.

Both add the app to the menus with its icon, its links (`SCHEMES`) and its types of files (`CFBundleDocumentTypes` in `PLIST`), and have the licences of
what is in them. Icons are made of `icon.png` without other programs.

An app with `NSFaceIDUsageDescription` in `PLIST` may ask for the user's password (`confirm` in `system/settings.blood`). polkit does that only for an
app it has a file of in `/usr/share/polkit-1/actions`. The `.deb` puts it there. The archive installs for one person, who may not: `./install` says the
one command an administrator types for it, `sudo install -m 644 ~/.local/share/gallery-app/current/polkit/ID.policy /usr/share/polkit-1/actions/`, and
until then `confirm` answers "unsupported". `./install --remove` leaves that file, which `sudo rm` takes away. There is no `.rpm`; who makes one puts
the same file in the same place.

**Web views on Ubuntu from 24.04 on.** WebKitGTK shuts web pages into namespaces of their own, which Ubuntu's AppArmor allows only programs it has a
profile for (`sysctl kernel.apparmor_restrict_unprivileged_userns` says 1). Without one a web view says so in place of the page; the rest of the app
works. The `.deb` of an app with web views has that profile, `/etc/apparmor.d/ID`, and loads it. From the archive an administrator puts it there once, for
all versions to come, by the command that `./install` says where it is needed:

```sh
sudo install -m 644 ~/.local/share/gallery-app/current/apparmor/ID /etc/apparmor.d/ && sudo apparmor_parser -r /etc/apparmor.d/ID
```

`sudo apparmor_parser -R /etc/apparmor.d/ID && sudo rm /etc/apparmor.d/ID` takes it away. Never switch WebKitGTK's sandbox off instead: only the box does,
as a container allows no namespaces.

In `apps/NAME/vein.conf`:

| Setting | |
|---|---|
| `LINUX_PACKAGE` | the package's name; the app's folder unless said |
| `LINUX_MAKER` | who made it: `'Ann Example <ann@example.com>'`. Every app names its own; without it the package names nobody, and `package` says so |
| `LINUX_ABOUT` | what it is, in a line |
| `LINUX_PDF` | `poppler`: pages of PDFs show as pictures, by Poppler where it is installed (`libpoppler-glib8t64`). It is under the GPL, so an app has to ask for it |

`apps/NAME/metainfo.xml` takes the place of the short one that is made for app stores. Packing needs no tool of Debian's and works on a Mac. With
`SOURCE_DATE_EPOCH` set the same build gives the same files.

## Updates

`desktop.Updates` works as on the Mac and on Windows, with the same feed and the same key; the feed names Linux' downloads as `linux-aarch64` and
`linux-x86_64`. The download is the `.tar.gz` of `bin/vein package`, as it is:

```sh
bin/vein package gallery --linux
blood run feed.main -- feed updates.key build/gallery-linux-arm64/Gallery \
    build/gallery-linux-arm64/gallery-0.1.0-linux-arm64.tar.gz https://example.com/gallery-0.1.0-linux-arm64.tar.gz
```

Run `feed` again for x64 and for the other systems, in the same folder and with the same version. `feed` runs on a Mac only so far. Fetching needs libsoup 3, which
the packages recommend; without it the check says so.

An app of a `.deb`, or one that lies where its user may not write, does not replace itself: `Updates.installs` is false, and `Updates.instead` says in the
user's language that the system's package manager updates it. One that was only unpacked says that it has to be installed. The check works there
too, so an app can tell that there is a new version.

`./install` gives each version a folder of its own, and `current`, a link, leads to the one that is started:

```
~/.local/share/gallery-app/
  0.1.0/  0.2.0/       a version each: app, share, licenses, install, name
  current -> 0.1.0     what the menus and the terminal start
  next    -> 0.2.0     downloaded, checked and on the disk: the next start tries it
```

1. The feed has to be signed with the app's key, the archive has to have its size and SHA-256, and hold this app, in that version, for this processor.
   The signature is of the feed, so no other one is needed.
2. The new version is unpacked beside the old one and written to the disk (`syncfs`). Only then does `next` lead to it.
3. At the next start, at once for `Install` and when the user opens the app for `InstallAtQuit`, the old version starts the new one and watches it. When it has
   run for two seconds, `current` leads to it, which is one renaming, and the menus get its entries.
4. When the new one ends before that, or shows nothing for a minute, the old one is started again, and that archive is refused from then on
   with words that say why. A trial that the computer did not survive is not repeated either; the update can be asked for anew.
5. The old version is taken away at a start after that, when no copy of it runs.

So `current` leads at every moment to a whole version that did start here, whenever the computer dies. `host/linux/update/home.blood` is the part that
follows one version with another, `update.blood` the one that fetches. What keeps the path of the program, such as an entry that opens the app at login, asks
`host.linux.update.home.program()`: the path of the running program has its version in it, and that folder goes with the next update.

`tools/linux/update/try` tries all of it in about a minute, in the box: it installs a small app and has it update itself from feeds that are right, changed or
damaged, to a version that does not start, and with everything killed at a random moment. Run it after a change to the updater or to `install.sh`; `--long`
adds a version that hangs, `--kills N` kills more often. That a power cut does no harm was tried by hand: with the home on a disk image of its own, copied while the app
updated itself, 14 of 14 copies started, and 6 of 6 broke without `syncfs`.
