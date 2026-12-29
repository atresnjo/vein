# The host in Blood

The host is the native half of Vein. It is written in Blood, which calls AppKit and UIKit itself, through the Objective-C
runtime. There is no Objective-C or C in the repository, and Swift only where Apple offers something to Swift alone:
`host/ios/system/use/alarms.swift` for an app that names `alarms` in `USES` ([Alarms](alarms.md)), and
`host/shared/native/use/swift.swift` for an app that brings Swift of its own ([App extensions and Swift files](extensions.md)). `swift_object`
in `bin/vein` compiles both, and no other app needs Swift or is linked with any.
This guide is for whoever changes the host or adds to it.

**Blood 0.0.26** is needed, the version `bin/vein` is pinned to: `bin/vein doctor`. Another version may refuse
this code or lay it out differently. Install that one rather than changing the pin: `blood toolchain install 0.0.26` puts it beside
others in `~/.blood/toolchains`, and `bin/vein` takes it from there, whichever is the default. `VEIN_BLOOD` names another folder that has it.

Blood up to 0.0.22 waits for other threads with `__ulock_wait` and `__ulock_wake`, which are private to Apple: do not put an app
built with one in the App Store. Since 0.0.23 it calls `os_sync_wait_on_address`, which is public, and in iOS from 17.4 on.
That is why apps need iOS 17.4. After a change of the version, look with
`nm -u build/gallery-device/Gallery.app/gallery` for names that no header of Apple's has.

