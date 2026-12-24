<picture><source media="(prefers-color-scheme: dark)" srcset=".github/media/banner-dark.png"><img alt="Zero Hour Reforged" src=".github/media/banner-light.png" width="800"></picture>


## About / نبذة

Zero Hour Reforged for Android (arm64-v8a): C&C Generals Zero Hour from EA's source with bug fixes, a base-building AI and a new interface.

<p dir="rtl">Zero Hour Reforged على أندرويد: إصلاحات لعشرات الأخطاء، وذكاء اصطناعي يبني قاعدته، وواجهة جديدة.</p>

EA published the source of Command & Conquer: Generals and Zero Hour in February 2025. Zero Hour
Reforged is that source worked on as a game: around sixty bugs EA shipped in 2003 fixed, a computer
opponent that builds a base (1.5x income, more when it falls behind, no other edge), a Direct3D 11 renderer and a new
interface. Windows x64 players install it through a free launcher; macOS and Linux
build it from this repository.

Game v3.8.0, released 2026-11-04. Launcher v1.9.3, released the same day. `main` carries work that
is not in a release yet; it sits at the top of [CHANGELOG.md](CHANGELOG.md) and is marked `main` in
the tables below.

[![release](https://img.shields.io/github/v/release/olcayseygan/CnCGeneralsZH-Reforged?style=for-the-badge&label=release&labelColor=0c1220&color=4459b6)](https://github.com/olcayseygan/CnCGeneralsZH-Reforged/releases/latest)
[![last commit](https://img.shields.io/github/last-commit/olcayseygan/CnCGeneralsZH-Reforged/main?style=for-the-badge&label=last%20commit&labelColor=0c1220&color=4459b6)](https://github.com/olcayseygan/CnCGeneralsZH-Reforged/commits/main)
[![license](https://img.shields.io/badge/license-GPL--3.0%20%2B%20EA%20terms-4459b6?style=for-the-badge&labelColor=0c1220)](LICENSE.md)

[zerohour.gg](https://zerohour.gg) · [Play it](#play-it) · [Highlights](#highlights) · [Platforms](#platforms) · [Build it](#build-it) · [Changelog](CHANGELOG.md) · [Discussions](https://github.com/olcayseygan/CnCGeneralsZH-Reforged/discussions)

<img src=".github/media/hero.jpg" alt="A beach battle around two oil derricks: American tanks and Humvees on the left, Chinese tanks and GLA infantry on the right, a Chinese Helix and a MiG overhead" width="100%">

<sub>A three-army fight over oil derricks on a beach, interface hidden.</sub>

## Play it

No EA game data is included in this repository — you need an existing Zero Hour installation (Steam or EA App).

- **Windows:** Download the free launcher from [zerohour.gg](https://zerohour.gg). It locates your Zero Hour install, backs up replaced files, verifies downloads against a signed manifest, and keeps both the game and itself up to date. *(Unsigned installer: Windows SmartScreen will ask once.)*
- **macOS & Linux:** Ready-to-run builds (Mac `.app` and Linux AppImage, Steam Deck compatible) are on [zerohour.gg](https://zerohour.gg) and [GitHub Releases](https://github.com/olcayseygan/CnCGeneralsZH-Reforged/releases/latest). They find your Zero Hour install automatically without modifying it. See [docs/configuration.md](docs/configuration.md) for install discovery and disc/ISO extraction.
- **Android:** Features a dedicated two-thumb touch UI, built-in updater, and wireless data transfer straight from the PC launcher.

## Highlights

- **64-bit, 60 Hz engine:** Logic runs on its own thread alongside rendering, with revamped pathfinding, smoother vehicle turning and formation movement, balanced supply income across all three factions, and support for up to 32 players. Replays and LAN/online matches stay bit-deterministic across Windows, macOS, and Linux.
- **Classic or Reforged graphics:** Draws through Direct3D 11 on Windows (`-d3d9` still available), Metal on macOS, and Vulkan on Linux and Android. Switch freely between the 2003 Classic look and Reforged: sun and tree-crown shadows, modern water with wakes and foam, volumetric hazard clouds, firelight, ambient occlusion, HDR tone mapping, MSAA, Smooth Motion above 60 Hz, and GPU-drawn smoke past the particle cap.
- **Online multiplayer, Co-op & game modes:** Built-in online hub with custom and ranked rooms, friends, invites, and **Co-op Campaign & Generals' Challenge** missions. Beyond Classic Skirmish, play **Direct Strike**, **Art of Defense**, **Apocalypse**, **King of the Hill**, **Deathmatch**, **Nomad**, and **One Flag** (team shares a single country).
- **Fair Skirmish AI & Random Maps:** Computer opponents build full bases, expand, capture oil derricks, and play 13 personalities (Attacker, Turtle, Economist, Air Force, Rusher, Raider, Tech, and more) on equal income by default, with an optional *AI Bonus Income* toggle. Generate fresh skirmish maps across 6 biomes and 9 layouts.
- **Modern Interface & Replays:** Per-faction HUDs, 16 player colors, build cards with unit stats, idle-unit buttons, in-game hotkeys and options, observer drawer, timeline replay scrubber (0.5x–8x), post-match charts and build-order timeline, and 6 languages (English, Turkish, German, Ukrainian, Russian, French).

![Night battle with firelight illuminating trees while an A-10 and Comanches cross overhead](.github/media/night-fire.jpg)

<sub>Night fight: ground fire lights the surrounding trees while an A-10 and Comanches cross overhead.</sub>

![Modern water with two PT boats leaving foam wakes up a channel](.github/media/water.jpg)

<sub>Modern water: two PT boats leave foam wakes up a channel between cliffs.</sub>

![In-match interface in Turkish with the Ranger build card open](.github/media/hud-tr.jpg)

<sub>In-match interface (Turkish) with the Ranger build card open.</sub>

## Platforms

| Platform | Renderer | Status |
|:--|:--|:--|
| Windows x64 | Direct3D 11 (`-d3d9` optional) | Primary build, installed via launcher |
| Windows ARM64 | Direct3D 11 / 9 | Builds; not yet tested on ARM64 hardware |
| macOS (Apple silicon & Intel) | Metal via SDL3 | Playable; `.app` on releases (ad-hoc signed) |
| Linux x86_64 & Steam Deck | Vulkan via SDL3 | Playable; AppImage on releases, `.deb`/`.rpm`/Arch/Flatpak scripts |
| Linux arm64 | Vulkan via SDL3 | Builds and passes `ctest` |
| Android | Vulkan via SDL3 | Playable with native touch controls |

None of these run under Wine or Proton — every platform runs natively.

## Build it

Every desktop platform builds from a fresh clone with one command (64-bit only). It fetches stripped dependencies automatically, configures, and builds Release. Append `Release test` to run `ctest`.

## Under the hood

`Main/WinMain.cpp` builds a `Win32GameEngine` (`Main/PosixMain.cpp` its SDL3 twin) and calls
`GameMain`. That class is the whole device binding: a dozen factories pick the concrete class behind
every abstract interface the engine names, and nothing under `GameEngine/` names a device type.

The logic and client split is the determinism boundary. `GameLogic` owns every `Object` and everything
that has to checksum identically on every machine in a network game; `GameClient` owns drawables and
input. Input never reaches logic directly. It becomes a message on a stream, and whatever survives the
translators lands on the command list for the next logic frame. On Windows, that frame is worked out
on a thread of its own while the client draws the last one: since 3.2.0 outside network games, and
since 3.6.0 in them.
Objects are composed from modules declared in INI, so a new behaviour is a module class and an INI
block rather than an edit to `Object`.

| Path | What lives there |
|:--|:--|
| `GeneralsMD/Code/GameEngine/` | the game itself: logic, client, network, INI parsing |
| `GeneralsMD/Code/GameEngineDevice/` | the devices: W3D and Direct3D 11, SDL3 and POSIX, Win32, audio, video |
| `GeneralsMD/Code/Libraries/Source/WWVegas/` | Westwood's own libraries, older than the game and unaware of it |
| `GeneralsMD/Code/Data/` | the fork's INI, strings, interface pages and the Turkish and German text |
| `GeneralsMD/Code/Tests/` | the test harnesses, FFReference among them |
| `GeneralsMD/Code/Tools/` | the vendor scripts, packaging and the build fingerprint |
| `GeneralsMD/Run/` | where the exe lands, where your `*.big` go, and the only place the game starts |
| `Generals/` | the base game's tree as EA released it; nothing here builds it |
| `Tools/` | side tools in Python: PathLab for movement ideas, the balance harness and `graphify.py` for the code graph |

A network join no longer compares the exe's bytes. It hashes a CRC-32 over the sources listed in
`GeneralsMD/Code/BuildFingerprint.manifest`, so two builds of the same source agree whatever compiled
them, and any source change separates them.

`Tools/graphify.py` reads the tree into a graph: it parses the C++ and the Java and Kotlin sources,
records what includes, imports, inherits from and calls what, and writes `graphify-out/` with
`graph.json` and a viewer that is one file. `python3 Tools/graphify.py build` takes about a minute for
the whole tree; `python3 Tools/graphify.py serve --port 12000` opens the viewer, where a search leads
to a symbol, a symbol to its neighbours, and a double-click drills from directory to file to symbol.

## Not there yet

- Internet play. LAN works between separate PCs; matches over the internet wait on a lobby server of
  Reforged's own, which is still on paper. A network game needs every player on the same version.
- A Direct3D 11 frame still costs a little more than a Direct3D 9 one, 7.6 ms against 6.3 ms on a
  screen full of Inferno Cannon fire. `-d3d9` is the way back.
- Volumetric clouds stay off by default until their cost in a big battle is measured.
- No gamepad, and no Direct3D 12.
- The Windows ARM64 build has not run on an ARM64 machine, and the macOS and Linux packages carry no
  upscaled art. A match between Windows and a Mac has not been played.
- Replays and mid-match saves from before 3.0.0's 60-step battle do not load. Replays recorded before
  the battle changes of 3.5.0 to 3.8.0, or of `main`, play out differently, and a game needs every
  player on the same version.
- SafeDisc stays stubbed.

## Help out

The one machine this is built on cannot test a LAN match between two real PCs. Play one, Windows
against Windows or Windows against a Mac, and report it as an
[issue](https://github.com/olcayseygan/CnCGeneralsZH-Reforged/issues), a clean match as well as a
broken one.

Pull requests are welcome. [CONTRIBUTING.md](CONTRIBUTING.md) has the commit format and the check
every pull request runs, and [Discussions](https://github.com/olcayseygan/CnCGeneralsZH-Reforged/discussions)
is open for anything that is not an issue yet.

## Credits

Electronic Arts released the source in 2025. İlyas Akın (ilyasakin) wrote the macOS, Linux and Windows
ARM64 port, and Andreas Berger found the macOS and Linux build breaks that followed 3.0.0.
Fixes taken from [TheSuperHackers/GeneralsGameCode](https://github.com/TheSuperHackers/GeneralsGameCode),
the community's CMake port of the same source, are credited where they landed, in the code and in the
commits. Third-party libraries are fetched at pinned versions and keep their own licences;
[NOTICE.md](NOTICE.md) lists who wrote what and under which licence.

<details>
<summary>EA's original README</summary>

<br>

This repository includes source code for Command & Conquer Generals, and its expansion pack Zero Hour. This release provides support to the Steam Workshop for both games ([C&C Generals](https://steamcommunity.com/workshop/browse/?appid=2229870) and [C&C Generals - Zero Hour](https://steamcommunity.com/workshop/browse/?appid=2732960)).

### Dependencies

If you wish to rebuild the source code and tools successfully you will need to find or write new replacements (or remove the code using them entirely) for the following libraries;

- DirectX SDK (Version 9.0 or higher) (expected path `\Code\Libraries\DirectX\`)
- STLport (4.5.3) - (expected path `\Code\Libraries\STLport-4.5.3`)
- 3DSMax 4 SDK - (expected path `\Code\Libraries\Max4SDK\`)
- NVASM - (expected path `\Code\Tools\NVASM\`)
- BYTEmark - (expected path `\Code\Libraries\Source\Benchmark`)
- RAD Miles Sound System SDK - (expected path `\Code\Libraries\Source\WWVegas\Miles6\`)
- RAD Bink SDK - (expected path `\Code\GameEngineDevice\Include\VideoDevice\Bink`)
- SafeDisk API - (expected path `\Code\GameEngine\Include\Common\SafeDisk` and `\Code\Tools\Launcher\SafeDisk\`)
- Miles Sound System "Asimp3" - (expected path `\Code\Libraries\WPAudio\Asimp3`)
- GameSpy SDK - (expected path `\Code\Libraries\Source\GameSpy\`)
- ZLib (1.1.4) - (expected path `\Code\Libraries\Source\Compression\ZLib\`)
- LZH-Light (1.0) - (expected path `\Code\Libraries\Source\Compression\LZHCompress\CompLibSource` and `CompLibHeader`)

### Compiling (Win32 Only)

To use the compiled binaries, you must own the game. The C&C Ultimate Collection is available for purchase on [EA App](https://www.ea.com/en-gb/games/command-and-conquer/command-and-conquer-the-ultimate-collection/buy/pc) or [Steam](https://store.steampowered.com/bundle/39394/Command__Conquer_The_Ultimate_Collection/).

The quickest way to build all configurations in the project is to open `rts.dsw` in Microsoft Visual Studio C++ 6.0 (SP6 recommended for binary matching to Generals patch 1.08 and Zero Hour patch 1.04) and select Build -> Batch Build, then hit the “Rebuild All” button.

If you wish to compile the code under a modern version of Microsoft Visual Studio, you can convert the legacy project file to a modern MSVC solution by opening `rts.dsw` in Microsoft Visual Studio .NET 2003, and then opening the newly created project and solution file in MSVC 2015 or newer.

NOTE: As modern versions of MSVC enforce newer revisions of the C++ standard, you will need to make extensive changes to the codebase before it successfully compiles, even more so if you plan on compiling for the Win64 platform.

When the workspace has finished building, the compiled binaries will be copied to the folder called `/Run/` found in the root of each games directory.

### Known Issues

Windows has a policy where executables that contain words “version”, “update” or “install” in their filename will require UAC Elevation to run. This will affect “versionUpdate” and “buildVersionUpdate” projects from running as post-build events. Renaming the output binary name for these projects to not include these words should resolve the issue for you.

### STLport

For manual CMake steps, ARM64 cross-builds, local overrides, and portable Linux packaging, see [docs/building.md](docs/building.md).

## Documentation

- [CHANGELOG.md](CHANGELOG.md) — full release history and before/after measurements
- [docs/configuration.md](docs/configuration.md) — command-line switches, hidden `Options.ini` / `Hotkeys.ini` settings, and POSIX install discovery
- [docs/building.md](docs/building.md) — detailed Windows, macOS, and Linux build instructions
- [docs/architecture.md](docs/architecture.md) — engine layout, determinism boundary, and how changes are tested
- [PORTING.md](PORTING.md) — macOS/Linux porting options and known issues
- [CONTRIBUTING.md](CONTRIBUTING.md) — commit conventions and pull request checks

## Credits & License

Electronic Arts released the source in 2025 (see [EA's original README](docs/EA-README.md)). İlyas Akın (`ilyasakin`) wrote the macOS, Linux, and Windows ARM64 port, and Andreas Berger tracked down post-3.0 POSIX build breaks. Community fixes from [TheSuperHackers/GeneralsGameCode](https://github.com/TheSuperHackers/GeneralsGameCode) are credited in commits and source. Third-party library licenses are listed in [NOTICE.md](NOTICE.md).

Pull requests and bug reports are welcome via [Issues](https://github.com/olcayseygan/CnCGeneralsZH-Reforged/issues) and [Discussions](https://github.com/olcayseygan/CnCGeneralsZH-Reforged/discussions).

<sub>GPL v3 with additional terms — see [LICENSE.md](LICENSE.md). Preservation release © Electronic Arts. Not affiliated with or endorsed by Electronic Arts.</sub>
