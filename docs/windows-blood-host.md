# The Windows host in Blood

`host/win` moves from C++ to Blood, file by file, and the app works after each. This is for whoever moves a file or writes a
new one. [blood-host.md](blood-host.md) tells the same of the Mac and iOS; what is said there about Blood itself holds here too.

> **Young.** The drop target (`host/win/drop/drop.blood`) works with all of this in Windows, on both processors. WinRT builds
> and has not run yet. The next files that move will show what is missing. A change is made here in the same commit, and named below.

**Changed since the first draft:**

- **An interface between Blood and Blood is a trait in Blood**, not a class in a header: see "An interface of the host's own". The `blood.h` of controls,
  drop, media, overlay and system, and `blood_edit.h`, `blood_fonts.h` and `blood_input.h` of text are gone. `host.TakesCalls` and the others are
  as they were.
- **`bin/vein host` runs the tests of the host** (`host/win/**/*_tests.blood`), which had to be run by hand before. The first time takes most of a
  minute, later ones some seconds: Blood runs only those again that a change reaches.
- **An object released before its state is stored is refused** by the build and `bin/vein host`: see "A state holds objects". New for it: `host.handed(o)`, for
  a function that gives back a state with an object it made.
- `win/api/list` has all that the C++ uses today; its first lines tell how to write a name. Add one on the line of its kind.
- `win.RECT {}` in place of `win.zero_RECT()`; every field has a default.
- `win.cell(v)` for a pointer that may be 0. `win.query` takes its type from the variable: `let o: win.Own<win.IStream> = win.query(i)`.
- **No address of a text or a list any more**, for Blood frees them earlier than one thinks: see "Addresses of texts and lists" below. `t.at()` of
  a `win.w(…)`, `win.Rt.of_units` and `of_bytes` are refused. What had one may have read freed memory.
- **Declarations that were wrong.** Direct2D's and some others said that an argument is one struct where Windows takes several of them, or
  none. Several are a list now: `AddLines`, `AddBeziers`, `CreateGradientStopCollection`, `SetValue` of an effect, `LoadPixelShader`,
  `WaitForMultipleObjects`, and `DrawTextW`, which takes units: `DrawTextW(units, n, …)` in place of `win.w(…)`. One that may be missing is
  an address, 0 for none: the rects of `DrawBitmap`, a brush's properties, `InvalidateRect`, `SetFileTime`. For one that is there:
  `let r = win.cell(rect)`, then `r.at()`. The dashes of `CreateStrokeStyle` are `.None` or `.Some([…])`. The compiler names each place.
- What Windows writes to after the call, or reads while something lives, is an address too: `WinHttpReadData` and `WinHttpWriteData`,
  `GetOverlappedResult`, `IWICStream.InitializeFromMemory`. The memory has to be there for as long.
- The build holds each `@export("Vein…")` against its declaration in C++ (`tools/windows/exports.pl`) and names what differs: a struct by value on
  one side and its address on the other, a missing argument, another size. By value go `plain::` structs and Windows' own.
- Two states of the same name (`win.kind`, `win.fixed`, `host.side`) are refused by the build. A lock may have the name of what it guards.
- `LINE.edit(…)` and `LINE.in_box(…)` change what several threads share. `load` runs before `VeinHookInstead` is asked.
- `host.apart` is Blood now and ends the host when Windows has no thread for it, as `host.thread` does. `VeinApart` is gone.
- **Updates and the installation are Blood.** `desktop/registry.blood` reads and
  writes the user's registry; `host.win.desktop.app.packaged` and `start_next`, `registry.opens` and `icon.of_app` are what they take of `desktop`.
- **Requests are Blood.** `host.win.system.http_win.fetch(ask, state, { s, e => … })` gets something from the web and tells it on the UI thread;
  `answer(e.fetch)` is the head, `drop` ends it. `VeinFetch` is gone.
- **Alerts and printing are Blood.** A dialog of a part's own goes through `host.win.system.dialogs.ask(state, { over, s => … })`: on a thread of
  its own, one after the other.
- **WinRT** is there: `win.factory`, `win.activated`, `win.wait`, and `….of(state, { … })` for events and ends. See "WinRT" below.
- `host.thread` for a loop on a thread of its own; `VeinAppTrap`, `VeinAppTrapMessage`, `VeinAppAgain` and `VeinAppThreadLeave` for who runs code of the app's.
  They are Blood now; the name `"vein_app.NAME"` in an `extern service` is a function of the app's runtime.
- **`crash.cpp` stays C++**, and is the only file that does. See "Why `crash.cpp` stays C++" below.
- **Memory that is free goes back to Windows when the outermost callback of a thread is over**, no longer after each one that Windows
  calls from inside a call of yours. A loop that runs for long and waits calls `win.give_back()` before the wait: see "Threads".
- **A thing that others know by its address**, as a node or a window: `win.state_of(box)` and `win.box_of(state)`. See the end of "Interfaces and who owns an object". `List.all` and
  `List.put` read and write a whole list at once.
- When the build says no more than "the request is invalid", `bin/vein` tells now what that has meant so far, and names the longest functions.
- **The clipboard and dragging out are Blood**: `host.win.drop.board` and `host.win.drop.carry`; docs/windows.md, section 7, tells which
  function is for what. `VeinBoard…`, `VeinHeld…`, `VeinCarryText`, `VeinDropTakes`, `VeinDropFilesWanted`, `VeinKeepPicture`,
  `VeinRichCopy`, `VeinMediaCarried`, `VeinClipboard` and `VeinSetClipboard` are not in `host.C` any more. `TakesCalls` is in
  `drop/drop.blood` and has a fourth method, `carried`, in place of the function that `VeinCarryText` got: whoever has `TakesCalls` gives it.
- **The conversation with the app is Blood**: `host.win.core.loop` has `event`, `at`, `put_away`, `tell`, `environment_changed`, `start`, `use_code`
  and the rest of what `loop.cpp` was. `host.at`, `host.emit`, `host.reply`, `host.on_facet` and the others are as they were. The hooks for
  `exec`, `pickFolder`, `copy`, `watch`, `round`, `coming` and `settled` are its own now, only as `VeinHook…`: `hooks()` has them no more.
  A message is handled between `host.win.core.loop.handling(true)` and `handling(false)`; `vein dev` comes in between with `VeinUseCode`.
- **A `VEIN_LOAD` runs when the host's Blood is ready**, right before the first `load`, no longer before `wWinMain`. Nothing before that may
  touch the tree, the registry, `hooks()` or a timer.