[What has not been tried](#what-has-not-been-tried) is listed at the end. Read it before you rely on something.

## What is where

| Place | What | Whose |
|---|---|---|
| `@objc`, `@objc_super`, `@objc_class`, `@objc_block`, `@c_symbol`, `@indirect`, `extern service` | the compiler's own way to call C and Objective-C | Blood |
| `objc/` | classes, state, memory, blocks, text, queues | ours |
| `apple/shared`, `apple/mac`, `apple/ios` | what the host uses of Apple's frameworks: namespaces `apple`, `mac`, `ios` | ours |
| `host/shared/bridge.blood` | the host's structs (`host.Reader`, `host.Paint`), `host.log`, shapes with a `Reader` | ours |
| `host/shared/api.blood`, `host/mac/api.blood`, `host/ios/api.blood` | the host's exported functions (`C`), messages to the host's own classes (`Own`), constants that the host and `vein/` share | ours |
| `host/mac/side/`, `host/ios/side/` | `host.side`: what files of `host/shared` need done differently on each system | ours |

Blood's own `pkg/objc` is not used: its objects cannot be nil and must be released by hand, and it tells the linker about
frameworks in a way that a static library cannot carry. Some of its ideas are in ours.

`host/` is **one** package. A static library only has the `@export`s of its root package, so no part of the host can
be a package of its own. `bin/vein` puts `host/shared`, the system's folder and the parts named in `USES` together in
`build/host-mac/blood…/` and writes `host/load.blood` there. There is no list to edit: a `.blood` file in `host/` is built
because it is there. An app has only the [parts](#parts) of it that it uses.

## Commands

| | |
|---|---|
| `bin/vein host` | checks all Blood of the host for every system, and runs the tests of the one for Windows, in some seconds. Run it all the time |
| `bin/vein build gallery`, `bin/vein build gallery --ios` | the check does not find everything: a missing C symbol only shows here |
| `bin/vein test` | the tests of `vein`, `base`, Trunk and Pulse |
| `bin/vein check`, `bin/vein check --ios` | the Gallery off the screen, page by page, with the checks of methods and messages; see the README |

`blood check host` from the root of the repository does not work: the package only exists once per system.

## A component from start to finish

`host/mac/native/search.blood` is a small one. Open it beside this.

1. **Create `host/mac/native/X.blood`.** The namespace is the path with dots: `namespace host.mac.native.search`. Names in it clash
   with nobody else's.
2. **Declare the class** and what an object of it remembers:

   ```blood
   @derive(Copy) struct State { priv open: bool, priv title: objc.Strong, priv owner: objc.Weak }
   const SEARCH: objc.Kind<State> = objc.kind("VeinSearch")
   ```

3. **Write `part`**, which makes the class and registers it. A component is a [part](#parts): only an app that uses it has it.

   ```blood
   pub fn part() needs { host.mac.All, std.Unsafe } {
       let c = SEARCH.begin(c"VeinSearch", mac.NSSearchField())
       objc.adopt(c, c"VeinNative")
       objc.Add.or(c, c"initWithFrame:", { me, _, move r => made(me, r) })
       objc.Add.vo(c, c"controlTextDidChange:", { me, _, n => typed(me) })
       host.Add.vd(c, c"veinSet:", { me, _, move a => set(me, a) })
       host.Add.zdf(objc.meta(c), c"veinSize:width:", { cls, _, move a, max => … })
       SEARCH.done(c)
       host.C.VeinOnNative(objc.lit(c"search"), SEARCH.find())
   }
   ```

   In this order: `begin`, `adopt`, the methods, `done`. `adopt` comes before the methods, which take their types from the
   protocols. `objc.meta(c)` takes class methods. A file without a class has a `part` with only registrations.
4. **Write each method as a function** and call it from the closure, which captures nothing.
5. `bin/vein host`, then both builds, then use the component in the Gallery.

`needs { host.mac.All, std.Unsafe }` is what every function that talks to Apple says: `host.mac.All` in `host/mac`,
`host.ios.All` in `host/ios`, **`host.side.All` in `host/shared`**. Those bundles have everything: `objc.Kit`, the Apple services,
`host.C`, `host.Own`.

### Start

An app begins at `main_c` in `host/mac/main.blood` or `host/ios/main.blood`; Blood keeps the name `main` for itself, so `bin/vein` tells the linker to begin
at `vein_main`. Its first lines are `host.shared.loop.set_own()` and `host.shared.plug.start()`. In another app (`vein library`) `main_c` never runs: the first use
of one of the framework's functions (`host/mac/guest.blood`, `host/ios/guest.blood`) starts the host, and `host.shared.loop.guest()` is true.

`start` runs `vein_host_load`, which `bin/vein` writes into `host/load.blood`: `objc.start()` and then every `pub fn load()` of the host and the `pub fn part()`
of each part the app needs, `base.blood` of the system first, then `host/shared`, then the rest of the system's folder, each in the order of the paths. `load` and
`part` must have that exact line: `pub fn load() needs { … } {`, at the start of a line, once per file, and `namespace` must be at the start of a line too.

- A class whose superclass is made in a file that comes later calls that file's `load` first. That `load`
  then runs twice and has to begin with `if !objc.first("host.mac.box") { return }`.
- Do not send messages to views in `load`. There is no application object yet.
- To add a method to a class of another file, `objc.cls(c"VeinMac")` finds it. Prefer a function that the other file calls.

### Parts

A file with `part()` in the place of `load()` is a part: an app has it only when it uses it. Natives, services, sources and the
files that serve only them are parts: everything in `native/`, `system/`, `mobile/`, `media/` and `desktop/`, `code`, `term`, `rich`,
`plot`, `image`, `svg` and some more. What every app needs keeps its `load`.

The build finds what an app needs by itself; nobody keeps a list (tools/parts.pl):

1. It links the app's Blood alone, which leaves out all of it that cannot run, and reads the texts that are left.
2. A part is in when the app has a name it registers with `VeinOnNative`, `VeinOnCall`, `VeinOnSource`, `VeinOnState` or `VeinOnMail`. Write the name
   as `objc.lit(c"search")` there, or in a list `for name in [c"a", c"b"]`: one the build cannot read stops it, and says where.
3. So is every part that the code which is in names: by its namespace, by an `@export` it calls, or by the name of a class, `c"VeinSVG"`.
   A file with `load` that names a part brings it into every app.
4. After the link, code of a part that is not in stops the build: it would run before that part's `part()`.

`build/APP-SYSTEM/parts.why` says why each part is in. A development build has them all, as new code may use any.

When every app needs to reach a part, the part gives the core a block once it is in, and the core calls it, which does nothing
while it is nil: `host.ios.overlay.PAGES_KEYBOARD`, which host/ios/native/nav.blood sets, and `host.shared.text.PICTURE`, which
the image part sets. A facet that a part registers has to be one that only its own natives get; a facet that any view may
have belongs in a file with `load`. A name that an app builds at run time, such as `"allow." + what`, is not found: write names whole.

A build with `--dev` has the section `__DATA,__vein_dev`. `host.shared.dev.on()` looks for it, and only then may `host/shared/dev.blood` put new code in the app's place.

## Exported functions

`@export` gives a function a C name. The app's Blood and the framework's header reach the host by such names, and so do files of the host that do not name each other.

```blood
/// The rect, larger by `by` on every side.
@export("VeinGrown") pub fn grown_c(move r: objc.Rect, by: f64) -> objc.Rect {
    provide { std.Unsafe } { provide { host.mac.All } { grown(r, by) } }
}
```

- **An export provides everything itself, in exactly these two steps.** One list with both is refused, with an error about `service_wiring`
  that names something else. An export with a `needs` is refused too.
- Keep an export to that one line and put the work in an ordinary function. **Blood in other files calls that one**, `host.mac.rings.read(…)`: an export costs about 40 ns,
  because it has to stop traps, and an ordinary call nothing.
- An export never sits in `objc/` or `apple/`. It would not be in the app.

| In C | In an export | In a declaration of `host.C` |
|---|---|---|
| `CGRect r`, any struct | `move r: objc.Rect` | the same |
| `id`, `NSString *`, `Class`, `CGPathRef`, a block | `Option<objc.Id>` | the same; a block that is passed on: `Option<objc.Block<fn(…) -> …>>` |
| `const VeinPaint *p`, never `NULL` | `p: std.ffi.Ptr<host.Paint>`, `p.read()` | `@ptr p: Option<[host.Paint]>`, called with `.Some([paint])` |
| the same, may be `NULL` | `p: Option<std.ffi.Ptr<host.Paint>>` | the same, called with `.None` |
| `VeinReader *r`, written to | `r: std.ffi.MutPtr<host.Reader>`, `r.write(v)` | `mut r: host.Reader`, called with `mut a` |
| `BOOL *stop`, may be `NULL` | `Option<std.ffi.MutPtr<bool>>` | `u64`, 0 for `NULL` |
| `const uint8_t *at, uint32_t n` | `at: u64, n: u32`, `objc.copied(at, n.to_u64())` | the same |
| `BOOL`, `int32_t`, `uint32_t`, `CGFloat`, `float`, `NSInteger`, `NSUInteger` | `bool`, `i32`, `u32`, `f64`, `f32`, `i64`, `u64` | the same |

| an array that C writes, `CGGlyph out[]`, `int fds[2]` | an address, `u64` | `@ptr mut out: [u16]`, called with `mut glyphs`, a `Vec` of the full length: `let glyphs = Vec.filled(n, 0u16)` |

**`mut n: f64` is one number, not an array.** C gets the address of a copy of that one, and writes the second over the stack. `@ptr mut` hands over the real memory.

A plain `Ptr` that gets `NULL` ends the app.

**Variables.** Blood cannot export one. Reading a C variable works (`@c_symbol`).

## Objective-C → Blood

`A` stands for `mac.AppKit`, `ios.UIKit`, `apple.Kit` (what both have, for `host/shared`), `apple.Foundation`, `apple.QuartzCore` and so on.

| Objective-C | Blood |
|---|---|
| `NSString *s = view.title` | `let s = A.title(view)`, an `Option<objc.Id>` |
| `view.title = s` | `A.set_title(view, s)` |
| `[m copyItemAtURL:a toURL:b error:&e]` | `let e: Option<objc.Id> = .None`, then `A.copy_item_at_url_to_url_error(m, a, b, mut e)` |
| `x == nil`, `if (x)`, `a == b` | `x is .None`, `!(x is .None)`, `a == b` |
| `[super setFrame:r]` | `A.super_set_frame(me, FIELD.cls(), r)`: always the class whose method this is, never the object's |
| `[NSFont systemFontOfSize:12]` | `A.system_font_of_size(mac.NSFont(), 12.0)` |
| `[Foo new]`, `[[Foo alloc] init]` | `objc.make(mac.Foo())`; of a class made here `FIELD.make()` |
| `[[Foo alloc] initWithItems:x]` | `objc.own(A.init_with_items(objc.alloc(mac.Foo()), x))` |
| `return self` in an `init` | the answer of the `super_init…`, without `own` |
| `@"title"`, `@"a \(…)"` | `objc.lit(c"title")` (kept for good), `objc.ns("a $n")` |
| an `NSString` as Blood's text and back | `objc.words(s)`, `objc.ns(text)` |
| `NSData` | `objc.data(bytes)`, `objc.bytes(d)` |
| `@(n)`, `@[ a ]`, `a[i]`, `d[k]`, `d[k] = v` | `number_with_integer(apple.NSNumber(), n)`, `array_with_object(apple.NSArray(), a)`, `object_at_index(a, i)`, `object_for_keyed_subscript(d, k)`, `set_object_for_key(d, v, k)` |
| `for (id x in all)` | `for i in 0..apple.Foundation.count(all) { let x = apple.Foundation.object_at_index(all, i) … }` |
| `@selector(tapped:)` | `objc.sel(c"tapped:")` |
| `[x isKindOfClass:NSView.class]`, `respondsToSelector:` | `objc.is_kind(x, mac.NSView())`, `objc.responds(x, c"title")` |
| `@available(macOS 26, *)` | `objc.since(26, 0)`, and the newer class by `objc.cls(c"NSGlassEffectView")` |
| `NSNotFound`, `NSMakeRange(a, n)`, `CGRectMake(…)` | `objc.NOWHERE`, `objc.Range { at: a, len: n }`, `objc.Rect { x, y, w, h }` |
| `CGRectGetMidX(r)`, `CGRectInset`, other small functions of the headers | written out: they are not in the frameworks |
| `NSLog(@"vein: %@", x)` | `host.log("…")` |
| instance variables | the `State` of the class |
| `static` variables | `const OPEN: objc.Fixed<Open> = objc.fixed("mac.menu.open")` |
| `dispatch_once` | `if objc.first("mac.menu.setup") { … }` |
| `objc_setAssociatedObject` | `const EDGES: objc.Side<Edges> = objc.side("ios.box.edges")` |
| `@synchronized(o) { … }` | `objc.locked(o, { => f() })` |
| `@try { … } @catch (NSException *e) { … }` | `let e: Option<objc.Id> = .None`, then `if objc.Rt.attempt({ _ => f() }, 0, mut e) != 0 { let thrown = objc.own(e) … }` |
| `@autoreleasepool { … }` | `objc.pool({ => f() })` |
| a category on `NSString` | `objc.Add.oo(objc.cls(c"NSString"), c"veinTwice: @@:@", { me, _, o => … })` in `load` |
| replacing a method of Apple's | `objc.Rt.class_getMethodImplementation(c, objc.sel(…))` keeps the old one, `objc.Add` puts the new one, an `@indirect` op calls the old one |
| `#if TARGET_OS_OSX` in a shared file | a function in `host.side`, see below |

### Methods

`objc.Add.vo(c, c"typed:", { me, _, sender => typed(me, sender) })`. The letters are what comes back and then each argument after the selector:

`v` nothing, `o` object or block, `s` selector, `c` an address (`u64`: `BOOL *`, `NSError **`, `void *`), `b` bool, `i` i64, `u` u64, `w` i32, `k` u32,
`h` u16, `f` f64, `g` f32, `r` Rect, `p` Point, `z` Size, `n` Range, `e` Insets, `a` Affine, `m` Matrix, and in `host.Add` `d` for `host.Reader`.

- Structs are arguments with `move`: `{ me, _, move r, n => … }`. They come and go in the registers where Apple expects them: rects, points, sizes, ranges and
  insets, as arguments and as answers. `firstRectForCharacterRange:actualRange:` is `rnc`, `selectedRange` is `n`, `caretRectForPosition:` is `ro`.
- The letters have to match the method: a wrong one gives garbage or a crash. Look the method up in Apple's header. A development run (`run`, `dev`, `script`, `check`)
  checks each method as it is added, against the class, its protocols and the types given after a space, and stops after the loads with what does not fit
  (objc/check.blood). `bin/vein check` also compares every typed message of the host with the methods of that name in the running app.
- An overridden method and one of an adopted protocol get their type from there. One that is only ours is taken for an action, `v@:@`, or a getter of an
  object, `@@:`. Any other needs the type after a space, `c"isOpen B@:"`, for as long as KVC, KVO, `NSInvocation` or an
  undo manager may ask for it. `B` bool, `q` NSInteger, `Q` NSUInteger, `d` CGFloat, `i` int32_t, `I` uint32_t, `@` object, `:` selector, `^v` address,
  `{CGRect={CGPoint=dd}{CGSize=dd}}`, `{_NSRange=QQ}`.
- A property that Apple reads is a getter and a setter: `c"title"`, `c"setTitle:"`. KVC and KVO then work by themselves.
- `BOOL *stop`: `std.ffi.MutPtr.from_raw<bool>(stop).write(true)`.

### State

- State begins as **zeros**, before any `init`. Every field has to make sense as zero. An enum whose first case is not the
  start is wrong; so is a `str` or a `Vec`: the state is copied bit by bit, so only `Copy` types fit. Texts are `objc.Strong` of an `NSString`.
- Read: `FIELD.state(me).open`, a copy. Change: `FIELD.edit(me, { mut s => s.open = true })`.
- **Send no messages inside `edit`.** Work the values out before it, and tell others after it. An edit of the same object inside an
  edit ends the app with a sentence. A copy taken before a message may be old after it: read again.
- `begin` in a subclass of a Blood class gives the subclass a state of its own beside the inherited one.
- `dealloc` is a method `veinDealloc` (`objc.Add.v(c, c"veinDealloc", …)`). It does not call `super`, and the state is released after it. Do not make a
  `Weak` or `Strong` of `me` there.

### Structs of the host

`host.Reader`, `Color`, `Paint`, `Text`, `Ring` and `Place` are in `host/shared/bridge.blood`. Another struct that C functions share goes into the file that
owns its functions, `@derive(Copy) @repr(C) pub struct`, with every field in the order and size C has. A `BOOL` is `bool`, an object in it an `Option<objc.Id>`, a pointer a `u64`.

A `Reader` is read on a copy of your own: `let a = args`, then `host.shared.plug.text(mut a)`.

## Memory

1. An `Option<objc.Id>` holds nothing. It is good until the end of the method, block or function that Apple called, as any
   autoreleased object. **Never keep one**: not in a state, not in a `Fixed`, not in a block. The compiler refuses it in a block, but not in a state.
   **A variable keeps nothing alive**, unlike in Objective-C, where ARC held it. An object taken out of a dictionary, an array or a property is gone as soon as it is
   removed there, also in the middle of your function. Then `let p = objc.hold(object_for_key(ready, file))` first: it lives to the end of the call. What leaves a
   `Strong` of ours by `edit` or `set` lasts that long by itself.
2. To keep an object, put `objc.strong(o)` in a field of a state, `Fixed` or `Side`, or let a block capture it. The holder retains it, and releases
   it when the field changes or the holder goes. There is no `retain` and no `release`.
3. `objc.weak(o)` for whoever owns you: delegates, parents, the view in a block that the view keeps. `get()` answers nil once it is gone.
   Making one costs an object, so not on every frame.
4. `Strong` and `Weak` go straight into the struct or a fixed array of it (`[objc.Strong; 4]`). In an `Option`, an enum or a `Vec` they
   hold **nothing**. A `Strong` can be nil itself.
5. `objc.own(…)` around everything that gives you ownership: methods beginning with `init`, `new`, `copy`, `mutableCopy`, and C functions with `Create` or
   `Copy` in the name. Not around others: that is one release too many, and a crash later. Generated declarations say it.
6. A cycle is what it is in Objective-C: a view that keeps a block that keeps the view as `Strong` never goes. Use `Weak`.
7. Core Foundation and Core Graphics objects (`CGPathRef`, `CGColorRef`) are `Option<objc.Id>` as well, and rules 1 to 5 hold for them.
8. Threads Blood or C makes have no pool. Their function begins with `objc.pool`. Queues have one.

## Blocks

```blood
let (me, slot) = (objc.weak(view), host.C.VeinSlotOf(view))
A.begin_with_completion_handler(panel, objc.once(objc.Once.vi({ answer => ended(me.get(), slot, answer) })))
```

- `objc.once(objc.Once.vi({ … }))` for a block that is called at most once, `objc.many(objc.Many.vo({ … }))` for the others. The letters are those of
  methods. If you are not sure that Apple calls it only once, `many`.
- The closure stands **right there**, as the argument. It cannot be stored in a variable, handed on to a function of yours that
  makes the block, or stand inside another closure. Put its work into a function and call that. A helper takes the finished block:
  `end: Option<objc.Block<fn(i64) -> ()>>`.
- It captures numbers, structs that are `Copy`, `Strong` and `Weak`. An `Option<objc.Id>` is refused: "unsupported closure". Several values
  go well into one struct (`Saving` in `host/mac/system/dialogs.blood`).
- `__block` has no counterpart. What a block hands out goes into an `NSMutableArray` it has as `Strong`, a `Fixed`, or the state of an object.
- A block **you are given** is an `Option<objc.Id>`. Keep it with `objc.strong(b)`, call it with `objc.call_vo(b, x)`; nil does nothing. Objective-C may pass a block that is still on the stack:
  a `Strong` makes the copy itself once it is in a state, a `Fixed` or a block. Anything else that keeps it, an array, a dictionary, a property, gets `objc.keep(b)`.
- What Objective-C captured without a word is captured by name here: `let kept = objc.strong(panel)` for what has to live until the callback, `objc.weak(view)` for
  whoever keeps the block. `save`, `placed`, `write` and `saved` in `host/mac/system/dialogs.blood` are one chain of callbacks over three queues.
- A scripted run (`VEIN_SCRIPT`) shows no dialogs, on purpose: `VeinTheMac().quiet` answers "cancelled" at once. That is not a lost callback.
- One you made as an object, to keep it: `objc.object(objc.many(…))`.

## Functions for C

A declaration can take the closure itself, as the ones of `objc.Add` do. Where C wants the address, in a struct or as a `u64`, `objc.Function` gives it:

```blood
apple.CoreGraphics.CGPathApply(path, info, objc.Function.vcc({ info, element => bend(info, element) }))
let calls = apple.CGPatternCallbacks { version: 0, draw_pattern: objc.Function.vco({ info, context => squares(info, context) }), release_info: objc.Function.vc({ info => … }) }
```

The letters are what comes back and the arguments. The closure captures **nothing**; what it needs comes back through the `void *`: `objc.raw(o)` going in, `objc.at(info)` coming out. Nobody retains it for you,
so whoever registers the function keeps the object, in a `Fixed` or a state. The address stays good. A callback on another thread is fine; it has no autorelease pool.

## Threads

- Views only on the main thread, as always. `objc.on_main(objc.Once.v({ => … }))`, `objc.after(0.3, objc.Once.v({ => … }))`,
  `objc.on(host.C.VeinDisk(), objc.Once.v({ => … }))`, `objc.is_main()`.
- Blocks and methods may be called on any thread. Give work on another thread plain values and `Strong`s.
- A state is not locked. `Fixed` that several threads use: `get` and `edit` inside `objc.locked(…)`.
- The host's Blood runs beside the app's own, with a runtime of its own. Nothing goes from one to the other but the C calls
  there are (`vein_open`, `vein_send`, `vein_take`). `blood_thread_leave` and the other names of the runtime are the **host's** in the host's Blood. The app's are in `host.App`:
  `thread_leave()`, `last_trap()`, `trap_message()`. A thread of ours that ran the app's code ends with `host.App.thread_leave()` and then `host.App.host_thread_leave()`.

## Shared files and `host.side`

Blood has no `#if`. A shared file that has to do something in the Mac's way or in the phone's calls `host.side`, which each system has:

```
host/shared/draw.blood          namespace host.shared.draw    calls host.side.draw.redraw(view)
host/mac/side/draw.blood        namespace host.side.draw      pub fn redraw(v: Option<objc.Id>) needs { host.mac.All } { … }
host/ios/side/draw.blood        namespace host.side.draw      the same function, needs { host.ios.All }
```

One file per shared file, of the same name. Both have to have the same functions; `bin/vein host` checks both.
What AppKit and UIKit both have is in `apple.Kit` and needs no `side`.

## Views that wait

On the iPhone a box or text in a scroll view becomes a view when it comes near the part that shows (`host/shared/late.blood`), always before it is drawn.
Until then it is a note of what the app said of it. Once made it stays. On the Mac all views are made at once.

- **`host.shared.loop.at(slot)` makes the view of a slot that waits.** So does everything that goes by the slot. `made(slot)` only looks.
- **To go over the views in a view, ask `host.ios.main.views_in(v)`**, in shared files `host.side.main.views_in(v)`. It makes what waits in `v` first.
  `ios.UIKit.subviews(v)` and `host.ios.main.shown(v)` leave out what waits: right for what only matters on the screen, wrong for finding something.
- A scroll view that is asked for its accessibility, or for what can have the focus, makes what it is asked for. While VoiceOver or Switch Control runs nothing waits.
- Only a box or text with nothing but the facets in `can_wait` waits. One with any other facet is made at once, with all in it, and so is all in a native
  component or a zoom. A new facet that only changes how a view looks can go in that list; one that starts something, listens or moves views must not.
- **A text made at once far from what shows is drawn later.** Its label is there with its frame, and says its words to whoever asks for `text`,
  `attributedText` or its accessibility. UIKit gets the words when it comes near. It is drawn at once in a node with a facet that is neither in
  `can_wait` nor in `can_draw_later`: one that moves or changes what is drawn must stay out of both.

A new box goes into the window only when the operations about it and all in it are through (`join` in `host/ios/main.blood`), because UIKit takes longer to
add a view in a window. A facet that needs the window or what the view is in must not be in `can_be_told` there.

## Something of Apple's is missing

The lists have what the host uses. They are ordinary source and grow by hand. Add to the shared list, not to a
list in your own file: a service of your own would have to be named by every function that calls yours.

Add the line **at its place in the alphabet** and with the name this rule gives.

| What | Where | Line |
|---|---|---|
| a message | the service of the framework, such as `apple/mac/app_kit.blood` | `@objc("setTitle:forState:") fn set_title_for_state(o: Option<objc.Id>, title: Option<objc.Id>, state: u64);` |
| to `super` | the same | `@objc_super("setFrame:") fn super_set_frame(o: Option<objc.Id>, cls: objc.Id, move frame: objc.Rect);` |
| a function | the same | `fn CGPathGetBoundingBox(path: Option<objc.Id>) -> objc.Rect = "CGPathGetBoundingBox";` The `= "…"` is needed |
| a class | the same, two lines | `@objc_class("NSRunLoop") priv fn class_NSRunLoop() -> objc.Id;` in the service, and below it `pub fn NSRunLoop() -> Option<objc.Id> needs { Foundation } { .Some(Foundation.class_NSRunLoop()) }` |
| a constant with a symbol | the same, two lines | `@c_symbol("NSFontAttributeName") priv fn at_NSFontAttributeName() -> std.ffi.Ptr<u8>;` and `pub fn NSFontAttributeName() -> Option<objc.Id> needs { …, std.Unsafe } { objc.constant(….at_NSFontAttributeName()) }`; numbers with `objc.value<f64>(…)` |
| an enum constant, or a `static const` | the same | `pub const NSRectEdgeMinY: u64 = 1`: look the number up in the header |
| a shape of a method or block | `objc/shapes.blood`, in `Add`, `Once`, `Many` or `Call` | as its neighbours |
| a function of the host | `C` in `host/shared/api.blood` or the system's | `fn VeinFit(…) -> objc.Size = "VeinFit";` |
| a message to a class of the host | `Own` there | as for Apple's |

- The name: the selector in small letters with `_` between its words and parts. More than 80 letters: leave out parts from the end. When the name is taken by the same selector with other types, add `_with`.
- An argument `T *` is `mut x: T` when C writes one, `@ptr mut x: [T]` when it writes several, `@ptr x: Option<[T]>` when it only reads (`const T *`).
- Arguments: an enum of type `NS_ENUM` is `i64`, `NS_OPTIONS` is `u64`, a struct has `move`, `NSError **` is `mut error: Option<objc.Id>`.
- `objc.Id` alone, not `Option`, only stands in `@objc_class` and for `cls`. An answer declared as `objc.Id` ends the app when it is nil.
- **Newer than macOS 15 or iOS 17.4**: no declaration of the class or symbol, or the app no longer starts on the older system. `objc.cls(c"NSGlassEffectView")` behind `objc.since(26, 0)`.
  Messages are harmless. A string constant that is newer has to be written out as text.
- Functions with `...` need a line for the types you use: `fn open(path: std.ffi.CStr, how: i32, ...mode: i32) -> i32 = "open";`.
- An app links the frameworks listed as `frames` in `bin/vein`. A new framework goes there, unless only a part in `use/` needs it.
- Check with both builds. A symbol that does not exist is only found by the linker.

## Names of the whole app

- `Fixed`, `Side`, `first`: names of the whole app. Begin them with the file: `"mac.menu.open"`.
- Class names begin with `Vein` and the file's subject.
- `@export` names: once in the app.
- `host/load.blood` is written by `bin/vein`. Do not add one.

## When the compiler refuses

| It says | It means |
|---|---|
| `service_wiring` in an export | the two steps of `provide` are missing, or one list has both |
| `service_wiring`, names another service | the function's `needs` lacks the bundle, or one op of that service is declared wrongly: then all its users fail |
| `unsupported closure` | it captures an `Option<objc.Id>`, or stands in another closure |
| `unsupported effects` on a declaration | `@objc_class` answers `Option<…>`, or `@c_symbol` something other than `std.ffi.Ptr<…>` |
| `expected }` after `f { … }` | write `f({ => … })` |
| a syntax error at a name | `type`, `region`, `view`, `use` and others are words of the language; the lists write `type_` |
| `unbound_name` on a function of your own | no imports: other files are called by full path, `host.mac.menu.open(…)` |
| `priv` function not found | `priv` is for the same namespace |

## When it crashes

- **`vein: the host trapped: trap: bounds_check …`**: Blood found the mistake and says what and where. The host never goes on after one; it would answer zeros.
- **`vein: …` and a sentence**: `objc` found it: a class used before its `load`, two names for one class, an edit in an edit.
- **`unrecognized selector sent to instance`**: the declaration names a selector the object does not have, or the object is another one than you think.
- **`EXC_BAD_ACCESS` in `objc_msgSend` or `objc_release`**: an object that was kept as `objc.Id`, `own` on something you did not own, or a missing `own` on the `alloc` line. Run with
  `NSZombieEnabled=YES`: it names the class of the object that is gone.
- **Wrong numbers in a method**: the shape's letters do not match. `f` and `g`, `i` and `w`, a missing `c` for a pointer in the middle.
- **`callback_off_thread`**: a closure of `objc.Add` captures something. Methods capture nothing.
- **Never called**: a selector is misspelled, a `:` is missing, or the delegate is only held weakly by Apple and already gone.
- `lldb build/gallery-mac/Gallery.app/Contents/MacOS/gallery`, then `bt`: functions of the host have names such as `host.mac.native.search.typed`.

## What it costs

Measured on one Mac.

| | |
|---|---|
| A message in a tight loop, a number or a rect back | 1.6 ns |
| Apple calls a method of ours that reads its state | 19 ns |
| C calls an exported function | 6 ns alone, about 40 ns when it provides services |

A method costs more than a message because it has to stop a trap before it reaches Apple's code. That is far below what drawing a view costs, and only shows in methods that run many thousand times a frame.

## What has not been tried

`bin/vein check` runs the Gallery's pages on the Mac and in the simulator, and Vein has been tested on a real iPhone. These
have not been run with the host in Blood: VoiceOver itself; input methods for Japanese or Chinese in a real app;
`vein package --ios` and notarizing; struct arguments on the stack (more than eight numbers of a kind).
