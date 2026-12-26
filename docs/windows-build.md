# Building for Windows on a Mac

Vein apps for Windows 11 are built on the Mac, for ARM64 and x64. Blood turns the app into LLVM code for Windows, and
clang and lld make that, and the host's one file in C++, into one `.exe`. No Windows machine takes part in a build.

What comes out has run in a virtual machine with Windows 11 on ARM64, the x64 build under its emulation. No real PC has had it yet:
[what is still to try](windows.md#state).

## Once per Mac

```sh
tools/windows/setup
```

It installs LLVM 22, lld 22 and xwin with Homebrew, and has xwin fetch Microsoft's C++ library and Windows SDK
(10.0.26100, for both architectures) into `~/.vein/winsdk`. That takes 2.3 GB with the downloads in
`~/.vein/xwin-cache`, which may be deleted afterwards. Using them means agreeing to the license of the Visual Studio
Build Tools; `setup` says so to xwin. The header and the loader of WebView2, which shows web pages, come from Microsoft's
package on NuGet; they are under the BSD license. Whoever ran `setup` before that was so runs it again. `VEIN_WINSDK` and `VEIN_LLVM` name other places for the headers and for LLVM.

## Compiling C++

```sh
tools/windows/cc -fsyntax-only host/win/core/crash.cpp           # is it right? ARM64
tools/windows/cc --x64 -fsyntax-only host/win/core/crash.cpp     # and for x64
tools/windows/cc -c host/win/core/crash.cpp -o /tmp/crash.obj     # an object
```

`cc` is clang with the flags the build uses, and passes on whatever else you give it:

- C++20 with exceptions, `-O2 -Wall`, for `aarch64-pc-windows-msvc` or `x86_64-pc-windows-msvc`. Both have to compile.
- `UNICODE`, `NOMINMAX` and `WIN32_LEAN_AND_MEAN` are set, and `_WIN32_WINNT` is Windows 10 and later. Include what lean
  `windows.h` leaves out yourself: `ole2.h`, `shellapi.h`, `winsock2.h`, `commdlg.h`.
- WRL (`wrl/client.h` for `ComPtr`) and C++/WinRT (`winrt/...`) are there.
- **Libraries are named in the file that needs them**, so there is no list to edit:
  `#pragma comment(lib, "dwrite.lib")`. Files that use C++/WinRT name `windowsapp.lib`.
- `mf.dll`, `mfplat.dll` and `mfreadwrite.dll`, which some editions of Windows lack, are loaded when something in them is
  called first. Ask `ready()` of `host/win/media/media.blood` before.
- The C++ library goes into the `.exe`, as far as it is used; the C library comes with Windows. Nothing has to be installed beside an app.
- The Mac's disk does not tell `Windows.h` from `windows.h`. Write names in small letters all the same.
- `x64` code runs on ARM64 Windows as well, but ask for the architecture at compile time with `_M_ARM64` and `_M_X64`,
  never for one of them only.

## Building an app

```sh
bin/vein build gallery --windows          # ARM64: build/gallery-windows-arm64/Gallery
bin/vein build gallery --windows --x64    # x64:   build/gallery-windows-x64/Gallery
```

The first build of an app takes about a minute, one without changes a moment. What comes out is a folder to copy as it is:

```
Gallery/
  Gallery.exe
  resources/      locales.bin, fonts/, and what lies in the app's resources folder
```

- **The host**: every `.blood` file in `host/win` and one folder below; for apps that name them in `USES` also
  `host/win/*/use/NAME.blood` and `NAME_….blood`. Each registers itself in its `load`. `host/win/core/crash.cpp` is the one file in C++.
- **What the host has to have**: `wWinMain`, and what Blood calls: `vein_host_measure`, `vein_host_measure_words`,
  `vein_host_measure_base`, `vein_host_measure_native`, `vein_host_char`, `vein_host_stand`, `vein_host_place` and `vein_host_font`, as in
  `host/shared/text.blood` and `plug.blood`. They are in `host/win/text/text.blood` and `host/win/core/loop.blood`.
- **In the `.exe`**: icon 1 (from `icon.png`, 16 to 256 pixels), version information, and a manifest: sharp on every screen
  (`PerMonitorV2`), UTF-8 for the `A` calls and the C library, paths longer than 260 characters, common controls 6. The manifest is
  `tools/windows/app.manifest`; the host needs none of its own.
- **What `Info.plist` is on the Mac** is the resource `VEIN` of type `RT_RCDATA`: UTF-8 lines `key=value` with `app`,
  `name`, `id`, `version`, `build`, `width`, `height`, `min_width`, `min_height`, `schemes` and `languages`, the last two
  with spaces between.
- `Gallery.pdb`, beside the folder, has the names of all functions, for reading a crash report. It is not for users.
- `--dev` leaves Blood's checks and names in, and builds the program as [development](#development) needs it. It lies in
  `build/gallery-windows-arm64-dev/`.
- An x64 app needs a processor with AVX2, as Blood compiles for those (`-march=x86-64-v3`).

## Functions in C of an app

What an app cannot do in Blood it can do in C or C++: every `.cpp` in `apps/APP/native/win` is compiled with the flags above and linked into the
app, and its Blood calls what is `extern "C"` there.

```cpp
// apps/counter/native/win/disk.cpp
#include <cstdint>
#include <windows.h>
extern "C" uint64_t counter_free_space() {
    ULARGE_INTEGER free{};
    return GetDiskFreeSpaceExW(L"C:\\", &free, nullptr, nullptr) ? free.QuadPart : 0;
}
```

```blood
extern service Disk {
    fn free_space() -> u64 = "counter_free_space"
}
```

- The app's `package.blood` has to allow the names: `ffi: .Some { value: Ffi { symbols: ["vein_*", "counter_*"] } }`. `Disk` then goes into the
  `needs` of what calls it, and into the `provide` around `vein.send`.
- Only plain types cross: numbers, addresses, structs. No C++ exception may leave such a function.
- **These files see nothing of the host**: no header of it is on the include path, and none is meant for them. They cannot add a native view, a
  service, a source, a facet or a verb of a script; those are the host's own, in Blood, in `host/win`.
- A function may be called on any thread that Blood runs on. What Windows calls back on a thread of its own must not run Blood: keep what it said,
  and have Blood ask for it.
- `.h` files beside them are found; a change in one compiles all of them again. Libraries are named in the file that needs them.

## How Blood gets there

Blood 0.0.19 knows Windows as a target, with its own code for memory, threads, files, processes and sockets, and needs no
change. It does not write a static library for it, so `bin/vein` has it write LLVM code instead (`--emit cdylib
--emit-ir`), compiles that with the flags Blood names, and links it with the host. Compiled pieces are kept by their
content, so only what changed is compiled again.

The host's files are put together by the linker (`-flto=thin`), as Blood gives the compiler a small function only in the files that
call it themselves, and reading one field of a node was several calls. It takes in only very small functions, so the program does not
grow, and all keep their names for crash reports. `--dev` goes without, for a quicker build.

Blood's own documents call Windows on x64 experimental, and say that ARM64 has never run on a real machine. In a virtual
machine it does.

A Blood program without Vein becomes a console program with

```sh
tools/windows/blood proof.main build/proof/arm64/proof.exe
tools/windows/blood --x64 proof.main build/proof/x64/proof.exe
```

`tools/windows/proof` prints, writes and reads a file, works on several threads and talks to itself over a socket. It
says `ok` or `BAD` for each, and its exit code is how many went wrong.

## Looking at a build without running it

```sh
bin=/opt/homebrew/opt/llvm@22/bin; exe=build/gallery-windows-arm64/Gallery/Gallery.exe
$bin/llvm-readobj --file-headers --coff-resources $exe     # machine, subsystem, icon, manifest, version
$bin/llvm-objdump -p $exe | grep "DLL Name"                # only what comes with Windows
```

## Starting it on Windows

Copy the folder `build/gallery-windows-arm64/Gallery` as a whole, for a PC with an Intel or AMD processor
`build/gallery-windows-x64/Gallery`, over a shared folder, a USB stick or as a .zip, and start `Gallery.exe` in it. Nothing
has to be installed. Not from inside a .zip: the program needs `resources` beside it. Of a program that came from the internet and is not signed,
Windows says that it protected the PC; "More info" has a button that runs it anyway.

`bin/vein run gallery --windows` builds the app and hands it to a command of yours, named in `VEIN_WINDOWS_RUN`. It is
called with the app's folder and the name of its `.exe`; how that gets to a Windows machine and starts there is up to it.

`VEIN_RUN=1` in the environment has the app log to the console it was started from; the log always goes to a debugger
too. `VEIN_DATA`, `VEIN_SIZE`, `VEIN_APPEARANCE`, `VEIN_NOW_MS` and `VEIN_SCRIPT` do what they do on the Mac.

## Development

```sh
bin/vein dev gallery --windows            # shows every save in the app that runs on Windows
bin/vein script gallery my.script --windows
bin/vein check gallery --windows          # the pages of apps/gallery/checks, also from right to left
```

They build with `--dev` and print the folder to copy to the Windows machine. Start the `.exe` there: it is the line to the
Mac, a console window that says what goes on. It fetches what is built from then on, so once is enough, and it finds the
Mac again after either of them slept. Close it to end the app. When no Mac answers for three seconds, it runs the copy beside it.
With `VEIN_WINDOWS_RUN` set, that command is called instead, after four seconds in which nobody came.

- **A save** of Blood code comes as a `.dll` that the running app takes, with its state, as on the Mac. When `State` or `Msg`
  changed, or a file of the host or of the app's resources, the app starts anew. Texts change in place. What does not compile stands in a
  red bar at the bottom of the window.
- **The network**: the Mac listens on a port of its own for each app, only while one of these commands runs. The first time, macOS asks
  whether it may. The copied folder has a file `dev` with the Mac's addresses, the port and a secret, and the Mac keeps
  `dev.key` beside the build. Both sides prove that they know the secret, and all that is sent is signed with it, but **it is
  not encrypted**: in a network of strangers, use a tunnel. `VEIN_DEV_HOST` names other addresses for the Mac; with
  `127.0.0.1` it listens for a tunnel only. Give the development folder to nobody: who has it may talk to your `vein dev`. Delete
  `dev.key` for a new secret, and copy the folder again.
- **What the app saves** while developing is kept apart from the installed app's.
- `script` and `check` wait 300 seconds for a Windows machine, or `VEIN_WINDOWS_WAIT`. What a script writes (`ax`, `shot` and
  others) comes back to the Mac.
- In `checks`, steps with `mac:` are done on Windows as well, for both have a keyboard and a pointer; `win:` is for Windows alone.
  `do` names a command of the Mac and is left out.

## An installer

```sh
bin/vein package gallery --windows          # build/gallery-windows-arm64/Gallery-0.1.0-arm64.exe
bin/vein package gallery --windows --x64    # one for each kind of PC
bin/vein package gallery --windows --zip    # only the app, as updates download it
bin/vein doctor gallery --windows           # is all there that this needs?
```

The installer is one `.exe` with the app in it. It puts the app into the user's own folder for programs
(`%LOCALAPPDATA%\Programs\Gallery`), so nobody has to be an administrator, writes its entry in the Start menu and in Windows' list of
apps, and starts it. Started again, or in a newer version, it replaces the app; while the app runs, it asks to close it. With `--quiet` it asks
nothing, and its exit code is 0 when the app is installed. It speaks the languages Vein's own texts have, of those the app has.

Removing it in Windows' settings takes away the program, its links, types of files, notices, its start at login and the jump
list. What the app saved stays, unless one ticks that it goes too.

An app that is only copied works as well. It has no entry in the Start menu then, and no pinned button that stays through updates.

## Signing

Vein has no certificate and makes none. You name yours, in `apps/NAME/vein.conf` or in the environment, which wins:

| Setting | In the environment | |
|---|---|---|
| `WINDOWS_CERT` | `VEIN_WINDOWS_CERT` | a `.p12` or `.pfx` file with the certificate and its key; from the app's folder, or a whole path. `brew install osslsigncode` signs with it |
| | `VEIN_WINDOWS_PASSWORD` | its password; only here, never in a file of the repository |
| `WINDOWS_SIGN` | `VEIN_WINDOWS_SIGN` | instead: a command that signs the file it is given, in its place. For keys on a token or in a cloud, as certificates bought today have them |
| `WINDOWS_STAMP` | `VEIN_WINDOWS_STAMP` | the server that says when it was signed, for `WINDOWS_CERT`; DigiCert's unless said |

The app's `.exe` and the installer are signed. `package` stops when a file has no signature afterwards. Without either setting it
builds them unsigned and says so: they work, but Windows warns whoever starts one. Keep certificates out of the repository.

## Updates

`desktop.Updates` works as on the Mac, with the same feed and the same key; the feed names Windows' downloads as `windows-aarch64` and
`windows-x86_64`.

```sh
bin/vein package gallery --windows --zip
blood run feed.main -- feed updates.key build/gallery-windows-arm64/package/Gallery \
    build/gallery-windows-arm64/Gallery-0.1.0-arm64.zip https://example.com/Gallery-0.1.0-arm64.zip
```

Run `feed` again for x64 and for the Mac, in the same folder and with the same version, and one `latest.json` serves all. Keep the archive that
`feed` was given: another one, even of the same files, has another checksum.

Before anything of the app is touched, all of this has to be right:

1. The feed is signed by the key whose public half is in the app. Blood checks it, on every system.
2. The download has the size and the SHA-256 that the feed says.
3. It holds one app, with the same id, in the version the feed says, for this kind of PC.
4. When the app that runs is signed, the new one is signed by the same maker, Windows trusts the signature, and nobody took it back.
   When the app that runs is not signed, the first three have to do; a signature that is broken is refused all the same.

Then the files change places by renaming, and when one cannot, all of it is undone. An app in a folder its user may not write to
says that it cannot be updated. Changing the certificate for one of another maker ends updates for the apps signed before: Windows' names for the
maker (name, firm, country) have to stay the same.