- `win.Two64`, for a field that lies where Blood cannot put it: `hwndParent: win.two64(w.raw)`, and `x.hwndParent.whole()`.
- **A node's children, `from`, motion's `way` and the core's `last` are read and written by node.blood** where they lie: `n.child_list()`,
  `put_child`, `take_child`, `set_children`, `put_before`; `n.from()` and `set_from`; `n.way(rests)`, `set_way`, `end_way`; `n.covered()` and
  `set_covered`. The children are a `win.List` that the node holds. What `axPieces` answers into is a `win.List<host.Piece>`, and
  `VeinAccessPieces` is Blood's. `VeinNodeChildren`, `VeinNodeWay`, `VeinCoveredOf` and the like are gone.

- **The start, the loop and time are Blood**: `core/main.blood` and `core/time.blood`. `host.win.core.main.variable("NAME")` reads the environment and
  `host.file` finds a path, in place of `VeinVariable` and `VeinFile`; `VeinPost`, `VeinAfter`, `VeinFrames` and the like are exports of theirs.
- **What only `vein dev` has** is the part `dev`, in `core/use`: `--dev` names it as an app names one in `USES`.

## What is where

| Place | What |
|---|---|
| `win/*.blood` | the bridge, namespace `win`: interfaces, objects made in Blood, state, memory, text, failures |
| `win/api/*.blood` | what the host uses of Windows, namespace `win`: functions, interfaces, structs, constants. **Generated**; never edit it |
| `win/api/list` | the names that are generated |
| `tools/windows/bind` | writes `win/api` and `host/win/api.blood` from Microsoft's headers and the host's own |
| `host/win/**/*.blood` | the host's own code, namespace by its path: `host/win/drop/drop.blood` is `host.win.drop.drop` |
| `host/win/<part>/use/NAME.blood`, `NAME_….blood` | the same, only in apps that name `NAME` in `USES`; what is C++ of it still is `NAME_….cpp` beside |
| `host/win/blood.blood` | what is the same for all of it: `host.win.All`, `host.later`, `host.work` |
| `host/win/api.blood` | the host's C++ as Blood sees it: `host.C`, structs. **Generated** from `host/win/host.h` and each `blood.h`, and from the traits in `host/win` whose names end in `Calls` |
| `host/win/blood.h`, `host/win/<part>/blood.h` | what Blood uses of the C++: functions named `Vein…`, written in a `flat.cpp` beside. Each part has its own |
| `host/win/node.blood` | nodes, windows, drawing: `host.Node`, `host.Window`, `host.Draw`, `host.Reader`, `host.Point` |

| Command | |
|---|---|
| `bin/vein host` | checks all Blood of the host, for Windows too, and runs the tests in `host/win` (`NAME_tests.blood`) on the Mac. Run it all the time |
| `tools/windows/bind` | after a change of `win/api/list`, `host/win/host.h` or a `blood.h`, or of a trait whose name ends in `Calls` |
| `tools/windows/bind --check` | whether the generated files are what the headers say |
| `bin/vein build gallery --windows`, `--windows --x64` | finds what the check does not: a C symbol that is missing |

Every function that talks to Windows or to the rest of the host says `needs { host.win.All, std.Unsafe }`.

## Calling Windows

Functions, interfaces, structs and constants have Microsoft's names. Is one missing, add its name to `win/api/list` and run
`tools/windows/bind`. The order of an interface's methods, the layout of a struct and the value of a constant come from the
headers, and both processors have to agree, so there is nothing to type and nothing to get wrong.

```blood
let hr = win.SetWindowTextW(w, win.w("Open"))
if win.IsWindowVisible(w) == 0 { return }
let r = win.RECT {}
let _ = win.GetClientRect(w, mut r)
```

| In C | In Blood |
|---|---|
| `HWND`, `HDC`, `HICON`… | a type of its own with `raw`: `win.HWND { raw: 0 }` for none. As another kind of handle: `win.HGDIOBJ { raw: font.raw }` |
| `BOOL`, `int`, `LONG`, `HRESULT` | `i32`. `BOOL` is not `bool`: compare with 0 |
| `UINT`, `DWORD`, an enum, flags | `u32`; an enum with values below 0 is `i32` |
| `LPARAM`, `LRESULT` / `WPARAM`, `SIZE_T`, any pointer without a better type | `i64` / `u64` |
| a text that goes in, `LPCWSTR` | `win.Wide`: `win.w("Open")`, `win.no_text()`, `win.numbered(win.IDC_ARROW)` for a resource |
| a struct that goes in, `const RECT *` | the struct. Where none is allowed: its address, `u64`, 0 for none; see below |
| one value that comes back, `RECT *`, `UINT *` | `mut` |
| an array with its length | `[T]`, as `[u16]`; the length is still an argument, as in C |
| an interface that goes in | the interface; `win.IDataObject { raw: 0 }` for none |
| an interface that comes back | `mut out: win.Own<win.IDataObject>` |
| a callback | its address: `win.Code.WNDPROC({ w, m, a, b => … })` |

Structs are plain Blood structs with C's names (a name that Blood has itself gets a `_`: `type_`). A field that is left out is 0: `win.RECT {}`, `win.WNDCLASSEXW { cbSize: win.size_WNDCLASSEXW, … }`. A `cbSize` is `win.size_X`. Of a `union` the list says which part is there.

### Addresses of texts and lists

**Blood frees a value right after its last use, not at the end of the block.** An address is a number, and no use of what lies there:

```blood
let t = win.w("Open")
let at = t.at()          // refused, for here `t` would be freed
win.Call(at)             // and Windows would read what is there now
```

- A call that takes a `win.Wide` or a list keeps it for as long as it runs: `win.SetWindowTextW(w, win.w("Open"))`, `d.DrawTextW(units, n, …)`.
- An address for one call or a few: `win.w("Open").lent({ at => … })`, `win.lent_bytes(bytes, { at => … })`, `win.lent_units(…)`. Nothing is
  copied. What is inside cannot use `?`: let the block answer the `HRESULT`. A `host.Reader` on bytes of your own is made in there too.
- An address in a struct, or for what Windows reads later: `let title = win.wide("Open")`, `defer title.release()`, then `title.at()`. The
  same with `win.cells(list)`, for any type, and `win.cells_of_bytes(bytes)`. The compiler sees to `release`.

### Values that may be none

What a call wants as `u64` because it may be none is an address. `win.cell` makes room for a value that has one:

```blood
let n = win.cell(0u32)          // or win.cells([a, b]) for several, read with n.nth(i)
defer n.release()
if win.WriteFile(f, at, size, n.at(), 0) != 0 { done += n.get() }
```

**A .dll or function that not every Windows has** is marked `?` in the list. It is looked for when it is first called; without
it the call answers `win.MISSING`, a failed `HRESULT`, or 0 for functions with other answers, and `win.has_X()` tells.

### What the bridge has no name for

A GUID that a header makes of braces, as softpub.h does `WINTRUST_ACTION_GENERIC_VERIFY_V2`, is a `const` with the header's numbers:
`GENERIC_VERIFY_V2` in `update/trust.blood`. The rest goes through one small function in the part's `blood.h` and `flat.cpp`:

- **A function that no header declares**, as `RtlGetVersion`: a function that looks it up with `GetProcAddress` and calls it.
- **A C++ function that takes a `std::function`**: its view takes a plain function with an `IUnknown *data` last, and `data` itself.
  `held<void>(f, data)` in `core/flat.cpp`, or a lambda with a `Com<IUnknown>` of `data`, makes the `std::function` of them and keeps the state for
  as long as that lives. `VeinAfterCommit` is written so. In Blood `data` is `win.boxed(state)`, released after the call, and the
  function begins with `win.unboxed<T>(box)`.
- **A helper of yours that takes a closure and hands it to C** is `@inline`. Without that it passes `bin/vein host`, and the build for Windows refuses it.

## Interfaces and who owns an object

An interface is a plain value, the address of an object: `win.IDropTarget`. It has the methods of the interface and of those
it inherits from. **It keeps nothing alive.** Calling a method of none (`raw` 0) answers `E_POINTER`.

`win.Own<I>` is a reference that has to be given back. The compiler refuses a function that forgets it or gives it back twice:

```blood
fn drawn(target: win.ID2D1RenderTarget) needs { host.win.All, std.Unsafe } fails { win.Failed } {
    let brush = win.none<win.ID2D1SolidColorBrush>()
    let hr = target.CreateSolidColorBrush(color, 0, mut brush)
    defer brush.release()
    win.check(hr)?
    target.FillRectangle(r, win.ID2D1Brush { raw: brush.it().raw })
}
```

| | |
|---|---|
| `win.none<I>()` | nothing yet, for a call to fill |
| `o.it()` | the interface, to call it or to pass it on |
| `o.release()` | gives it back. Write it as a `defer` right after the call that filled it |
| `win.own(i)` | one more reference to an object that another holds |
| `let o: win.Own<win.IStream> = win.query(i)` | the object by another interface; `empty()` when it has none |
| `win.strong(i)` | to put it in a state: the state counts it itself, so the `Own` is still released, but only after the state is stored: `strong` alone counts nothing |
| `host.handed(o)` | the same for a state that this function gives back and its caller stores. It takes the `Own` and releases it when the loop goes on |

**A state holds objects** with `win.Strong<I>`, as a member that is a `ComPtr`. States are the `T` of an object made in Blood, a
`win.Fixed` (a `static` of C), what a node remembers, and what `later` and `work` carry. When another object is put there, or none,
the old one is let go at once. So what you took out of a state with `get()` may be gone after an edit of it; `win.own(s.x.get())`
where you need it longer. The same goes for a `win.Text` or an item of a `win.List`: read it before you take it out of the state or the list.

**Release only after the state is stored.** Until then a `win.strong` is an address and nothing more, and what nobody else holds is gone
with the `release`, also with a `defer` before the function gives the state back:

```blood
    // Wrong: `style` is gone before KEPT counts it.           // Right
    let kept = win.strong(style.it())                          let kept = win.strong(style.it())
    style.release()                                            KEPT.edit({ mut k => k.round = kept })
    KEPT.edit({ mut k => k.round = kept })                     style.release()

    // Wrong: the caller stores what is gone.                  // Right
    let made: win.Own<win.IUnknown> = TCP.make()               let made: win.Own<win.IUnknown> = TCP.make()
    defer made.release()                                       start(made.it())
    start(made.it())                                           Listening { me: host.handed(made) }
    Listening { me: win.strong(made.it()) }
```

The compiler cannot tell. `tools/windows/held.pl` can: every build for Windows and `bin/vein host` run it, and it names the line. It
follows an object through the names, structs and closures of one function; what goes on through another function it does not see.

A state is a `Copy` struct that starts as zeros. A `Vec`, a `str` or a `Map` cannot be in it. In their place: `win.Text`,
`win.List<T>`, `win.Table<T>`, which many can hold; `win.List` and `win.Table` are one list for all who hold it.

**A thing that others know by its address**, for as long as it lives, is a box: a node, a window. Its handle is the address of its state, so a
field that holds nothing is read and written where it lies, and what holds something goes through the box.

```blood
@derive(Copy) @repr(C) struct Fields { calls: u64, slot: u32, kind: u32, …, children: win.List<host.Node>, … }

let n = host.Node { raw: win.state_of(win.IUnknown { raw: win.boxed(fields).give() }) }      // it lives until the last line
win.set_at<u32>(n.raw + 8, slot)                                                             // a field alone
win.in_box<Fields, ()>(win.box_of(n.raw), { mut f => f.children.push(one) })                 // one that holds
win.let_loose(win.box_of(n.raw).raw)                                                         // its fields let go of what they hold
```

`in_box` reads all fields and writes all back, so nothing inside may write one by its address, or call what does. Once a list is there, all
who read it have the same one: `win.nth<win.List<host.Node>>(n.raw + 64, 0).push(one)` needs no `in_box`. With 456 bytes of fields, on a
Mac: 20,000 nodes with a side each are made in 12 ms, gone through in 0.2 ms, and a million fields found by slot and written in 11 ms.

## WinRT

Toasts, speech, Hello, sharing and other newer parts of Windows. In C++ that was C++/WinRT; here it is COM as above, with texts as `str`:

```blood
fn asked() -> bool needs { host.win.All, std.Unsafe } fails { win.Failed } {   // on a thread of the pool
    let v: win.Own<win.IUserConsentVerifierStatics> = win.factory(win.RuntimeClass_Windows_Security_Credentials_UI_UserConsentVerifier)?
    defer v.release()
    let op = win.none<win.IAsyncOperation_UserConsentVerificationResult>()
    defer op.release()
    win.check(v.it().RequestVerificationAsync("Open the vault", mut op))?
    win.wait(op.it())?
    let result = win.UserConsentVerificationResult_Canceled
    win.check(op.it().GetResults(mut result))?
    result == win.UserConsentVerificationResult_Verified
}
```

- **What a class does without an object** and what makes one with arguments are interfaces of its factory, `I…Statics` and `I…Factory`:
  `win.factory(NAME)`. An object of a class that needs nothing: `win.activated(NAME)`. A thread needs no `CoInitializeEx` before.
- **Interfaces** have their plain name. A class is used by them: `IDataPackage`, and `win.query` for `IDataPackage3`. One that
  the older half of Windows has too has a longer one: `SpeechRecognition_ISpeechRecognizer`. Which interface a
  method is on stands in Microsoft's documentation of the class, or in the headers under `winrt` in the SDK.
- **`IAsyncOperation<StorageFile>`** is `win.IAsyncOperation_StorageFile`, `IVectorView<…>` and the others the same way.
- **An operation:** `win.wait` on a thread of the pool. On the UI thread `put_Completed`, with an object that is told the end.
- **An event or an end** is told to an object with a state, made in one line. WinRT calls it on any thread, so it posts what is the UI's:

```blood
let told = win.ITypedEventHandler_Geolocator_PositionChangedEventArgs.of(Following { at }, { s, _, _ => host.later(s, { s => moved(s) }) })
defer told.release()
let token = win.EventRegistrationToken {}
win.check(locator.it().add_PositionChanged(told.it(), mut token))?          // the token goes into the state, for `remove_PositionChanged`
```

- **A number where WinRT wants an `IReference<uint32_t>`** is `CreateUInt32` of `IPropertyValueStatics`, with `win.query` for `win.IReference_UINT32`.
- **What went wrong** in words is `win.reason(hr)`, right after, on the same thread.
- In an object made in Blood a text comes as a `win.HSTRING`: `win.text_in(h)`. Its owner keeps it.

## An object that Windows calls

```blood
namespace host.win.drop.door

@derive(Copy) struct Door { window: win.HWND, over: win.Strong<win.IDataObject> }
const DOOR: win.Kind<Door> = win.kind("host.win.drop.door")

pub fn load() needs { host.win.All, std.Unsafe } {
    DOOR.begin()
    let t: win.IDropTarget = DOOR.face()
    win.IDropTarget_on.DragEnter(t, { me, data, keys, move at, effect => enter(me, data, at, effect) })
    win.IDropTarget_on.DragOver(t, { me, keys, move at, effect => over(me, at, effect) })
    win.IDropTarget_on.DragLeave(t, { me => left(me) })
    win.IDropTarget_on.Drop(t, { me, data, keys, move at, effect => dropped(me, data, at, effect) })
    DOOR.done()
}

pub fn open(w: win.HWND) needs { host.win.All, std.Unsafe } {
    let door: win.Own<win.IDropTarget> = DOOR.make()
    defer door.release()
    DOOR.edit(door.it(), { mut s => s.window = w })
    let _ = win.RegisterDragDrop(w, door.it())
}

fn enter(me: win.IDropTarget, data: win.IDataObject, at: win.POINTL, effect: win.OutU32) -> i32 needs { host.win.All, std.Unsafe } {
    DOOR.edit(me, { mut s => s.over = win.strong(data) })
    effect.set(win.DROPEFFECT_COPY)
    win.S_OK
}
```

- `load` runs once at the start of the app, before there is a window. A file with a `load` needs to be named nowhere.
- Mark the interface in the list with `+` to get its `…_on`. `QueryInterface`, `AddRef` and `Release` are there by themselves.
  There may be as many as you like: their methods are all in one `extern service`.
- **Several interfaces:** `let u: win.ITfInputScope = KIND.face()` and its methods. The object answers for each, and for what each
  inherits from. The first is its identity. `KIND.as<win.ITfInputScope>(me)` is the same object by another of them.
- **The closures capture nothing.** They are C functions; what they need is in the state. The build refuses one that captures.
- **Not too many in one function.** `bin/vein host` accepts it, but Blood ends the build with "the request is invalid", and `bin/vein` names
  the longest ones then. From about 48 on it may happen: register them in several functions, as `load` of rich/node.blood does.
  Every service in the bundle of that function counts too, so what you add there of your own should be few services, not one for each thing.
- A struct by value is `move` in the closure, and the compiler says so.
- `done` ends the app when a method is missing. `win.rest(t)` before it lets the others answer `E_NOTIMPL`.
- `win.IDropTarget_on.last(t, { me => … })` is for what has to happen when the object ends. What its state holds is let go by itself.
- Of an object that comes in as an argument, you hold nothing. Keep it in a state, or `win.own` it.
- An object that you give back goes with `out.give(win.own(x))`, a text with `out.set(win.given("…"))` where the caller frees it.
- A method that **returns a struct** gets the place for it as the first argument after `me` and answers that address, on both
  processors: the generated signatures have it so.
- `KIND.edit` inside an `edit` of the same object ends the app. Do not call Windows in an edit; it may call back.
- Interfaces that are not COM's, those of XAudio2, have no `AddRef` and `Release`. `Own.release`, `win.own` and `win.strong` count nothing for
  them: `DestroyVoice` ends a voice. An object of ours with one of them has `win.IUnknown` as its first face, and is held by that.

## Callbacks, threads and timers

A window procedure, a timer or a hook is `win.Code.` and the name of its type: `win.Code.WNDPROC({ w, message, a, b => heard(w, message, a, b) })`.

| | |
|---|---|
| `host.later(state, { s => … })` | on the UI thread, after what runs now. From any thread |
| `host.work(state, { s => … })` | on a thread of Windows' pool |
| `host.after(seconds, state, { s => … })`, `host.every(…)` | on the UI thread, once later or again and again, until `host.cancel` |
| `host.apart(state, { s => … })` | on a thread of its own with a COM apartment, for what waits long |
| `host.thread("vein.frames", 256 << 10, state, { s => … })` | on an ordinary thread of its own without COM, for a loop that waits for the system |
| `win.lock("name").with({ … })` | a `Fixed` that several threads use |

`state` is a `Copy` struct (or a number): no `Vec`, `str` or `Map`. What needs those lies on the heap, in a `Kept`
([kept.blood](../host/win/code/kept.blood) says how), and the state holds where. It carries `win.Strong`s
safely to where it is used. The closures capture nothing.

- The UI thread is a single-threaded apartment: its objects are only called there. A thread of the pool that uses COM begins with
  `win.CoInitializeEx` and ends with `win.CoUninitialize`.
- Blood runs on any thread that Windows calls it on, with the same code.
- `load` runs before everything else, also before COM and the UI thread's messages, so that it can answer for `VeinHookInstead`: it
  registers, and makes nothing of Windows'. What the app needs at its start is made in `host.at_launch`.
- An object that Windows calls on several threads locks what it shares. `KIND.agile()` says that it may be called on any thread.
- **A thread's memory** needs no care. Each runtime of Blood, the host's and the app's, gives back what it had for a thread when that
  thread ends, also for one that used both, and for one that Windows made.
- **Free memory** goes back to Windows when the outermost callback of a thread is over, not after one that Windows calls from inside a
  call of yours. A loop on a thread is inside its first callback for as long as it runs, so it says itself when: `win.give_back()` before a
  wait that may take long, as `work` of text/spell.blood does. Not while there is more to do, for what is
  given back has to be got again: `labor` of picture/workers.blood asks first whether it would have to wait.
- **The app's Blood** is reached by the C names it exports (`vein_open`, `vein_send`, `vein_take`), in an `extern service`. What it has of
  its runtime has the same names as the host's own, so those are `host.C.VeinAppTrap()`, `VeinAppTrapMessage()` and `VeinAppThreadLeave()`: a trap
  in the app's code is not one of the host's, and the call answers 0. Ask on the same thread, right after the call. The last one gives
  the thread's memory back before it ends, for one that lies idle. `VeinAppAgain()` is for code that is tried out, as in `vein dev`: after a
  trap the app may be called again. Another function of the app's runtime is `"vein_app.NAME"` in an `extern service`. A thread that runs code of the app's has 8 MB of stack.
