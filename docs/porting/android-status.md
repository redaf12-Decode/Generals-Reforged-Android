# Android port: what works, and what is still missing

This is the state of the arm64-v8a port as of the `Kilo/Android-Port-Completion`
branch.  It is deliberately blunt: a build that packages an APK is not a port
that runs.

## What is finished

- **The native build.** `GeneralsMD/Code/Tools/vendor.sh`, then CMake with the
  NDK toolchain, produces `libgenerals.so` for arm64-v8a.  SDL3 (video, events,
  GPU), miniaudio (sound), FFmpeg (Bink movies), FreeType and the D3D9-shaped
  renderer that targets SDL's GPU API all compile and link.
- **The APK.** `Tools/android-packages.sh` generates the Gradle project, stages
  the game's Java classes and SDL3's `org.libsdl.app`, strips the native
  libraries with `llvm-strip`, stages the fork's `Data/` and `Art/` overlay as
  APK assets, and signs a debug APK.  `./build-android.sh` does the whole thing
  in one command; CI (`Build Android APK`) does the same and validates the
  result.
- **Fonts.** Nothing in this repository ships a font, and the `.wnd` files ask
  for Arial, Courier New and Arial Unicode MS, which Android does not have under
  those names.  `AndroidMain.cpp` now registers the device's own faces
  (`/system/fonts/Roboto*`, DroidSansFallback, Noto CJK where present) and
  `glyphrasteriser.cpp` resolves an unknown face to the first registered regular
  font.  Text draws.
- **Input.** Touch reaches the game as mouse input; a gamepad is reported through
  SDL.
- **Install root.** The setup screen (`SetupActivity`, the LAUNCHER entry point)
  picks the Zero Hour folder once through the system folder picker
  (`ACTION_OPEN_DOCUMENT_TREE`, its read grant taken as persistable), stages it
  into the app's own internal storage (`<files>/gamedata`, incrementally:
  `SafTreeStager`, `GameDataStaging`) and starts the game rooted at that copy
  (`-root`).  No storage permission is declared: the engine's POSIX reads run on
  the app's own files, and the player's installation is only ever read.  A
  separate original Generals folder can be staged into `ZH_Generals/` inside the
  copy.  The game activity (`NativeActivity`) is SDLActivity, still loads
  `libgenerals.so` and still calls `SDL_main`.
