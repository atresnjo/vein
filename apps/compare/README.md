# Compare

The scenes of Blood Native's benchmark, written as a Vein app, and timed the same way. This folder holds only Vein's
side. Blood Native and the React Native versions are another project: the steps to get, build and run them are below.

## The benchmark it follows

- Repository: https://github.com/erkamyaman/blood-native, folder `examples/bench`.
- Commit: `0a4bd01` (main on 25 December 2026). Its README holds the published table and the method.
- Versions at that commit: Blood 0.0.23 (the repository's README asks for it, and its build downloads it), React Native
  0.88.2, React 19.3.0, Expo ~58.1.0 (`examples/bench/package.json`), React Compiler on (`app.json`).
- The published table was made with Blood 0.0.20, React Native 0.88.2 and React 19.3.0, release builds, on an iPhone 18
  Pro simulator with iOS 27.2 on an M4 Mac, on 24 December 2026. Those numbers are from another machine and are not
  comparable with numbers from this app on another Mac or phone.

This app: Vein from this repository (branch `bench-compare`), Blood 0.0.19, the version `bin/vein` is pinned to.

## The scenes

The same as `examples/bench/src/main.blood` and `memo.js` upstream: the same data (the same random numbers from seed 7,
the same names, rings and search scores), the same steps and pauses (`measure.mts`), and the same sizes, colors and fonts.

| Test | What |
|---|---|
| `long` | 10,000 rows in Vein's list, `v.list` (only the rows near what shows are made; their native views are reused) |
| `table` | 1,000 rows in a plain scroll view, all of them made, each row keyed by its id |
| `search` | 2,000, 10,000 and 50,000 names; type one letter after another, rank all names, show the best 20 |
| `grid` | 1,000, 2,000, 3,480 and 6,000 cells that change their color in every frame |
| `counts` | 100, 250 and 500 texts that all change |

A row: a text with the id (64 wide), the label in a tappable column that takes the rest, and a tappable `×`; 44 high,
16 padding on the sides, 12 between, white or pink when selected. The list steps are those of js-framework-benchmark:
create, replace all, change every 10th, select, swap two, remove one, add 1,000, clear.

## Build and run Vein's side

Needs a Mac with Apple silicon, Xcode and Blood 0.0.19 (`bin/vein doctor`).

```sh
git clone -b bench-compare https://github.com/atresnjo/vein.git && cd vein
bin/vein build compare --ios      # release build for the simulator; prints the .app
bin/vein build compare --device   # release build for an iPhone, arm64
```

A build is a release build unless `--dev` is given. The app starts its run by itself when it opens; nothing needs a tap.

Simulator, on one you made for it:

```sh
xcrun simctl install $SIM build/compare-sim/Compare.app
SIMCTL_CHILD_VEIN_BENCH=long,search SIMCTL_CHILD_VEIN_BENCH_RUNS=5 SIMCTL_CHILD_VEIN_BENCH_EXIT=1 \
  xcrun simctl launch --console-pty --terminate-running-process $SIM io.github.atresnjo.vein.compare | tee vein.log
```

iPhone: sign and install with `VEIN_TEAM=<team> bin/vein run compare --device` once, then:

```sh
xcrun devicectl device process launch --console --terminate-existing --device $PHONE \
  --environment-variables '{"VEIN_BENCH":"long,search,grid,table,counts","VEIN_BENCH_RUNS":"5"}' \
  io.github.atresnjo.vein.compare | tee vein.log
```

Settings, as variables of the environment or as launch arguments of the form `NAME=value`:

| | |
|---|---|
| `VEIN_BENCH` | tests, separated by commas; all five when empty |
| `VEIN_BENCH_RUNS` | runs of each test, 5 when empty |
| `VEIN_BENCH_ROUND` | the number of the first run in the results, for runs that take turns with other apps |
| `VEIN_BENCH_EXIT` | `1` ends the app when it is done |

The whole run of all five tests once takes about four minutes on the simulator.

### The results

Each finished test prints one line on the standard output, `VEINBENCH {…}`, and the app keeps all of them in
`Library/Application Support/io.github.atresnjo.vein.compare/compare.jsonl` in its container (on a phone:
`xcrun devicectl device copy from --device $PHONE --domain-type appDataContainer --domain-identifier io.github.atresnjo.vein.compare --source "Library/Application Support/io.github.atresnjo.vein.compare/compare.jsonl" --destination .`).
`VEINBENCH done` is the last line.

The lines have the form of Blood Native's `results/*.jsonl`, with `"subject":"vein"`:

- a timed update: `["select", {"shown": 0.7, "view": 0.02}]`. `shown` is the number in the table, in milliseconds;
  `view` is the part of it spent in the app's `view`.
- a flood: `["fps 2000 cells", {"seconds", "fresh", "fps", "main_ms", "own_ms", "dropped", "hz", "steps", "readings_x10"}]`.
  `fresh / seconds` is the frame rate, as upstream's `measure.mts` reads it. `main_ms` is the main thread's work for one
  frame, `own_ms` Vein's part of that, `hz` the display's refresh rate, `steps` the updates made.
- `lost`: updates left out because the next step came before the run loop was done with them (see below). It should be 0.

`node apps/compare/report.mjs vein.log upstream/examples/bench/results/latest.jsonl` prints one table of both: for
each row the median of the runs' medians, the range of the run medians, and the number of runs; the best is marked
`*`. Upstream's own `npm run measure -- file.jsonl` knows only its four subjects.

## Build and run Blood Native and the React Native versions

All four of upstream's versions are in one app, `examples/bench`; its measuring script hands out the jobs over HTTP and
the app asks for the next one, reloading its JavaScript between them.

```sh
git clone https://github.com/erkamyaman/blood-native.git && cd blood-native && git checkout 0a4bd01
# Read package.json, packages/blood-native/package.json and app.plugin.js first: they decide what npm and the build run.
npm install                        # the workspace: packages/* and examples/*
cd examples/bench
npm run measure -- long,search,grid,table,counts 5   # leave it open: it hands out the jobs and writes results/latest.jsonl
npm run ios                        # in a second terminal: expo run:ios --configuration Release, on a simulator
```

It needs Node 22.13 or newer, Blood 0.0.23, a clang that writes WebAssembly (`brew install llvm lld`), Xcode and
CocoaPods. In a release build Blood Native runs its Blood as a static library built by a CocoaPods script phase, not as
JavaScript (`docs/ARCHITECTURE.md`). On an iPhone: `npx expo run:ios --configuration Release --device`. The app asks for
jobs at `http://localhost:9099` (`examples/bench/index.js`, `SERVER`), which on a phone is the phone itself: point it at
the Mac's address on the same network, or forward the port.

## How the end of an update is found

The same end point in both:

- Upstream (`examples/bench/modules/meter/ios/MeterModule.swift`): the clock starts at `Meter.begin()`, just before the
  update is sent (`dispatch` for React, `on` for Blood Native). Fabric's `mountingManager:didMountComponentsWithRootTag:`
  marks the mount. The end is the next time the main run loop is about to sleep: an observer of `kCFRunLoopBeforeWaiting`
  with the last order, which comes after Core Animation's own observer, where UIKit lays out and commits the views.
- Here (`meter.blood`): the clock starts just before `on` changes the model; Vein then runs `view`, lays the frame out,
  compares it with the last and applies the changes to the native views, all on the main thread in the same turn. The
  end is the first `kCFRunLoopBeforeWaiting` after that, with the same observer: the last order, after Core Animation's.

Frames per second:

- Upstream: a display link (60 to 120 Hz) counts the refreshes that came after a mount; a new update is sent at most once
  per `requestAnimationFrame`, and only once the one before was mounted; for 4 seconds (grid) or 3 (counts).
- Here: Vein's own performance monitor (`system.set_monitor(.Hidden)`), whose display link counts the refreshes in which
  operations were applied: the same definition. Its rate follows the display (`maximumFramesPerSecond`). Updates follow
  one another as fast as they can: a run-loop timer of 1 ms starts the next one after Core Animation committed the last.
  The monitor reports once a second, so a flood lasts one second longer than upstream's and its first reading is left out.

## Where Vein's scenes differ from upstream's

- **120 Hz.** `vein.conf` sets `CADisableMinimumFrameDurationOnPhone` in `Info.plist`. Without it an iPhone with
  ProMotion gives a Vein app's display links 60 Hz at most. An app author has to know about this setting; Vein does not
  set it by itself.
- **The `×`.** A tappable box with a text, as upstream's `v.button` and React Native's `Pressable` with a `Text` are, not
  a system button (`v.button` in Vein is a `UIButton`).
- **The grid.** Vein's styles have no absolute position. The cells are a grid of `across` equal columns (`v.grid`), each as
  high as it is wide, which puts them on the same places with the same sizes; upstream places each cell absolutely.
- **The search field's margin** is a facet, `v.margin`, as Vein does it.
- **Reloading.** Upstream reloads its JavaScript between two jobs. This app stays and resets its model to the start (the
  same seed, no rows) before each job, and waits 300 ms, as upstream does after a reload.
- **The pause after an update.** Upstream waits for the end and then 100 ms (150 for search). Here the next step comes
  100 ms (150) plus twice the longest update of the test so far after the update was applied, one second before the
  first. Vein's timers and blocks on the main queue can be served before the run loop's last observer when they are due,
  so a shorter pause could start the next step inside the update being timed. An update whose end the next step had to
  wait for is left out and counted in `lost`.
- **Taking turns.** Upstream runs its four versions in one app, in an order that changes with every run. This is another
  app: to take turns, run it with `VEIN_BENCH_RUNS=1` and `VEIN_BENCH_ROUND=n` between upstream's runs.
- **Not measured here:** upstream's `views` count, the start of the app, memory.
