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
`ASSET_LOAD` → `ARCHIVE_INDEX` → `ARCHIVES` → `INI_LOAD` → `MAP_CACHE` → `GRAPHICS_DEVICE` →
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

### Where the eight and a half seconds inside `ENGINE_INIT` went

The stage log said `ENGINE_INIT` took 8528 ms and named nothing inside it, so the
next question - which part of the engine's initialization is slow - had no
answer.  The INI load was the first suspect, because it is the biggest single
thing the engine does before the graphics device exists, so it was measured
before it was touched.

**The load profile.**  `INI.cpp` now counts what it does (files, lines, blocks,
fields, field lookups, numeric scans) and splits each file's time into the file
system's share (`open_ms`: open, size, copy into RAM) and the parser's own
(`parse_ms`: tokenizer, field lookups, parse procs, template creation).  It is
written once, by `INI::reportLoadProfile()` right after
`postProcessLoadAll()` - the last point at which INI data is read at start-up -
as one `INI_PROFILE` stage line, then one `INI_SLOW_FILE` line for each of the
eight slowest files:

```
STARTUP stage=INI_PROFILE result=ok ... files= lines= blocks= fields= lookups=
        numeric_scans= open_ms= parse_ms= total_ms=
STARTUP stage=INI_SLOW_FILE result=ok ... file=Data\INI\Object/... ms=
```

**Every subsystem, named.**  `SubsystemInterfaceList::initSubsystem` writes one
`SUBSYS` line per subsystem with its own `init()` separated from the INI loads
that follow it, and `postProcessLoadAll` writes one `POSTPROCESS` line per
subsystem.  `ENGINE_INIT`'s 8.5 s is the sum of those lines, and the largest one
names the subsystem to look at.  `checksumFileContents` writes `INI_CRC_FILE`
(file, bytes, ms), and `checksumModels` writes `MODEL_CRC` - models counted, how many
came from the cache, how many were read, the source files, ms - over eleven
`MODEL_CRC_*` stage lines that split that time up (see below).

**The model checksum cache was rebuilt after every APK update.**
`checksumModels` hashes every model the game ships - about 375 MB - the first
time it runs, and caches each model's CRC in `ModelChecksums.txt` beside the
player's data.  A line is only reused when the file the model resolved to still
has the same size and write time, which is what makes the cache safe.  The
cache's first line, however, carried the **build fingerprint**, so every new APK
- every rebuild during development - discarded all of it and hashed 375 MB again
on the next launch.  The fingerprint is gone (format 3); the per-line key is what
decides, and it is enough: a build that changes which archive a model comes from
changes the key.  A build that changes how the CRC itself is computed must still
bump `MODEL_CHECKSUM_FORMAT`, which is stated at its definition.

### The 15.4 seconds inside `MODEL_CRC`

The device log named both the stage and the shape of the problem in one line:

```
STARTUP stage=MODEL_CRC result=ok models=9555 read=0 cached=9555 ms=15407.8
```

Every model was already in the cache, nothing was read, and the stage still took 15.4 s -
76% of a 20.2 s native start.  The time was not in the reading.  It was in the asking.

**What the pass asked, per model.**  For each model, `checksumModels` decided three
things: whether a loose file answered for it (`doesFileExist`, which resolves the name
through every root), what size and write time its source file had (`getFileInfo` on the
archive or on the loose model), and what the current directory was (the cache line's key
is built from an absolute path).  None of those answers depends on the model: every model
in `W3DZH.big` has the same source file, and "is this loose?" is a property of
`Art\W3D`, not of `AVTank.w3d`.  Measured over the same resolver and the same tree shape
(9,555 models in 20 archives) that was **11 file-system metadata calls per model, about
105,000 for one start**.  On emulated storage a metadata call costs on the order of a
tenth of a millisecond, which is the 15.4 s.

**What it asks now.**  The questions are the same; they are asked once for the thing that
answers them:

| question | before | after |
| --- | --- | --- |
| which models are loose | `doesFileExist` per model (7 `lstat` each) | one listing of `Art\W3D`, one of `Art\Textures` |
| the source file's size and write time | `getFileInfo` per model | once per source file: 20 for 9,555 models |
| the current directory | `getcwd` per model | once |
| the cache file | a line at a time, `sscanf` over five fields | read whole, `strtol` over five fields |

Nothing about the checksum changed: the same models in the same order, the same bytes,
the same CRC.  A line is still reused only when the source file's size and write time are
unchanged, so a genuinely changed file is read again.  A model that would not open is
still counted with no bytes - refusing every join rather than vouching for a file nobody
read - and is still kept *out* of the cache, so the next start tries it again.

**Host measurement** (x86, tmpfs; a phone's storage is a hundred times slower per call,
which is why the ratio is the result and the milliseconds are not):