- **Launcher UI.** The setup screen is Jetpack Compose with Material 3
  (`android/app/src/main/kotlin/com/ports/zerohourreforged/ui`), hosted by the Java
  `SetupActivity` through `LauncherHost`:
  the Activity owns the picker, the staging thread, the validation and the launch, and
  publishes its state; the screen only draws it, so it cannot show a folder as ready
  that was not validated.  The screen is three destinations behind a persistent bottom
  bar - Home, Settings, Help (see
  [The launcher's navigation](#the-launchers-navigation-redesigned)) - and Home opens on
  the launch action, with the game folder under it.  `ui/theme` is the shared design
  system - brand palette with
  measured contrast, type, shape, spacing, and an appearance preference (follow system
  / light / dark, optional wallpaper colours) persisted in its own preferences file.
  `ui/theme/WindowAppearance.kt` paints the platform window and the system bars from the
  Compose scheme and makes the launcher edge-to-edge; the game Activity is never
  touched, so SDL keeps ownership of its surface.  The strings, window colours and
  window themes live in `android/app/src/main/res`, resources of the Gradle project
  itself.  The launcher's Compose host is a `ComponentActivity`; the game
  stays `NativeActivity` (SDLActivity), still loading `libgenerals.so` and calling
  `SDL_main`.
- **System requirements screen.** `CompatibilityActivity` (Compose, same design system),
  reached from Advanced options, answers three questions: what this device is, what its
  graphics driver says it can do, and whether the renderer the player selected will run.
  `CompatibilityEvaluator` decides the verdict from `DeviceCapabilities` plus a `GpuInfo`
  the screen detects itself - the GPU's name from the OpenGL ES driver's `GL_RENDERER`,
  and, when `libgpuinfo.so` is packaged, the Vulkan physical device's properties, required
  extensions and required features.  A fact the platform does not expose is never
  guessed: the GPU is named only by its own driver, and a requirement the driver could not
  be asked about is reported as unverified rather than passed.  See
  [The requirements screen (simplified)](#the-requirements-screen-simplified).
- **Storage tests.** `GeneralsMD/Code/Tests/run_android_storage_tests.sh` runs 69
  host checks over the storage rules (staging plan, layout, deployment policy,
  install-folder validator, SAF URI shapes, picker decision, preflight); the
  build workflow runs it before packaging and refuses an APK that declares a
  storage permission.
- **Vulkan probe tests.** `GeneralsMD/Code/Tests/run_android_vulkan_probe_tests.sh` runs the
  real probe report parser over recorded answers - "no device" against a missing library, a
  refused instance and a failed enumeration - and then checks the JNI contract the compiler
  cannot see: the exported symbol, the status tokens, `VK_INCOMPLETE` handling and the
  extension/feature names against `AndroidRequirements`.  The build workflow runs it, and also
  refuses a packaged APK whose `libgpuinfo.so` is absent, not AArch64, does not export the probe
  entry point, or does not link `libvulkan.so`.
- **Theme contract.** A theme is a runtime string reference, so a missing style,
  a dropped night configuration or a game surface inheriting the presentation
  theme is a green build and a broken screen.  Two checks cover it: the host
  test `ThemeContractTest` reads the staged manifest and `res` (styles, parents,
  night overrides, colour references, activity assignments) and
  `Tools/verify-android-themes.py` resolves the packaged resource ids back to
  names in the APK, where `aapt dump xmltree` alone only prints numbers.
- **[CI](https://github.com/redaf12-Decode/Generals-Reforged-Android/actions/workflows/build-android.yml).**
  `.github/workflows/build-android.yml` configures, builds, packages and
  statically validates the APK (package name, launchable activity, SDK levels,
  arm64-v8a as the only ABI, AArch64 ELF for every packaged library, only the
  engine's libraries packaged, every non-system `DT_NEEDED` present, the theme
  contract above).  Kotlin and Compose artifacts are cached between runs
  (`gradle/actions/setup-gradle`) and the workflow proves the cache is complete
  by re-resolving and recompiling with `--offline`.

## What is missing

Ordered by what stands between the current APK and a playable game.

1. **Nobody has run it.**  The port has never been started on a device or an
   emulator.  CI checks that the APK is well formed, not that the game boots,
   reaches the main menu, renders a frame or plays a sound.  Everything below is
   a guess until this happens; several of the items below are things only a run
   will confirm or deny.

2. **No x86_64 build, so no emulator can run it.**  `abiFilters` is arm64-v8a
   only.  Android emulators on x86_64 hosts run x86_64 system images (arm
   images are unusably slow, and the arm64 images need an arm64 host), so the
   first real run needs either a physical device or an x86_64 ABI added to the
   build.  This is the cheapest way to unblock item 1.

3. **Release is signed with the debug key.**  `app/build.gradle.kts` points both
   `debug` and `release` at the debug keystore, so a "release" APK cannot be
   published, cannot be upgraded over an install signed with a real key, and
   carries a key whose password is public.  A keystore, `key.properties` and a
   `signingConfigs.release` branch are needed before this is distributable.

4. **minSdk is 34.**  The manifest asks for Android 14 (API 34) because of
   Vulkan 1.3.  That excludes every Android 13 and older device, which is most
   of them.  SDL's Vulkan backend works back to API 24 with Vulkan 1.0/1.1
   features, so the real floor is a decision about which GPU features the
   renderer needs, not something the build system forces.

5. **The game data is not in the APK, and cannot be.**  Retail Zero Hour `.big`
   files are the player's own.  The Reforged art archives (`Reforged*.big`,
   about 1.65 GB) are fetched by `vendor.sh` for the desktop builds and are not
   part of the APK either; the APK carries only the fork's loose `Data/` and
   `Art/` overlay.  The first launch therefore needs a folder containing
   `INIZH.big` and a Generals folder containing `Textures.big`.

6. **Fonts are approximated.**  Roboto is not Arial, and the game's `.wnd`
   layout was measured against Arial.  Some dialogs will wrap differently, and
   the bitmap-heavy HUD faces may sit a pixel or two off.  Bundling the metric
   compatible faces (Liberation Sans for Arial, Liberation Mono for Courier New,
   a Unicode fallback for Arial Unicode MS) under `android/app/src/main/res/fonts` and letting
   `registerBundledFonts` pick them up would remove the guesswork.

7. **The extracted overlay is never refreshed.**  `extractApkAssetsOverlay`
   writes a `.extracted` stamp and skips everything afterwards, and the stamp
   knows nothing about the app version.  An update that changes the overlay will
   keep serving the old files until the app's data is cleared.  The stamp should
   carry the manifest's hash or the version code.

8. **The staged copy costs the installation's size in app storage.**  The game
   reads `.big` archives with ordinary `open()`, so it needs real paths, and the
   system folder picker only hands back `content://` URIs.  The launcher therefore
   copies the picked folder into `<files>/gamedata` (incrementally, once), which
   needs roughly the installation's size in internal storage on top of the
   original.  That is the price of needing no "All files access" permission; a
   player with the game on an SD card has to free that space first.

9. **Two CI workflows, and the second one is dead.**  `android-ci.yml` still
   pins NDK r26d, still tries to start an arm64 emulator and run a headless
   test, and has not passed since it was written (its last three runs on `main`
   failed).  Either it becomes the runtime test that item 1 needs, or it should
   go; leaving it failing trains people to ignore CI.

10. **No test runs on Android at all.**  `build-android.sh Release test` is a
    stub that prints "requires test runner APK" and skips.  The desktop suites
    (`GeneralsMD/Code/Tests`) are not built for Android.  A headless
    `-headless` run under `adb` that reaches a frame and exits non-zero on a
    crash would be worth more than the whole static validation step.

11. **Touch is mouse emulation.**  A tap is a click, a drag is a drag.  There is
    no two-finger pan, no pinch, no on-screen control for right-click or the
    camera, and no way to reach commands that the desktop build binds to keys.
    Menus scale with `fontScale` only in so far as the layout allows.

12. **Lifecycle, audio focus and cutouts are unverified.**  `onPause` stops the
    game loop, but whether a phone call, a rotation lock, or the home button
    leaves the game in a resumable state has never been seen.  Notches and
    display cutouts are not handled (the activity is landscape and full screen).

13. **No AAB, no per-ABI or per-density splits.**  One APK, 130 MB (124 MiB)
    built from run 46127386906: 52 MB of native libraries (51 MB of that
    `libgenerals.so`), 59 MB of overlay art (186 MB before deflate, mostly
    uncompressed TGA) and 18 MB of dex.  Play would want an AAB; users would
    want the art compressed to a GPU format the game can already load.

14. **Video playback and online play are untested.**  Bink decoding goes through
    FFmpeg statically; hardware decode is not used.  The online lobby's services
    are long dead, and LAN play over Wi-Fi has not been tried against a desktop
    build.

## The launcher's navigation (redesigned)

The launcher was one scrolling column: launch, folder, verdict, the archives' checks, then the
language and appearance preferences, then the requirements and log screens, with the explanation of
what a game folder has to contain under each of them.  Everything was reachable and nothing was
findable: the action the application exists for had a button in the middle of a page of paragraphs,
and two support screens nobody presses on a working installation sat beside it.

It is now three destinations behind a persistent bottom bar, and the order of Home is the point:

| Destination | Holds |
|:--|:--|
| Home (الرئيسية) | the launch action, first and full width in the brand gold with its play glyph; the game folder card (name, engine path, choose/forget); one verdict line |
| Settings (الإعدادات) | the launcher language, and the appearance preference (follow system / light / dark, wallpaper colours) |
| Help (مساعدة) | the application's own information (version, build commit), how to use it, and the requirements and log screens |

The reference launcher this port was measured against draws its bar with Java and XML, a
`BottomNavigationView` and its own vector drawables; this launcher is Compose, so its *behaviour* was
ported, not its code: the same three destinations in the same order, a gold active state against
neutral grey, a pill behind the selected glyph, and the bar pinned to the left-to-right icon order in
every locale.  The icons come from `material-icons-core`, which Compose already ships, so the bar adds
no dependency and no artwork (`Icons.Filled.Home`, `Settings`, `Info`).

Home draws one verdict line, not a card per archive. The per-archive breakdown that used to sit under
it - Zero Hour core, the original Generals files, the optional Reforged art, each with its own status
card and "?" - is gone: the backend still runs every one of those checks on every validation, still
fills `LauncherUiState`'s per-archive fields, still logs the archive that failed, and still refuses to
launch while Zero Hour's own files are missing; only the drawing of the list was removed, because the
sentence the verdict line already carries says where the player stands and what to do next.

What keeps it one screen rather than three:

- `LauncherScreen` holds the selected destination in `rememberSaveable`, keyed by name rather than by
  ordinal (an extended enum must not restore into the wrong page).  Switching destinations never
  recreates the Activity, never re-reads the folder and never re-creates a page, so a copy that is
  staging keeps staging while the player reads Help.
- Each destination's scroll offset is remembered, and its page is wrapped in a
  `rememberSaveableStateHolder` provider, so coming back finds it as it was left.
- The page swap is a 220ms fade-and-rise of the *incoming* page, applied after the destination has
  already changed: the bar's highlight and the page never disagree, and a tap never waits on an
  animation.

The bar animates only what a tap changes (`ui/components/BottomNavigationBar.kt`): the icon springs to
1.16 and back on a damped spring, the gold pill behind it grows in, the glyph rises a pixel and the
icon and label cross-fade to the accent colour.  Nothing repeats, nothing runs on load, and the game
launch is untouched by any of it - the game Activity is still SDL's.

Explanations moved out of the layout and behind a "?" (`ui/components/ContextualHelp.kt`,
`ui/components/Section.kt`): a 22dp ring in a 48dp touch target beside the heading of a section that
genuinely needs one - the game folder, wallpaper colours, the launcher language,
the logs - opening a Material dialog that a tap outside dismisses.  Play, Home, Back and Close have
none.  The Arabic and English text of every explanation lives in `android/app/src/main/res/values*/strings.xml` with
the rest.

Two host tests cover the result.  `LauncherNavigationTest` drives the real `SetupActivity` through
`androidx.compose.ui:ui-test-junit4` on Robolectric: it asserts the launch action is drawn above the
game folder card, that each destination opens its own page and that the previous one is gone, that
the folder section's explanation is absent until the "?" is tapped and absent again after Close, that
the two support screens are on Help and no longer on Home, and that the page ends above the bar
rather than behind it.  `LauncherArabicLayoutTest` runs the same activity under
`ar-rSA-ldrtl`: the labels are the Arabic ones, every destination opens, and the bar keeps Home on
the left.  The Compose test dependency is `testImplementation` only; nothing it pulls reaches the APK.

What is still unverified: the same thing as the rest of the port - that this is what it looks like on
a device.  The tests read the Compose semantics tree, not pixels.

## The requirements screen (simplified)

The screen used to be a list of requirements to compare by hand: minimum and recommended
processor profiles, a storage note, the GPU families that might work, and four rows headed
"not available" that explained which facts the Android API cannot expose.  None of it
answered the question a player brings to the screen, and some of it was no longer true -
the storage note still described a staged copy of the game folder, which the launcher has
not made since it began reading the selected folder in place.

It is now three sections:

- **Device** - model, Android release, CPU architecture, memory, as reported.
- **Graphics** - the GPU, named by the driver, with the manufacturer and both APIs'
  versions; "Detect again" repeats the probe.
- **Compatibility** - `CompatibilityEvaluator`'s verdict and its three checks: Android
  version, CPU architecture, and the requirement of the renderer the player selected.

Naming the GPU needs a call the Android SDK does not offer.  `EglGpuProbe` creates a
one-pixel off-screen EGL context and reads `GL_RENDERER`, `GL_VENDOR` and `GL_VERSION`,
which every driver answers and none of them formats identically, so the version is parsed
out of the string rather than assumed.  Vulkan is harder: `VkPhysicalDeviceProperties`,
the device extension list and the required features have no Java binding at all, so
`android/app/src/main/cpp/gpu_info_jni.c` builds `libgpuinfo.so` - an instance, the
physical devices, their properties, three extensions and three features, then everything
destroyed.  It creates no logical device and no swapchain, so it cannot disturb the
engine's later use of the driver, and it is a separate library so the launcher never loads
the engine to ask a question.  `android-packages.sh` builds it with the same NDK the engine
uses; an APK assembled by Gradle alone (an Android Studio build) has no probe, and the
launcher reports the GPU from the GLES driver with the Vulkan requirement unverified
rather than failing.

The probe answers with a header plus one report per physical device, and the header is what
makes the difference between an answer and a failure visible.  `status=devices` and
`status=no-device` mean the loader answered; `create-instance-failed`, `enumerate-failed` and
`out-of-memory` mean it could not, and carry the `VkResult` that ended the attempt.  Every
`VkResult` is checked, `VK_INCOMPLETE` is retried (a device list can change between the size
query and the fetch), and the instance is destroyed on every exit path.  A device whose
loader lists nothing has no Vulkan; a build without the library, a loader that refuses an
instance and an enumeration that fails have not answered the question, and the screen says so
in those words.

Four rules keep the screen honest, and each has a host test:

- The name shown is the driver's own string for the *selected* backend; nothing is inferred
  from the phone's model, and a device whose driver stayed silent says so.
- "Could not be verified" is never shown as "not available".  `VulkanProbeOutcome` is the
  single place that distinction is made, so the screen and `CompatibilityEvaluator` cannot
  disagree about it, and each failure keeps the loader's own reason for the diagnostic log.
- A missing extension or feature is named, in the check that failed, because that is the
  only actionable thing the screen can say about it.
- Software Vulkan (`VK_PHYSICAL_DEVICE_TYPE_CPU`, which is what an emulator's SwiftShader
  reports) is called out as software.  It satisfies Vulkan on paper and cannot run the
  renderer.

"Detect again" is a real second probe, not a cached answer re-shown: `GpuDetectionCoordinator`
runs at most one probe at a time, lets a screen that opens during a detection share it, and
stamps each request with a generation so a slow probe cannot overwrite the answer of a
detection pressed after it.  A probe that throws is not cached, so the next attempt retries
instead of awaiting a task that has already failed.

`CompatibilityScreenTest` composes the screen with fabricated driver reports (no device,
no driver, a probe that could not be loaded) and asserts what is shown, including that the
removed rows stay removed; `CompatibilityEvaluatorTest`, `GpuInfoTest` and
`VulkanDeviceInfoTest` cover the rules above without Android at all, and
`GpuDetectionCoordinatorTest` covers the refresh ordering with a probe that is a lambda.

`GeneralsMD/Code/Tests/run_android_vulkan_probe_tests.sh` runs on the build host: it executes
the real report parser over recorded answers, then checks the JNI contract against the
sources - the exported symbol the Java class declares, every status token the parser
understands, `VK_INCOMPLETE` handling, and that the extension and feature names the library
queries are the ones `AndroidRequirements` requires - because no compiler sees across JNI.
The build workflow also inspects the packaged APK: `lib/arm64-v8a/libgpuinfo.so` must be
present, be AArch64, export `Java_com_ports_zerohourreforged_NativeVulkanProbe_nativeEnumerate`,
link `libvulkan.so` and not depend on `libgenerals.so`.

What is still unverified: the probe on real hardware.  It is compiled, its ELF is checked
in the packaged APK and its parser is exercised on the host, but no runner in this
repository's CI has a Vulkan driver, so the first real `VkPhysicalDeviceProperties` this code
reads will be on a phone or on an emulator with a working Vulkan implementation.  A green
build therefore says the probe can answer, not that a given device answered.

## The launcher's first frame (fixed)

The launcher used to close itself on every supported device: the system splash appeared, the
process died, and the home screen came back.  The cause was one call -
`ApplicationHeader` loading the application icon with `painterResource(R.mipmap.ic_launcher)`.
`minSdk` is 34, so that mipmap resolves to the adaptive icon (`mipmap-anydpi-v26/ic_launcher.xml`),
which is neither a `<vector>` nor a bitmap; Compose refused it with

    java.lang.IllegalArgumentException: Only VectorDrawables and rasterized asset types are
    supported ex. PNG, JPG, WEBP
        at androidx.compose.ui.res.PainterResources_androidKt.loadVectorResource
        at ...ui.components.ApplicationHeaderKt.ApplicationHeader(ApplicationHeader.kt:67)
        at ...ui.screens.launcher.LauncherScreenKt$LauncherScreen$5.invoke(LauncherScreen.kt:126)

thrown while `LauncherScreen` composed, before the first frame.  The APK, the manifest, the theme
contract and every static check were green: a resource id is resolved at runtime, so nothing in the
build could see it.

The icon is now drawn the way the system draws it - `@color/ic_launcher_background` behind the
`@drawable/ic_launcher_foreground` vector - which is the same artwork and both layers are loadable.

Three things now fail instead of the application:

- `LauncherStartupTest` (Robolectric, API 34) builds the real `SetupActivity` and
  `CompatibilityActivity` against the real manifest, resources and Compose tree, and fails if the
  startup path throws.  It also drives background/foreground and recreation from a saved bundle,
  because a launcher that opens but dies on the way back is equally broken.
- `ComposeResourceLoadTest` states the rule directly: no `painterResource`/`imageResource` call may
  address a mipmap, and anything loaded from `drawable/` must be a vector or a bitmap.
- `NativeApplication` logs every startup stage under the `ZeroHourReforged` tag, and installs an
  uncaught-exception handler that writes the full trace before the platform handler runs, so the
  next crash arrives as a trace rather than as "it closed".

`BuildConfig.SOURCE_COMMIT` (the commit the APK was built from) is logged as the first line, so an
installed APK can be identified instead of assumed to be the newest build.

What is still unverified: the same thing as before - that all of this happens on a device.  The
launcher is exercised on the host, not on hardware.

## How to check the build yourself

```bash
export ANDROID_NDK_HOME=/path/to/ndk/27.2.12479018
export ANDROID_HOME=/path/to/android-sdk
./build-android.sh                       # -> build-android/apk/ZeroHourReforged.apk
adb install -r build-android/apk/ZeroHourReforged.apk
adb shell am start -n com.ports.zerohourreforged/.SetupActivity
adb logcat | grep -i "GeneralsAndroid\|zerohourreforged"
```

The first launch is the setup screen: it asks for the Zero Hour folder through the system picker
and copies it into the app's storage (a progress bar, gigabytes on the first run).  Point it at a
folder holding `INIZH.big`, or at the folder that holds both games; if Generals is somewhere else,
choose it with the second button.  The game (`NativeActivity`) is started from there.
