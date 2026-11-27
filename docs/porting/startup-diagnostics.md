# Android start-up: the run journal and the stage timings

Two separate problems are covered here, and they are separate on purpose:

1. The launcher showed *"The game ended before reaching the main loop"* after a
   session that had actually been played.  That is a **bookkeeping** defect: the
   journal claimed `RUNNING` for things that are not running, and it never saw
   the end of the session.
2. The screen stayed black for about twenty seconds after Play.  That is a
   **work** defect: the launch path did operations that were not needed to put a
   frame on the screen, and some of them were repeated on every launch.

Neither fix depends on the other.

## 1. The run journal

`GameRunJournal` writes one plain-text line per stage to the launcher log
(`logs/launcher.log`, which the player can already open and share).  The launcher
and the game are different Android processes (`:game`), a `SIGKILL`ed process
writes no crash report, so a file is the only evidence that survives.

### The states, and who may write them

| State | Written by | Means |
| --- | --- | --- |
| `LAUNCH_REQUESTED` | launcher | this press of Play, and the run id that names it |
| `PROCESS_START`, `ACTIVITY_CREATE`, `ACTIVITY_READY` | game (Java) | the activity exists and its root is resolved |
| `SDL_ARGUMENTS_READY` | game (Java) | SDL's arguments were built. **Not** the engine running |
| `RESUME` | game (Java) | `onResume` was entered. **Not** the engine running |
| `NATIVE_MAIN_ENTERED` | game (native) | `SDL_main` was entered on SDL's thread |
| `ENGINE_INIT` | game (native) | `GameEngine::init` is running |
| `ENGINE_READY` | game (native) | `GameEngine::init` returned; no frame drawn yet |
| `FIRST_FRAME_PRESENTED` | game (native, renderer) | a frame was blitted into the swapchain and submitted |
| `RUNNING` | game (native) | the engine's main loop completed its first pass |
| `PAUSED` | game (Java) | `onPause` after the engine had reported it was running |
| `EXITED` | game (native) | the engine returned: the player ended the session |
| `DESTROYED` | game (Java) | `onDestroy` |
| `FAILED` | either | a start-up failure, with its reason |

The two records that used to be written too early are gone: `getArguments()` no
longer writes `RUNNING` (it writes `SDL_ARGUMENTS_READY`), and `onResume()` no
longer writes `RUNNING` (it writes `RESUME`).  `RUNNING` now comes from
`GameEngine::execute`, after the first pass of the real loop.

`ENGINE_READY` and `FIRST_FRAME_PRESENTED` are deliberately separate: the
distance between them is the part of the black screen the player sees while the
engine is already up.

### Why the terminal record was missing

`onDestroy` did write `DESTROYED`, but the launcher was reading the *last line*
of the log and judging the *last* launch attempt from it, with nothing tying a
line to the attempt that produced it.  So:

- a previous session's `RUNNING` looked like this session's result;
- a `FAILED` record was overwritten by the `DESTROYED` that followed it;
- a process that died without `onDestroy` left the last successful line standing.

The journal now carries a **run id** per launch attempt.  The launcher writes
`LAUNCH_REQUESTED run=<id> launch_ns=<monotonic Play time>` and hands the same id
to `NativeActivity` through its Intent; every record the game process writes
carries it.  `GameRunJournal.session()` takes the last `LAUNCH_REQUESTED` and
keeps only the records with that run id, so an older session can never decide
this one.  Records also carry the pid, which is how a stale `:game` process is
recognised (and reclaimed before the next launch, never killed while it is
running or still starting).

### What the launcher reports now

`Session.outcome(processAlive)`:

- a run that reached `ENGINE_READY`, `FIRST_FRAME_PRESENTED` or `RUNNING` is
  **never** a failed start: alive means `RUNNING`, dead with a final record
  means `SUCCEEDED`, dead without one (force-stop, kill, process death) means
  `UNKNOWN` and no dialog;
- `FAILED` keeps its reason and is reported with the stage and the detail;
- a run that never entered `SDL_main` and whose process is gone is
  `ENDED_BEFORE_ENGINE`; one that entered it but never became ready is
  `ENDED_BEFORE_LOOP`.  Both name the last stage the process reached;
- anything else is still starting.

So "the game ended before reaching the main loop" is shown only when the
evidence says the current launch stopped before the engine's loop, and never for
a session that was played.

## 2. The black screen

### Instrumentation

Every stage now reports itself with the same line, on both sides:

```
STARTUP stage=<NAME> result=<begin|ok|failed|pending> pid= tid= time=
        since_start_ms= since_prev_ms= since_play_ms= <detail>
```

`AndroidMain.cpp`'s `startupStage()` prints it to logcat and appends it to
`crash.log`; `AndroidStartupStage()` is the C entry point the engine's own files
use (`SdlGameEngine.cpp`, `GameEngine.cpp`, `PosixDevice9.cpp`,
`SdlGpuFrame.cpp`).  Durations use `clock_gettime(CLOCK_MONOTONIC)`, and
`since_play_ms` is measured from the launcher's `elapsedRealtimeNanos()` Play
time, passed through the Intent and read over JNI.

