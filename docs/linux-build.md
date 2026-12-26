# Building for Linux

Vein apps for Linux run on Ubuntu 24.04 and what is newer: GTK 4.14, on Wayland and X11, for x64 and ARM64. They are built on a Mac or on a
Linux machine, for both processors. Nothing needs a screen: a container has Linux, and in it a desktop that nobody sees, where an app
starts, takes made-up mouse and keyboard input, and is photographed. How the host works is in [linux.md](linux.md).

```sh
bin/vein build gallery --linux          # ARM64: build/gallery-linux-arm64/Gallery; --x64: build/gallery-linux-x64/Gallery
bin/vein run gallery --linux            # builds it and opens it: on this Linux' screen, or on the desktop that nobody sees
bin/vein script gallery my.script --linux
bin/vein host --linux                   # checks the host's Blood
bin/vein test --linux                   # the tests, on Linux
bin/vein check gallery --linux          # every page of the Gallery, on Wayland, X11 and right to left
bin/vein package gallery --linux        # a .deb and a .tar.gz
bin/vein doctor gallery --linux         # is all there that this needs?
```

On a Linux, `--linux` may be left out. The processor is the machine's own unless `--x64` or `--arm64` says otherwise. `VEIN_X11=1` takes X11 instead
of Wayland on the desktop that nobody sees. `dev`, which shows every save in the running app, is not for Linux yet.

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
  program; the libraries it only loads later, such as WebKitGTK, are recommended, so `apt` installs them and one can do without.
- **`gallery-0.1.0-linux-arm64.tar.gz`** for all others: unpack it and run `./install`. It installs for one person, below `~/.local`, asks for no password, says what is
  missing, and `./install --remove` takes it away.

An AppImage would be one file instead, but it would have to bring GTK and all below it, or need the system's as this does; it needs a program
of others in front of the app and FUSE 2, which Ubuntu 24.04 does not install. The archive is only the app.

Both add the app to the menus with its icon, its links (`SCHEMES`) and its types of files (`CFBundleDocumentTypes` in `PLIST`), and have the licences of
what is in them. Icons are made of `icon.png` without other programs. In `apps/NAME/vein.conf`:

| Setting | |
|---|---|
| `LINUX_PACKAGE` | the package's name; the app's folder unless said |
| `LINUX_MAKER` | who made it: `Ann Example <ann@example.com>` |
| `LINUX_ABOUT` | what it is, in a line |

`apps/NAME/metainfo.xml` takes the place of the short one that is made for app stores. Packing needs no tool of Debian's and works on a Mac. With
`SOURCE_DATE_EPOCH` set the same build gives the same files.
