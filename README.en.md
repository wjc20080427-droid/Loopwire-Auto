[简体中文](README.md) · **English**

# Loopwire Auto

A Watch Dogs launcher for Apple silicon Macs. The full app bundles the runtime. Players supply their own Xbox 360 game files. After the first import, each launch opens the settings screen so you can adjust graphics, frame rate, and controls before choosing **Play**.

> **This is a source preview.** The full app, 18 precompiled runtime components, and game files are not included. The default build opens the settings interface. Importing game files and playing require a build with the matching runtime.

![Settings in the full app](assets/home-en.png)

[Engineering highlights](#engineering-highlights) · [Known limitations](#known-limitations) · [Development history and measurements](docs/engineering.en.md) · [Source and builds](#source-and-builds)

## Import both discs from one ZIP in the full app

The full app requires Apple silicon and macOS 27.2 or later. Testing used an M2 MacBook Air with 8 GB of memory. The following instructions apply to the matching Xbox 360 base game, version `0.0.0.6`.

| Files you have | What to select in **Choose Files** |
| --- | --- |
| One `00007000.zip` | Select the ZIP directly |
| An expanded `00007000` folder | Select the folder containing both disc trees |
| `Watch Dogs.iso` and `Watch Dogs Disc 1.iso` | Keep both together and select either image or their folder |

The ZIP or folder must contain the complete contents of both discs. Look for `game.xex` on the game disc and both `installation1` and `installation2` on the install disc. The name alone does not identify the format. Use a single ZIP or ZIP64 with stored or Deflate entries. Encrypted archives, split archives, and unrelated add-on files are unsupported.

Allow at least 12 GB of free space for the first ZIP or folder import. The launcher preserves the originals and checks both images. Compatible ISO files are read in place. Subsequent launches reuse the selected images.

Once the home screen shows **Ready**, choose **Play**. With the default controls, press Space at the title screen and **L** or controller **X** to skip the online prompt.

<details>
<summary>Import screen and saves</summary>

![Import screen in the full app](assets/import-en.png)

Use **Local Data** to select different files or locate your saves. Progress is stored in `~/Library/Application Support/Loopwire Auto/run/user` for the current macOS account. Saves from older releases are not migrated automatically. The build scripts do not read or bundle personal saves.

</details>

## Engineering highlights

**Version 1.1 changes how the full app imports both discs, checks the local runtime, and manages the game process.** You can inspect all three paths in this repository.

| Problem | How the launcher handles it |
| --- | --- |
| How do you import both discs without keeping an extra extracted copy? | The [importer](launcher/backend/Import.hpp) checks the two sets of 173 and 440 files, then streams data into two temporary images. Both must pass full SHA-256 and directory checks before the pair moves into place. Compatible ISOs are read in place. |
| How does the launcher catch a mismatched driver or a missing library? | The [build script](scripts/build.sh) checks architecture and signatures. [Preflight](launcher/backend/Runtime.hpp) checks that the host is executable and verifies the names, readability, sizes, and SHA-256 digests of all 18 files. A mismatch stops the launch. |
| Why could macOS lose track of the launcher while the game was running? | The [launcher](launcher/backend/Bridge.hpp) now uses `posix_spawn` to keep the AppKit event loop alive. The game holds an exclusive lock while the launcher handles reactivation, normal exit, and failures. |

### Graphics and performance

These measurements come from **earlier full runtime builds** on an M2 MacBook Air with 8 GB of memory and a 60 Hz display. The graphics driver and warm caches are outside this repository.

- **Black flashes in the city.** Version 0.39 deferred cleanup that could clear active texture bindings until the draw had been encoded. In matching stress-test windows, failed lookups for valid requests fell from 90 to zero. The counter tracks one failure mode.
- **Metal pipeline caching.** Regrouping the RC4 archives reduced their size from 340.00 to 313.26 MiB. All 14,488 measurable historical descriptors hit with fallback compilation disabled. A new scene still produced a 200 ms gap during gameplay.
- **Quick menu.** Across 20 F7 openings in RC3, all 614 consecutive presentation intervals were about 33.33 ms. The background kept moving while the menu loaded. The first keypress still took about 210 ms to reach the screen.

## Known limitations

- **Compatibility.** Testing covers the Xbox 360 base release and disc layout above. 1080p30 on an 8 GB M1 remains a target. Other Macs, external displays, first use on a separate clean Mac, and the full campaign still need broader testing.
- **Image quality and frame rate.** Built-in 1440p describes the output after MetalFX upscaling. The usual 1× path renders the main scene at 1152×648 and composites at 1280×720. Start at 30 FPS with VSync. Workload and heat can reduce higher rates. This build uses no frame interpolation.
- **Long sessions.** First-use pipeline creation, GPU queueing, and memory pressure can still cause hitches. Process memory kept rising in a short window with flat Metal allocations. Stability over a two-hour loop of the same route remains unverified.
- **Files and shutdown.** Keep game files and the active cache on local storage. If Finder shows cloud placeholders, choose **Keep Downloaded** and retry. Some earlier runs logged thread waits or GPU warnings at exit. Shutdown still needs wider testing.

**[Read the development history and measurements](docs/engineering.en.md)** for the 30 FPS baseline, an 833 ms stall, the frame interpolation experiment, memory reclamation, and the scope of the 1.1 import and launch tests.

## Source and builds

[Interface](launcher/Main.mm) · [Disc import](launcher/backend/Import.hpp) · [Runtime checks](launcher/backend/Runtime.hpp) · [Process lifecycle](launcher/backend/Bridge.hpp) · [Bundling](scripts/RuntimeKit.mm)

With Apple developer tools and the macOS 27.2 SDK or later, run these commands at the repository root. The tests use synthetic inputs and require no game files.

```sh
./tests/run.sh
./scripts/build.sh
```

The default build produces `build/Loopwire Auto.app` for viewing the interface and adjusting settings. The preview and full app share preferences on the same account. Changes in the preview can affect the next launch of the full app.

**The preview still shows a file picker.** Even with the right game files, preflight stops if the runtime is missing. Extracting the game again cannot supply those components.

<details>
<summary>Build the full app with a matching local runtime</summary>

If you already have a matching full app at `/Applications/Loopwire Auto.app`, the following commands rebuild the launcher and reuse its components in a separate output folder.

```sh
mkdir -p build/local
./scripts/build.sh --with-runtime --output-dir build/local
```

Alternatively, use `--runtime-dir DIR` with an authorized local runtime directory. It must contain `Helpers/` and `Resources/` in the same layout as the full app's `Contents/` folder. Choose one runtime option.

The build checks one precompiled host, 17 dynamic libraries, the icon, and the bundled notices. Missing or mismatched components stop the build. It runs offline, with no host or driver generation and no game import. Choose another destination if an app already exists there. The result is signed ad hoc for local use.

</details>

## Technology

The launcher uses Objective-C++, AppKit, and macOS system libarchive. The runtime builds on [ReXGlue 0.13.1](https://github.com/rexglue/rexglue-sdk/tree/v0.13.1), [Xenia](https://xenia.jp/), [XeniOS](https://github.com/xenios-jp/XeniOS/tree/1c5d5085d5bd5bfa6c710450449379a88377511e), [WatchDogsiOS](https://github.com/ibuhs/WatchDogsiOS/tree/ce5c35bb8c9ad09f448c467a9a3a48701e707e20), and [spirv2air](https://github.com/xenios-jp/spirv2air/tree/58375aecf2ca894055a6fb452d58b8d4cc45cc39). It uses Metal, MetalFX, SDL 3, Tracy, FFmpeg, and libmspack.

The settings screen uses [Ubisoft’s official Watch Dogs artwork](https://store.ubisoft.com/on/demandware.static/-/Sites-masterCatalog/default/dwc200d182/images/pdpbanner/56c4948d88a7e300458b48a0.jpg), © Ubisoft. The image is bundled with the launcher for offline use.

This is an unofficial project. No open-source license is granted for the launcher source at this time. Third-party components retain their own licenses. The game and trademarks belong to their respective owners.