Java reports the same shape under `STARTUP_JAVA stage=`, with the absolute
monotonic time, the time since Play and the time since the previous stage.

The stages, in the order they appear:

`NATIVE_MAIN` → `STORAGE` → `CRASH_HANDLER` → `OVERLAY` (`OVERLAY_VERIFY` when
the marker is current, `OVERLAY_EXTRACT` when it is not) → `INSTALL_ROOT` →
`READ_ONLY_ROOT` → `ONE_COPY_LOCK` → `GAMEMAIN` → `ENGINE_INIT` →
`ASSET_LOAD` → `ARCHIVES` → `INI_LOAD` → `MAP_CACHE` → `GRAPHICS_DEVICE` →
`GPU_WINDOW_CLAIM` → `SHADER_PIPELINE`/`GPU_FRAME` → `SWAPCHAIN` →
`FIRST_FRAME` → `MAIN_LOOP`.

`FIRST_FRAME result=presented` is only written from the renderer's present path,
after the swapchain texture was acquired and the frame was blitted into it and
submitted.  The device being created, the window existing, or a frame being
recorded are not presented frames and are not reported as one.

### The two operations that were repeated on every launch

Both were found by reading the launch path, and both are measured by the
instrumentation above (`OVERLAY_VERIFY hashed=/bytes=` and the `REFORGED_ART`
line in the launcher log).

**APK overlay verification hashed every file, every launch.**
`extractApkAssetsOverlay()` treated a current completion marker as permission to
*verify* rather than to *trust*: it re-read and re-hashed every file the manifest
lists - the fork's own `Data/` and `Art/` overlay, gigabytes - before the engine
started.  The marker now records a stamp per file (size and modification time)
alongside the hash it was checked against, and a file whose size and mtime still
match is not read again.  A file that was replaced or rewritten has a different
size or a newer time, so it is hashed, and a mismatch still re-extracts.  The
marker is written atomically, and an older marker without stamps simply verifies
as before and gains stamps.  Integrity checking is not weakened: a size or mtime
change still forces the hash, and a hash mismatch still fails the launch with the
file named.

**The launcher hashed the Reforged art before every launch.**
`GameBootstrap.prepare()` called `GameFolderValidator.inspect()`, which ran
`ReforgedArt.scan()` - a SHA-256 of every archive under
`/storage/emulated/0/zerohourreforged/ReforgedArt` - on the UI thread, between
the Play press and `startActivity`.  The art is optional (the engine falls back
to the retail textures) and a damaged archive is not a launch failure, so the
launch path now asks `inspectForLaunch()`, which counts the archives instead of
reading them.  The status view still verifies them, with `scan(File, File)`
caching its answer in `config/reforged-art.txt` under a key built from each
archive's name, size and modification time, the manifest's own, and the hashes
the manifest asks for.  That view runs on the UI thread on every resume, which is
where the same scan used to freeze the launcher.

### What is not claimed

No measurement was taken on a device for this change: the machine this was
written on has no Android SDK, NDK or device.  The table below is what the
instrumentation reports, with the columns that need a device left explicitly
unmeasured rather than guessed:

| Metric | Before | After |
| --- | --- | --- |
| Play to native thread | not measured here | read `since_play_ms` at `NATIVE_MAIN` |
| JNI and storage | not measured here | `STORAGE since_prev_ms` |
| Overlay preparation | not measured here | `OVERLAY_VERIFY` / `OVERLAY_EXTRACT` `since_prev_ms`, `hashed=`, `bytes=` |
| SDL initialization | not measured here | `SDL_INIT since_prev_ms` |
| Window creation | not measured here | `ANDROID_WINDOW since_prev_ms` |
| Engine initialization | not measured here | `ENGINE_INIT since_prev_ms` (and `ASSET_LOAD`, `ARCHIVES`, `INI_LOAD`, `MAP_CACHE`) |
| Graphics initialization | not measured here | `GRAPHICS_DEVICE`, `SHADER_PIPELINE`, `GPU_FRAME`, `SWAPCHAIN` |
| First frame presentation | not measured here | `FIRST_FRAME since_play_ms` |
| Total startup time | ~20 s, reported by the player | `MAIN_LOOP since_play_ms` |

To fill it in, on a device:

```
adb logcat -c
# press Play, wait for the game, then:
adb logcat -d | grep -E 'STARTUP(_JAVA)? stage='
adb shell run-as io.github.olcayseygan.ZeroHourReforged \
    cat files/logs/launcher.log | grep 'GAME_RUN'
```

Read `since_prev_ms` to find the longest stage and `since_play_ms` for the total.
Run it three times: the first launch after installing (cold: the overlay is
extracted), a second launch (warm: `OVERLAY_VERIFY hashed=0`), and one after
force-stopping the game.