- **What takes long** has a thread of its own, `host.apart` or `host.thread`: `host.work` lends one of a pool that others wait for.
- **A loop on a thread** has a way out, or Blood refuses it: `if win.WaitForSingleObject(s.wanted, win.INFINITE) != 0 { break }`.

### Callbacks on threads of Windows'

WinHTTP, the thread pool and others call on threads of their own, several at once, and also from inside of a call that we make. The
state goes along as the number that Windows passes on, a box that is counted as an object is:

```blood
@derive(Copy) struct Asked { heard: u64, room: u64 }
priv const LINE: win.Lock = win.lock("host.win.system.asked")

    let box = win.boxed(Asked { heard: 0, room })
    win.held(box.it().raw)                       // Windows holds it too, from here to HANDLE_CLOSING
    let _ = win.WinHttpSendRequest(request, win.no_text(), 0, 0, 0, 0, box.it().raw)

fn heard(h: win.HINTERNET, context: u64, what: u32, info: u64, n: u32) needs { host.win.All, std.Unsafe } {
    if context == 0 { return }
    let s = LINE.in_box<Asked>(win.IUnknown { raw: context }, { mut s => s.heard += 1 })
    // `s` is the state as it was then. Without the lock from here on: what is called now may come back in here.
    if what == win.WINHTTP_CALLBACK_STATUS_HANDLE_CLOSING { win.let_loose(context) }
}
```

`LINE.edit(FIXED, { mut s => … })` is the same for a `win.Fixed`. Inside of either only the state is changed: a call that comes back there
waits for itself. In place of `LINE.with({ => FIXED.edit({ mut s => … }) })`, which Blood refuses when the inner block uses something
from around it. What belongs to the UI thread is told by `host.later`.

A buffer or an `OVERLAPPED` that Windows writes to after the call has returned lies in memory of its own (`win.CoTaskMemAlloc`), never in
a `let`. Where Windows wants no address in asynchronous use, the argument is a `u64` and 0 is none.

## When something fails

- **A failed `HRESULT`** is a value like others. `win.check(hr)?` in a function that `fails { win.Failed }` stops there and gives back
  what is held. At a method that Windows calls, turn it into an answer: `carried(me) catch { win.Failed { code } => code }`.
- **`GetLastError`:** `win.last()` right after the call, as an `HRESULT`.
- **A trap** (an index out of range, an overflow) ends the app, as a crash of the C++ does, also in a function that Windows calls. The
  message on the screen, the log and the crash report say what it was and in which function, not on which line: `bounds_check in
  host.win.drop.drop.over: index 900 out of bounds for len 2`. The report has the stack, with what called it.
- **Memory written where it should not be** shows long after. Windows' page heap stops the program at that very place, and the crash
  report names it. In a terminal of an administrator, under `HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Image File Execution Options`,
  a key with the program's name (`Gallery.exe`) and two numbers in it: `GlobalFlag` 0x02000000 and `PageHeapFlags` 3. Take the key away after.
- **C++ exceptions** must not come up through Blood. A C++ function that Blood calls catches its own.

### Why `crash.cpp` stays C++

`host/win/core/crash.cpp` writes the report when the app has crashed. It is the one file of the host that stays C++ for good; everything else
becomes Blood. Code of Blood's needs a stack, sound memory and its runtime. After a crash any of these may be what broke, or the thread that
crashed may hold a lock that the runtime waits for. The report would then be lost for the worst crashes, where it is needed most.

So the file stands on its own. It includes `crash.h` and what comes with Windows and C++, never `core.h` or `host.h`, and calls nothing of the
rest of the host. What a report says of the app it is told at the start, by `VeinCrashReports`. Two ways lead into it from Blood:
`VeinTrapped`, where a trap ends, and `VeinHalt`, which `win.halt` calls. Whoever adds something to it keeps it that way.

## The rest of the host, seen from Blood

What is still C++ is there in two layers. `host.C.Vein…` are the functions of `host/win/blood.h`, one for nearly everything
`host.h` has. `host/win/node.blood` and `host/win/blood.blood` make of them what you use:

| | |
|---|---|
| `host.Node`, `host.Window`, `host.Draw`, `host.Key` | addresses, `raw` 0 for none. They keep nothing alive |
| `n.slot()`, `n.kind()`, `n.drawn()`, `n.paint()`, `n.state()`… | the fields of a node, read where they are. `n.all()` is its room from 0, 0 |
| `n.set_role(…)`, `n.put_frame(…)` | writes a field, and does nothing else |
| `n.children()`, `n.window()`, `n.local(p)`, `n.redraw()`, `n.outline(0.0)` | the methods of `Node` |
| `n.emit(code, b, body)`, `n.emit_text(code, b, "…")` | tells the app. It comes last: the app may take the node away |
| `n.keep()`, then `r.get()` | a `host.Ref` to a node, for a state. None when the node is gone, so ask `n.empty()` |
| `host.at(slot)`, `host.window_of(hwnd)`, `host.front()` | finds one |
| `host.under_where(w, p, state, { n, s => … })` | the uppermost node at a point that is wanted |
| `host.Reader`, `host.bytes()` | reads what the app sent, and writes what goes back |

Never keep a `host.Node` in a state: a `host.Ref` in its place. A `Reader` that comes from C++ is good until the function returns, or
until the next call that gives one: take out of it what you need.

```blood
pub fn load() needs { host.win.All, std.Unsafe } {
    host.on_facet(13, { slot, n, move bytes => looked(n, bytes) })
    host.on_call("say", { request, move args => answer(request, args) })
}
fn answer(request: u32, args: host.Reader) needs { host.win.All, std.Unsafe } {
    let r = args
    host.reply(request, 0, host.of("so: ${r.str()}"))
}
```

`host.on_kind`, `on_native`, `on_sized`, `on_source`, `on_verb`, `at_launch` and `at_end` register the same way. The hooks of `host.h` are
`host.C.VeinHook…`, and to ask or tell those who listen, `VeinAsk…` and `VeinTold…`.

**A closure that is handed to C calls one named function.** No closure and no block of several lines inside of it: what happens is in
the function, which has a name in a crash report and its `needs` written down. A function that calls itself again later, through
`host.after` or `host.later`, does it by a second one: `{ t => again(t) }`.

**A `Point`, `Size` or `Rect` by value is `move p`** in a closure for C++. Without it the compiler refuses the closure. In an `@export` it
says nothing: `p: host.Point` there is an address, and the function reads rubbish. Write `move p: host.Point`.