| | before | after |
| --- | --- | --- |
| file-system calls, 9,555 models in 20 archives | 28,665 engine calls (~105,000 syscalls) | 20 metadata reads, 2 listings |
| `MODEL_CRC`, second start (every line reused) | 184 ms | 27 ms |
| `MODEL_CRC`, first start (all 9,555 read) | - | 43 ms |
| `MODEL_CRC` on the device | 15,408 ms, reported | not measured here |

The "before" row is the old code itself, not an estimate: with the per-model probe and
the per-model metadata read put back, the same 9,555 models reach **the same CRC
(`69EE2A56`)** in 184 ms instead of 27.  The rule is unchanged and so is the number; only
the number of times it is asked about a file changed.

`Tests/test_modelchecksums.cpp` pins the shape rather than the milliseconds: with fifty
models in one archive a start reads that archive's metadata once and never asks whether a
model exists, and the start after it reads nothing and reaches the same CRC.

**The stage lines.**  `MODEL_CRC` is eleven lines now, one per part of the pass, each
with its own duration and its own counts, and at most three `MODEL_CRC_REJECTED` lines -
never one per model:

```
MODEL_CRC_CACHE_OPEN        the cache file opened
MODEL_CRC_CACHE_READ        its bytes copied in
MODEL_CRC_CACHE_PARSE       those bytes turned into lines
MODEL_CRC_MODEL_ENUMERATION Art\W3D listed, locally and in the archives, plus the fork textures
MODEL_CRC_CACHE_LOOKUP      each model's line looked up
MODEL_CRC_FILE_METADATA     each source file asked its size and write time
MODEL_CRC_CACHE_VALIDATION  those compared with what the line recorded
MODEL_CRC_CRC_CALCULATION   the bytes of every model no line vouched for
MODEL_CRC_CACHE_UPDATE      this start's lines gathered for the file
MODEL_CRC_CACHE_WRITE       that file written and moved into place
MODEL_CRC_TOTAL             the whole pass
```

Each carries `ms= models= hits= misses= metadata_ops= reads= bytes= rejected=`; a stage
leaves a column at zero when it is not the one that answers it.  `MODEL_CRC` itself keeps
its old summary line, which is the one to read first:

```
STARTUP stage=MODEL_CRC result=ok ... Model cache validation: 15.4 s models=9555 cached=9555 read=0 loose=0 sources=20
```

Read as a report, that line is *"Model cache validation: 15.4 seconds - 9,555 models
cached, none read"*, and it is the dominant stage of the start; the eleven lines above it
are the technical detail that says which part of it spent the time.

### The 3.5 seconds inside the archive mount

The same start's report named the next stage: the archive mount took 1,941.4 ms, after
`MODEL_CRC` and before the INI load.  `TheArchiveFileSystem`'s `init()` is the mount: find
every `*.big`, read its directory listing, and file every entry into the directory tree
the engine resolves names through.
The archives hold a few megabytes of file *names* between them, and each name was read
**one byte per `File::read` call**, because a name's length is not known until its NUL.
Off Windows `File::read` is one `read(2)` per call - the engine builds without stdio
buffering - so the listing cost one syscall per byte.

**What it does now.** `Win32BIGFileSystem::openArchiveFile` parses the same bytes in the
same order through a 64 KB block reader (`BigIndexReader`), which reads exactly as far as
the listing reaches and no further, and stops where the byte-at-a-time loop stopped (a
name that does not end within `_MAX_PATH`, or a listing that ends early, still leaves the
archive out rather than parsing garbage). The tree it builds from those entries is
unchanged, and `ArchiveFile::addFile` and `ArchiveFileSystem::loadIntoDirectoryTree` now
insert each path component with one map lookup instead of `find` followed by
`operator[]`, which is the same tree for half the lookups; the unused `debugpath` string
those two built for every component is gone.

**Host measurement** (x86, tmpfs; the ratio is the result, the milliseconds are not):

| | before | after |
| --- | --- | --- |
| 8,000 entries, 391 KB of listing: the parse | 503-536 ms, one `read` per byte | 4.5-4.9 ms, blocks of 64 KB |
| the same archive mounted through the tree (open, parse, tree) | - | 13.7 ms |

The "before" column is the old loop, run here over the same file through the same `File`,
so the two sides differ only in how the bytes arrive.  The two are syscall-bound at about
1.2 us a byte on the phone and 1.3 us here, so the device's 1,941 ms is roughly 1.5 MB of
listing; projected at the measured 28 MB/s of block parsing, that start pays about 18 ms
to parse it and about 53 ms for the tree instead of 1.94 s.  A projection, not a
measurement: the device column in the table further down says so.