### What a part keeps on a node

```blood
@derive(Copy) struct Look { times: u32, what: win.Text }
const LOOK: host.Side<Look> = host.side("host.win.draw.look")

fn looked(n: host.Node, bytes: host.Reader) needs { host.win.All, std.Unsafe } {
    if n.empty() { return }
    if !bytes.has() { LOOK.drop(n); return }
    let r = bytes
    let what = win.kept(r.str())
    LOOK.edit(n, { mut s => s.times += 1; s.what = what })
    n.redraw()
}
```

`find` gives an `Option`, `edit` makes the state from zeros where there is none, `drop` takes it away. It goes with the node. In C++ this
was an `Extra`. The `Extra`s that C++ still has are not seen from Blood.

**An `Extra` or a `Decor` moves with all that reads it.** Nearly every one is declared in the only file that says `n->get<T>()`, and goes with
that file. Where some of its readers stay C++ for a while, they get **one export for the whole of it**, not one for each field:

```cpp
struct Kept { float shown; bool open; };              // a plain struct, in the part's blood.h; `@derive(Copy) @repr(C)` in Blood
extern "C" bool VeinKept(const Node *n, Kept *out);   // false where there is none: `if (Kept k; VeinKept(n, &k)) …`
```

What C++ wrote into it (`n->ensure<T>().open = true`) becomes a function that says what is meant, `VeinKeptOpen(n)`: the Blood behind it
changes the state and does what follows from it. `Lit` is the one that parts share: `VeinNodeLit` and `VeinNodeSetLit`.

### Drawing

`d.dc()` is the Direct2D context, with everything set for the node: its corner is 0, 0. All of Direct2D is there as `win.`.

```blood
fn draw(me: host.NodeCalls, n: host.Node, d: host.Draw) needs { host.win.All, std.Unsafe } {
    d.dc().FillRectangle(n.all().d2d(), host.brush(host.color(n.paint().bg)))
}
```

- `host.color` turns a color of the app's into what it is now, light or dark. `host.brush` lends one brush: use it before you ask for
  another. Nothing is made anew for a frame.
- Layers and clips go through `host.C.VeinEnterLayer`, `VeinEnterClip` and `VeinLeave`, which must pair.
- Pictures, shadows and gradients that cost something to make are kept in the state as `win.Strong`. `host.gfx().generation` tells when
  the device is another one and they have to be made again.

### What another part has

A part that has something for Blood says so in a `blood.h` in its own folder, with the functions in a `flat.cpp` beside it.
`tools/windows/bind` finds each of them.

```cpp
extern "C" {
bool VeinMakeFolder(const char *path, uint64_t length);
plain::Reader VeinLongPath(const char *path, uint64_t length);
}
```

- Names begin with `Vein`; those of an interface end with `Calls`.
- A text or bytes go in as an address and a `uint64_t`: one `[u8]` in Blood, `host.of("…")`.
- A text or a list comes back as a `plain::Reader` made with `lend(…)`; one text is `.rest()`, a list `.strs()`.
  There is room for one: read it before you ask C++ for the next, and `host.app_name()` and the folders ask too.
- **By value only what is a struct in C too:** `plain::Point`, not `Point`. A struct whose members have values of their own travels in
  other registers on ARM64. `plain::of(p)` turns one into the other. The generator refuses the wrong one.
- An interface that is handed over is one the caller releases: say so in the comment, and `win.owned(….raw)` it in Blood.
- An exception ends in the function.

## A node made in Blood

An object with `host.NodeCalls` is what a class derived from `Node` was. The node comes with each call; the state is the members.

```blood
namespace host.win.controls.bell

@derive(Copy) struct Bell { said: win.Text, off: bool, held: bool, over: bool }
const BELL: win.Kind<Bell> = win.kind("host.win.controls.bell")

pub fn load() needs { host.win.All, std.Unsafe } {
    BELL.begin()
    let t: host.NodeCalls = BELL.face()
    host.NodeCalls_on.args(t, { me, n, move r => set(me, n, r) })
    host.NodeCalls_on.draw(t, { me, n, d => draw(me, n, d) })
    host.NodeCalls_on.press(t, { me, n, p => press(me, n, p) })
    host.NodeCalls_on.key(t, { me, n, k => key(me, n, k) })
    host.NodeCalls_on.focusable(t, { me, _ => usable(me) })
    win.like(t, host.plain())
    BELL.done()
    host.on_sized("bell", { => host.made(BELL) }, { move args, room => size(args, room) })
}

fn set(me: host.NodeCalls, n: host.Node, args: host.Reader) needs { host.win.All, std.Unsafe } {
    let r = args
    let said = win.kept(r.str())
    let off = r.flag()
    BELL.edit(me, { mut s => s.said = said; s.off = off })
    n.redraw()
}
fn key(me: host.NodeCalls, n: host.Node, k: host.Key) -> bool needs { host.win.All, std.Unsafe } {
    if !k.down() || !k.means("space") { return false }
    n.emit(4200, 1.0, [])
    true
}
```

- `win.like(t, host.plain())` gives it, for every method it has none of its own for, what `Node` does. To do that as well, call it:
  `host.plain().setPaint(n, p)`.
- `host.its()` does what *a* node does, whoever made it: `host.its().inside(n)`.
- `n.has(BELL)` tells whether a node is of this kind, and `BELL.state(n.calls())` is then its state. This is what `dynamic_cast` was.
- `gone` is called when the node goes. What the state holds is let go by itself.
- While `make` runs the node has no slot yet, and `n.keep()` refers to nothing. It does from the first `args` on, or after `VeinPutIn`.
- For a kind of node instead of a component: `host.on_kind(host.K_SWITCH, { slot, parent => host.made(SWITCH) })`.

**What it says of itself**, and what an Edit menu does with it, are further interfaces of the same object, before `done`. access/speakers.blood
finds them by asking the object:

```blood
    let s: host.SpeaksCalls = BELL.face()
    host.SpeaksCalls_on.axAbout(s, { me, _, _, mut says, texts => about(me, mut says, texts) })
    host.SpeaksCalls_on.axPress(s, { me, n, _ => pressed(n) })
    win.like(s, host.C.VeinPlainSpeaks())

fn about(me: host.SpeaksCalls, mut says: host.Says, texts: host.About) needs { host.win.All, std.Unsafe } {
    let s = BELL.state(me)
    says.role = host.R_BUTTON
    says.disabled = s.off
    texts.say(host.ABOUT_NAME, s.said.get())
}
```

**A decoration** is an object with `host.DecorCalls`, `win.like(t, host.C.VeinPlainDecor())`, put on any node by a name:
`n.decorate(GLOW, "host.win.draw.glow")`, then `GLOW.edit(n.decor("host.win.draw.glow"), …)`, and `n.undecorate("host.win.draw.glow")`.