`Tests/test_bigindex.cpp` builds a synthetic archive and pins both halves: the entries,
their offsets and their bytes read back through the game's own `getFileInfo`, `openFile`
and `doesFileExist`, a block parse several times cheaper than the same bytes one at a
time, and a truncated listing, a file that is not an archive, an impossible entry count
and an over-long name each left out instead of parsed.

`ARCHIVE_INDEX` is written at the end of the mount with what it cost and how much it read:

```
STARTUP stage=ARCHIVE_INDEX result=ok ... archives=21 entries=118000 listing_kb=2600 parse_ms=31.4 tree_ms=88.2
```

**Two hot spots in the INI parser.**  Both were measured against the code they
replace, on this machine (an x86 host; a phone's libc differs in absolute numbers,
not in the ratio):

| | before | after |
| --- | --- | --- |
| one field lookup (40-entry table, a fifth missing) | 69 ns scanning | 35 ns through the cache |
| `scanInt` (`sscanf %d`) | 48 ns | 10 ns (`strtol`) |
| `scanReal` (`sscanf %f`) | 82 ns | 31 ns (`strtof`) |

`findFieldParse` scanned a module's field table with a `strcmp` per entry, and a
module's field is looked up once per table until the table that owns it is
reached; the answer is now cached per (table, token) in a direct-mapped,
per-thread table, misses included - remembering that a table does *not* own a
name is what makes the multi-table search cheap.  The numeric scanners used
`sscanf` on a token that is already in memory; `strtol`/`strtof` accept the same
tokens and stop in the same place.

Both are equivalence-checked rather than assumed: a host test drives the old and
the new lookup over three table shapes (a duplicate name, a catch-all table, a
table without one), 1,800 tokens, three passes, and the old and new scanners over
32 tokens that a hand-edited file can hold (`0x10`, `12abc`, `1e400`, `nan`,
`-0`, an empty token), comparing the proc, the offset, the userData pointer, and
whether the token is accepted at all.  No mismatch.

### What to read on a device, and in what order

1. `ENGINE_INIT since_prev_ms` - the whole engine.
2. The `SUBSYS` lines under it - the slowest `init_ms`/`dir_ms` names the
   subsystem.  If the total of the `SUBSYS` lines is far below `ENGINE_INIT`,
   the time is in the code between them (the CRC block, `postProcessLoadAll`).
3. `INI_PROFILE` - if `parse_ms` dominates `open_ms`, the parser is the cost and
   `INI_SLOW_FILE` names the file; if `open_ms` dominates, it is the file system
   (archive lookup, decompression) and the archive is the subject.
4. `ARCHIVE_INDEX` - `parse_ms` is the listings' parse and `tree_ms` the directory tree
   built from them; `listing_kb` against `entries` says whether the mount is reading names
   or doing something else.  On a start before this change the same work was reported as
   `SUBSYS TheArchiveFileSystem init_ms=` and split nowhere.
5. `MODEL_CRC` - the summary line first: a large `read` on a second or later launch means
   the cache is not being reused.  Then the eleven stage lines under it: `_FILE_METADATA
   metadata_ops=` should be the number of source files (about twenty), never the number of
   models, and `_MODEL_ENUMERATION` should be the only stage that walks a folder.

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
| Engine initialization | 8528 ms, reported by the player, no breakdown | `ENGINE_INIT since_prev_ms`, then `SUBSYS` / `POSTPROCESS` / `INI_PROFILE` / `INI_CRC_FILE` / `MODEL_CRC` |
| Archive mount | 1,941 ms, reported | `ARCHIVE_INDEX` `parse_ms` / `tree_ms`; host measurement 530 ms to 4.6 ms for 391 KB of listing, device not measured |
| INI parse | not measured here | `INI_PROFILE parse_ms` against `open_ms`, `INI_SLOW_FILE` per file |
| Model checksums | 15,408 ms for 9,555 models already cached (76% of the native start); 375 MB hashed again after every APK update | `MODEL_CRC` summary plus the eleven `MODEL_CRC_*` stage lines; host measurement 156 ms to 27 ms, device not measured |
| Graphics initialization | not measured here | `GRAPHICS_DEVICE`, `SHADER_PIPELINE`, `GPU_FRAME`, `SWAPCHAIN` |
| First frame presentation | not measured here | `FIRST_FRAME since_play_ms` |
| Total startup time | ~20 s, reported by the player | `MAIN_LOOP since_play_ms` |

The per-operation figures in the section above are host microbenchmarks of the
code that changed, not device measurements.  The engine figures need a phone.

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
extracted), a second launch (warm: `OVERLAY_VERIFY hashed=0` and `MODEL_CRC
cached=` equal to `models=`), and one after force-stopping the game.