## An interface of the host's own

What one part asks of another is an interface when many can answer it: who hears the color panel, what a control does. It is declared once, in
the file that calls it:

```blood
/// Who hears the color panel or the font panel.
// id 6b1f0a52-3c1e-4d0c-9a51-7d1be5a10091
pub trait PanelCalls {
    fn color(argb: u32)
    fn font(family: [u8], size: f32)
    fn closed()
}
```

After a change of it run `tools/windows/bind`. It writes `host.PanelCalls`, to call one, and `host.PanelCalls_on`, to make one, as for the interfaces
of Windows. The trait itself is only the declaration: nothing implements or names it.

- The name ends in `Calls`, and each method is one line. The `id` is any that no other has: `uuidgen`, in small letters.
- Types are written with their namespace, `host.Node`, `win.RECT`. A list is given as `[u8]`.
- A struct that comes back is `mut out: host.Rect`; no method returns one. One that goes in as `p: host.Press` goes by its address, as
  `move p: host.Point` whole, and who makes the object writes `move` there too.
- A struct for it is Blood as well: `@derive(Copy) @repr(C) pub struct …` below a second `namespace host` at the end of the file, as in
  `text/input.blood`.
- The order of the methods is the order in the table. All sides are built together, so it may change.

## Classes that C++ elsewhere builds on

A class that other parts derive from can move before they do. Its **header stays**, as thin C++ with the same names, so none of them
changes. Two things go through it: what they call, and what they override.

| The class has | What to do |
|---|---|
| only methods to override: `SpeaksCalls`, `WordsCalls` | nothing. The bridge is there |
| both in one: `text::Editor`, `board::Held`, `controls::Control` | as below |
| no methods, only functions: `text::set` | one line each |

### Both in one

`text::Editor` keeps the text and the selection, and asks the class that shows them where things are. First an interface for what is
overridden, in the part's `blood.h`, as C++ is on one side of it. Between Blood and Blood it is a trait instead:

```cpp
MIDL_INTERFACE("…a GUID of its own…") EditorCalls : public IUnknown {
    virtual uint32_t STDMETHODCALLTYPE placeAt(plain::Point p, bool *upper) = 0;
    /// 1 one line, 2 only read, 4 a secret.
    virtual uint32_t STDMETHODCALLTYPE how() = 0;
    /// What it holds now, told before `edited`.
    virtual void STDMETHODCALLTYPE holds(const char *text, uint64_t length, uint32_t anchor, uint32_t caret) = 0;
    virtual void STDMETHODCALLTYPE edited() = 0;
};
```

Then the header. `Asked` hands on what Blood asks to the methods that others override; the public methods hand on to exports:

```cpp
extern "C" {
IUnknown *VeinEditorMake(EditorCalls *who); // the caller releases it
bool VeinEditorType(IUnknown *editor, const wchar_t *text, uint64_t units);
void VeinEditorDrag(IUnknown *editor, plain::Point p);
}
class Editor {
public:
    Editor() { code.Attach(VeinEditorMake(&asked)); }
    virtual ~Editor() = default;
    Editor(const Editor &) = delete;
    const std::wstring &value() const { return text; }
    bool line = false, readOnly = false, secret = false;
    bool type(std::wstring_view s) { return VeinEditorType(code.Get(), s.data(), s.size()); }
    void drag(Point p) { VeinEditorDrag(code.Get(), plain::of(p)); }
protected:
    virtual uint32_t placeAt(Point p, bool &upper) = 0;
    virtual void edited() {}
private:
    struct Asked final : Standing<EditorCalls> {
        Editor &e;
        explicit Asked(Editor &e) : e(e) {}
        uint32_t STDMETHODCALLTYPE placeAt(plain::Point p, bool *upper) override { return e.placeAt(p, *upper); }
        uint32_t STDMETHODCALLTYPE how() override { return e.line | e.readOnly << 1 | e.secret << 2; }
        void STDMETHODCALLTYPE holds(const char *s, uint64_t n, uint32_t a, uint32_t c) override { e.text = wide({s, n}); e.held = a; e.tip = c; }
        void STDMETHODCALLTYPE edited() override { e.edited(); }
    } asked{*this};
    Com<IUnknown> code;
    std::wstring text;
    uint32_t held = 0, tip = 0;
};
```

And `edit.blood`, an object without methods whose state is the members:

```blood
/// `who` is not held: it holds this, and is there for as long.
@derive(Copy) struct Edit { who: host.EditorCalls, units: win.List<u16>, anchor: u32, caret: u32 }
const EDIT: win.Kind<Edit> = win.kind("host.win.text.edit")

pub fn load() needs { host.win.All, std.Unsafe } {
    EDIT.begin()
    let _: win.IUnknown = EDIT.face()
    EDIT.done()
}
pub fn made(who: host.EditorCalls) -> win.Own<win.IUnknown> needs { host.win.All, std.Unsafe } {
    let e: win.Own<win.IUnknown> = EDIT.make()
    EDIT.edit(e.it(), { mut s => s.who = who })
    e
}
pub fn drag(me: win.IUnknown, p: host.Point) needs { host.win.All, std.Unsafe } {
    let who = EDIT.state(me).who
    let upper = false
    let at = who.placeAt(p, mut upper)
    EDIT.edit(me, { mut s => s.caret = at })
    tell(me)
}

@export("VeinEditorMake") pub fn c_make(who: u64) -> u64 { provide { std.Unsafe } { provide { host.win.All } { made(host.EditorCalls { raw: who }).give() } } }
@export("VeinEditorDrag") pub fn c_drag(me: u64, move p: host.Point) { provide { std.Unsafe } { provide { host.win.All } { drag(win.IUnknown { raw: me }, p) } } }
```

- **Fields that others read** (`value`, `caret`) stay as copies in the C++, told by `holds` after each change. **Fields that others set**
  (`readOnly`) are asked for with `how`, so there is no moment when the two differ.
- `make` calls nothing of `who`: the class that derives is not built yet. Nor does the end of the object: that class is gone by then.
- Read the state again after each call of `who`. It may have come back in.
- **What derives from it in Blood** needs no C++: an object with `host.EditorCalls` of its own, and `edit.made(calls)`. Its node's state keeps
  both as `win.Strong`, and the editor's state only the plain interface, or the two would hold each other for good.
- **Someone in Blood wants to derive while `Editor` is still C++:** the same interface and the same functions, in the part's `flat.cpp`,
  over a `struct BloodEditor final : Editor` that calls an `EditorCalls`. When `Editor` moves, that goes, and `host.C.VeinEditorDrag(e, p)`
  becomes `edit.drag(e, p)`. `BloodSpeaks` and `BloodWords` in `host/win/core/flat_access.cpp` were such, until
  access/speakers.blood and words.blood asked the objects themselves.

When the last C++ that derives from it is gone, the header, the exports and `Asked` go.

### What a node says, and its words

A node made in Blood says what it is with `host.SpeaksCalls` beside its `host.NodeCalls` (`win.like(s, host.C.VeinPlainSpeaks())`), and has an Edit
menu with `host.ActsCalls`. access/speakers.blood finds them by asking the node's object; no C++ casts a node. Blood asks every node the same way:

```blood
fn letters(n: host.Node) -> u32 needs { host.win.All, std.Unsafe } {
    let w = host.win.access.words.held(host.win.access.speakers.words(n))
    defer w.release()
    if w.empty() { 0 } else { w.it().length() }
}
```

`host.win.access.speakers.speaks(n)` tells whether it says anything. For `axAbout`, begin with `host.says()` and `host.win.access.about.made()` (and `free`), and read a text
with `host.C.VeinAboutText(texts, host.ABOUT_NAME).rest()`. Words are a face `host.WordsCalls` of an object made in Blood, `win.like(t, host.C.VeinPlainWords())`,
and `axWords` lends it: the node's own object, `X.as(me)`, or one the node's state holds as a `win.Strong`. Who asks holds them while asking
(`words.held`), for what is asked may take the node away. Their answers go into boxes of access/words.blood: `put_units`, `put_rect` and `tell` fill
them, `slice`, `rects` and `looks` read them. The methods of `WordsCalls` get no node, so an object of its own keeps a `host.Ref` to it.

### What input methods type in

No C++ is typed in any more. A node that is has an object with `host.TypedTextCalls` besides `host.NodeCalls`, and calls `host.win.text.input`: `made`
gives it a store for its state, `focus`, `changed`, `placed`, `finish` and `renewed` say what happened, and `close` lets go of it in `last`. The store
does not hold the object, and the methods get no node: the object keeps a `host.Ref` to it. `shown` answers with `input.show`, and
`type_` reads the parts of a step with `input.clauses`. `host/win/controls/entry.blood` is the smallest of these.

## How `Node` and `host.h` go

`Node`, `Window`, `Decor` and `Extra` stay C++ until nobody derives from them. Their functions need not wait for that.

1. **Now.** The core's files move like others: painting, the pointer, the focus, windows. The nodes they walk over are C++ objects. Blood
   reads their fields where they are (`n.frame()`), and calls what a node does through `host.its()`, whoever made the node.
2. **Each part** turns its classes into objects with `host.NodeCalls` and `host.DecorCalls`, and its `Extra`s into a `host.Side`. A class that
   others derive from keeps its thin header until they have moved, see above. This prints what is left:
   `grep -rnE '(class|struct) \w+.*: *(public )?(Node|Decor|Extra)\b' host/win`
3. **When that prints only** `host/win/blood.h` and `host/win/core`, there is one kind of node, `BloodNode`: fields, and the `NodeCalls` of the
   object that made it. Then `Node` is no class any more but a struct of Blood's, `@repr(C)`, with the same fields and `calls` among them.
   `host.its().draw(n, d)` becomes `n.calls().draw(n, d)`, inside of `node.blood`. `extras` and `decors` become one list of what
   `VeinNodeSide` keeps now. The same for `Window`, which only the core's `Win`
   derives from.
4. **No part changes for that.** What a part writes, `n.frame()`, `n.redraw()`, `n.children()`, stays, and only its body in `node.blood` becomes
   another. A `host.C.VeinNode…` that is called by its name is then an export of Blood's with that name.
5. **`host.h` goes** with the last C++ that includes it. What has to stay C++ gets a small header with the C functions it calls, and sees a
   `Node *` that it cannot look into.

So never keep the offset of a field, or a `Node *` as something else than a `host.Node`: `node.blood` is the only file that knows where things lie.

## One file moves

`host/win/drop` shows it whole: `drop.blood` is a window procedure and an object that Windows calls, `promised.blood` reads what other apps
give and works on a thread of its own, `board.blood` is the clipboard, `formats.blood` what of it needs no Windows and has tests on any
computer. `drop.blood` declares the interface that nodes of other parts give, from which `tools/windows/bind` makes `host.TakesCalls`.

1. Create `X.blood` beside `X.cpp`, with the same functions. Everything of the C++ host it calls is in `host.C` or a method of
   `host.Node`; add what is missing to the part's `blood.h`, and its body to `flat.cpp` beside it. Structs that cross by value are
   those of `vein::plain`; `tools/windows/bind` refuses others.
2. What C++ still calls of it becomes an export, with a name that begins with `Vein`:
   `@export("VeinDropWatch") pub fn dropWatch(n: host.Node) { provide { std.Unsafe } { provide { host.win.All } { watch(n) } } }`
   An export gives itself what it needs, in these two steps.
3. The header stays while C++ includes it, and its functions become one line each: `inline void watch(Node *n) { VeinDropWatch(n); }`, with
   the exports declared above them. The last C++ file that includes it takes it along.
4. Delete `X.cpp`. A `load` in the Blood file takes the place of `VEIN_LOAD`; both run when the host's Blood starts.
5. `bin/vein host`, both builds, and use the part in the Gallery. Never two builds at once in one clone: they take each other's files away.

## The parts

Lines of C++ when the move began. Nobody has to wait for another part: what is still C++ is called through a `blood.h`, and what is
Blood already keeps its header with thin functions. The order in the last column only saves work twice.

| Part | Folders of `host/win` | Lines | Best after |
|---|---|---|---|
| Files, network, dialogs | `system` | 6,100 | |
| Desktop | `desktop`; `update` and the installer are Blood | 850 | `system` |
| Pictures and symbols | `picture` | 6,800 | |
| Decorations, plots, effects | `draw` | 4,300 | |
| Animation | `motion` | 1,400 | |
| Text, input methods | `text` | 4,800 | |
| Accessibility | `access` | 2,800 | `text` for what it reads of it |
| Controls | `controls` | 4,800 | `text`, `overlay` |
| Menus, sheets, popovers | `overlay` | 2,200 | |
| Navigation, toolbars | `nav` | 1,600 | `controls`, `overlay` |
| Rich text | `rich` | 3,100 | `text` |
| Code and diffs | `code` | 2,100 | `text` |
| Terminal | `term` | 2,100 | `text` |
| Touch, scrolling | `touch` | 1,600 | `core` |
| Video, web, camera, maps | `media` | 4,900 | |
| Nodes, windows, the loop | `core`, `host.h` | 7,450 | everything: `host.h` goes last, when nobody includes it |

- One part has one owner. Another part's file is changed only for a `blood.h` line, and its owner hears of it.
- A file moves whole or not at all, and the Gallery works after each.
- Within a part, begin with files that nobody derives from. A class that
  other parts derive from goes when the last of those moved.
- Nothing is kept in both languages for longer than the header needs.
