[Project home](../README.en.md) · [简体中文](engineering.zh-CN.md)

# Loopwire Auto development history and measurements

**Why recommend 1440p at 30 FPS on the built-in display? Why can a new area stutter after a perfect cache replay? How does one ZIP supply two discs?** The answers depend on display cadence, draw state, and the importer. These notes trace those decisions from the Watch Dogs Native prototype to Loopwire Auto 1.1.

[Disc import](#disc-import) · [Process lifecycle](#process-lifecycle) · [Runtime architecture](#runtime-architecture) · [Image quality and frame rate](#image-quality-and-frame-rate) · [Textures and black flashes](#textures-and-black-flashes) · [Pipeline caching](#pipeline-caching) · [Menus and input](#menus-and-input) · [Memory and heat](#memory-and-heat) · [Test coverage](#test-coverage)

| Evidence | What it tells us |
| --- | --- |
| Public 1.1 launcher code and offline tests | How the launcher imports files, checks the local environment, applies settings, and manages a child process |
| Local 1.1 app with the matching runtime | Results of a full two-disc import, image reuse, launch, and exit checks |
| 0.x builds, 1.0 release candidates, and the memory experiments | Why the Metal renderer, presentation, cache, and memory policies changed. Each measurement applies to the named build and sample window. |

The reference machine was a fanless M2 MacBook Air with an 8-core CPU, 8-core GPU, 8 GB of unified memory, a 60 Hz built-in display, and macOS 27.2.1. The public repository excludes the game, precompiled host, driver, and development machine’s render caches. The offline tests below run without them.

## Disc import

### How 1.1 finds two discs in one archive

`00007000` names the enclosing directory. The launcher looks for a game disc containing `game.xex` and an install disc containing `installation2/common.dat`. Their directory trees must be separate. A missing disc, two copies of one disc, unrelated content packages, or a different base build can all stop import even when the ZIP has the expected name.

| Xbox 360 base release `0.0.0.6` | Regular files | Payload bytes | Image bytes |
| --- | ---: | ---: | ---: |
| Game disc | 173 | 4,311,912,319 | 4,312,137,728 |
| Install disc | 440 | 7,214,865,126 | 7,215,448,064 |
| Total | 613 | 11,526,777,445 | 11,527,585,792 |

Images also contain directories and sector padding. A first import from a ZIP or folder requires **12 GB of free space** and preserves the source. If you already have both compatible ISOs, keep them together and select either one. Reading them in place avoids writing about 11.53 GB of new images.

1. **Plan the layout.** The [archive reader](../launcher/backend/Archive.hpp) and [importer](../launcher/backend/Import.hpp) enumerate entries and check names, sizes, and disc membership. The [image layout code](../launcher/backend/DiscLayout.hpp) assigns directories and sectors. Single-volume ZIP and ZIP64 archives can use stored or Deflate entries. Encrypted archives, split archives, and linked files are unsupported.
2. **Stream data into place.** A second pass writes each block at its planned offset in one of two temporary images. This avoids a complete extracted copy. The importer compares each entry with the plan and stops on missing data, length changes, or duplicate writes. Verification starts at 85% progress.
3. **Install the pair together.** The importer flushes each image to disk, reads it back in full, and checks its SHA-256 digest. Once the directory checks also pass, `renameatx_np` with `RENAME_EXCL` moves the entire staging directory to `Game Files`. A failure on either disc prevents installation of the pair. The launcher preserves any existing destination and cleans up its temporary output on ordinary cancellation or error.
4. **Reuse existing images.** [Preflight](../launcher/backend/GameFiles.hpp) checks file types and sizes, GDFX directories, three XEX digests, and key resource lengths. It skips a fresh full-image hash on each launch. Corruption in unchecked regions can escape detection. Selecting the original ZIP again with an existing destination prompts you to use the imported files or inspect the existing directory.

### How long did one full import take?

The local full app read an original 10,508,717,658-byte ZIP from external storage into an isolated, empty user profile. Each row measures a single command.

| Operation | Elapsed | What was verified |
| --- | ---: | --- |
| First setup from ZIP | 43.67 s | Both images written and verified, empty save directory created |
| Read-only preflight | 0.25 s | Local files and runtime passed their checks |
| Prepare a launch plan | 0.17 s | Image directory, host, and arguments matched |
| Repeat setup without resupplying the ZIP | 0.16 s | Both images retained their file IDs, sizes, and modification times |

The game did not run in this test. The 0.16 s measures reuse. The 43.67 s includes writing and reading back both images. Storage, compression, and cache state can change the timing. An empty profile tests first use on this particular Mac.

## Process lifecycle

### How 1.1 keeps the launcher responsive

An earlier build used `execve` to replace the launcher process with the game. Once the game was displaying frames, macOS could return `-600 / procNotFound` when trying to reach the former AppKit window. That error alone could not establish a crash.

Starting with build 110.0.2, the [launcher](../launcher/Main.mm) keeps its event loop running. The [process manager](../launcher/backend/Bridge.hpp) calls `posix_spawn` to start the game in a separate `run` working directory.

- **Before launch**, [runtime validation](../launcher/backend/Runtime.hpp) checks that the host is executable and verifies names, readability, sizes, and digests for the host and 17 dynamic libraries. The full build also checks arm64 support, signatures, the icon, and bundled notices. Selected game files supply data. The executable always comes from the app.
- **During play**, the launcher hides its settings window. The child inherits standard streams and the [exclusive session lock](../launcher/backend/Session.hpp) to prevent a second instance from writing to the same saves. Reopening the app attempts to bring the running game forward. Internal render scales have separate caches and logs but share progress and one lock.
- **At shutdown**, the launcher waits for the child in the background and exits after a normal game exit. If process creation fails, it attempts to roll back log rotation. An abnormal exit returns to the settings window with an error. Saves belong to the current macOS account. Older saves still require separate migration.

One actual launch on 110.0.2 did not reproduce the system error. The log recorded about 5,647 frames. After a Quit request through Activity Monitor, both processes ended, the lock was released, and reopening showed **Ready**. The test tool could not inspect the separate game window, so the log cannot confirm arrival at the main menu. GPU command packet and memory page recovery warnings remained near exit. Checks on 110.0.3 covered signing, the launch plan, preflight, and the launcher home screen without another game run.

## Runtime architecture

The early prototype reached a playable scene from the title screen, saved progress, and resumed after a restart. Later work concentrated on delivering correct frames on time and managing files locally. Four layers contribute to a full session.

| Layer | Responsibility |
| --- | --- |
| Game host | An early build used ReXGlue to statically translate the selected PowerPC main module into C++, then compiled 458 C++ translation units for ARM64. Different game revisions change assumptions about code and data. |
| System and input | ReXGlue supplies guest threads, memory, files, audio, and other services. SDL 3 connects windows and devices. Xbox 360 platform behavior still matters. |
| Graphics | The XeniOS-derived Metal backend handles Xenos commands, registers, textures, and shader microcode. Shader translation and combinations of draw state can still trigger pipeline creation at runtime. |
| Presentation and settings | MetalFX handles spatial upscaling. The AppKit launcher passes display, frame rate, input, and storage choices to the existing runtime based on hardware and saved preferences. |

**Import never compiles the game.** This repository’s [build script](../scripts/build.sh) compiles the launcher. The [runtime bundler](../scripts/RuntimeKit.mm) reuses matching local components. With just the source and game files, you can inspect the UI and run the offline tests. Playing still requires the host and driver.

## Image quality and frame rate

### What does 1440p measure?

The usual 1× path is **1152×648 main scene → 1280×720 composite → MetalFX spatial upscaling → 2560×1440 active image**. In one fullscreen measurement on the reference Mac, the drawable was 2560×1607 with 83 and 84 pixels of padding above and below the image. Upscaling cannot recover geometry or texture detail missing from the original scene.

- The [hardware policy](../launcher/models/Policy.hpp) and [display probe](../launcher/models/Probe.hpp) require a built-in primary display with a native width of exactly 2560 and a height of at least 1440, plus Metal and MetalFX support. The scaled desktop dimensions in System Settings do not establish eligibility. If the conditions fail, built-in 1440p falls back to 1080p.
- The [effective settings](../launcher/backend/Options.hpp) use fullscreen, 1×, and MetalFX for this mode while preserving choices for other modes. The 30 FPS setting follows the game’s own cadence. The 35, 40, 45, and 50 settings apply a limiter to the 60 FPS path. Selecting 60 changes the target. Workload still determines delivery.
- In short capped 30 FPS tests on 0.33, final presentation commands averaged 0.089 ms at the original 720p and 1.097 ms at 1080p with MetalFX. Both shared most scene, compositing, texture, and synchronization work. The 1.008 ms difference includes other output processing. It cannot predict the cost at 1440p or the frame rate without a cap.

### What the average hides

A 60 Hz display refreshes every 16.67 ms. At 30 FPS, each new frame can stay on screen for exactly two refreshes. A 35 FPS stream needs a mix of intervals. Two warm street samples on 0.14 used the same 1080p MetalFX configuration.

| Cap | Sample | Average FPS | 1% low | 99th percentile interval |
| --- | ---: | ---: | ---: | ---: |
| 30 | 76.0 s | 29.98 | 27.60 | 33.3 ms |
| 35 | 64.2 s | 35.00 | 20.00 | 50.0 ms |

The 35 FPS run reached its target and still had more noticeable slow frames. To measure cadence, look at **the first actual presentation of each distinct game submission**. CPU submission, GPU completion, and display happen at different times. Redisplaying an old frame lengthens the wait. Later analyses calculate 1% low as `1000 ÷ mean of the slowest 1% of intervals in milliseconds`. Gaps in presentation feedback are flagged or excluded from adjacent-interval calculations.

RC2 used recent presentation times to predict the next refresh under stable 60 Hz, VSync, 1440p MetalFX, and 30 FPS conditions. It requested presentation 8.5 ms ahead of the predicted refresh and fell back on gaps, redraws, or unstable pacing. Two ten-minute samples on similar routes showed 11 and then zero pairs of roughly 50 ms followed by 16.67 ms. Yet the timing branch did not engage from second 5 through second 600 of the second sample. The two runs cannot isolate the effect of that change.

### Why frame interpolation was dropped

The first offscreen MetalFX interpolation test supplied synthetic depth, motion vectors, and camera data. All 24 pairs at 1440p exceeded the 16.67 ms refresh budget, with a median of 18.49 ms. The game presenter also lacked a matching set of scene inputs for every frame.

A separate VideoToolbox experiment reached gameplay at 720p. Over 138.32 s with a 30 FPS cap, the game produced 29.82 real FPS. Counting generated frames actually displayed between consecutive real frames brought the total to 43.34 FPS. The presenter failed to acquire an extra display buffer 2,097 times. Interpolation also stopped partway through a separate 35 FPS test. The experimental launch options were removed. The current MetalFX path performs spatial upscaling.

## Textures and black flashes

### Measuring the whole frame after reducing copies in 0.24–0.33

Compressed textures often contain progressively smaller images called mip levels. Version 0.24 considered reuse only for eligible BC1 / BC3 levels beyond the base level, at most 32×32 pixels. It checked that the previous upload had completed and compared the relevant blocks. For verification, the driver sampled one in every 127 matching candidates and ran the original upload for a before-and-after comparison. All 2,800 samples matched. The performance run omitted the double readback.

Across three gameplay samples on 0.30, about 37.55% of 38,193,702 effective draws entered the texture request path. Those draws accounted for 96.67% of texture preparation time. Some requests only updated bindings or metadata. One GPU unpack dispatch could also serve several levels. Skipping it required checking every dependent level.

Version 0.32 counted opportunities in the game while still executing every dispatch. In the 0.33 street sample, the driver skipped 48,149 of 174,872 planned dispatches (27.53%). All 3,419 sampled levels across the run matched on readback, including 1,167 in the street sample. With readback disabled in alternating 1080p tests, isolated texture GPU time fell by 0.180 ms. After accounting for overlapping work, total GPU busy time fell by only 0.077 ms and command-thread CPU time rose by 0.170 ms. The filter stayed off by default. Dispatch counts alone would have overstated the frame-time benefit.

### 0.39 and black flashes at a steady frame rate

The driver had already prepared textures for a draw. On resuming encoding, a completion notification for earlier GPU work could trigger cleanup that cleared active slots. A later lookup then fell back to an empty texture. Version 0.39 deferred the affected cleanup until the draw had been encoded while keeping completion notifications and other reclamation active.

A stress test lowered the soft limit from 384 to 192 MiB and shortened the idle threshold from 30 to 2 seconds. Across the same exchanges 1,831–2,490, mid-draw resets fell from 11 to zero and failed lookups for valid requests fell from 90 to zero. At normal settings, about 20 minutes 26 seconds of valid gameplay included 4,073 cleanup batches, of which 1,348 were deferred. The same failure did not recur. Several lookups can occur in one frame. The lookup count cannot tell us how many frames went black. Other flashes still need frame-by-frame visual evidence.

### A black screen before the first frame in 1.0.2

In another incident, system records showed that a shader library and a pipeline archive returned from cloud storage only after a quit request. All 37 archives opened once local. The current [cache check](../launcher/backend/Bridge.hpp) detects the `SF_DATALESS` placeholder flag. If prompted, choose **Keep Downloaded** for the affected directory in Finder and retry after its contents are local.

During a separate 1.0.2 startup check, two presentation logs matched by submission ID and timestamp across 577 game frames spanning 19.25 s. The first arrived about 1.956 s after the render clock started. That clock excludes earlier setup and does not measure when the player first gains control.

## Pipeline caching

### How an 833 ms stall changed the cache strategy

Metal needs a complete set of graphics state before a draw. Even a familiar pair of vertex and fragment shaders can require a new pipeline when texture coordinates, scaling, or decoding change. During a night drive on 0.35, **833.33 ms** elapsed between new frames while the old image was redrawn 8 times. The corresponding command took 846.94 ms, including 825.93 ms across 48 synchronous pipeline calls. The nearby temperature sample was about 83.26°C. These intervals overlap and cannot be added.

Dropping old archive files in save order could discard expensive pipelines. RC4 grouped complete descriptors by vertex and fragment shaders and their modification parameters, with up to 1,000 per shard. The budgets stayed at 340 MiB on startup and 352 MiB during play.

| Same historical set | RC3 | RC4 after regrouping |
| --- | ---: | ---: |
| Archive shards | 74 | 15 |
| Total size | 340.00 MiB | 313.26 MiB |
| Strict hits among measurable descriptors | 14,151 / 14,488 | 14,488 / 14,488 |
| Remaining runtime budget | 12.01 MiB | 38.74 MiB |

Offline replay used `MTLPipelineOptionFailOnBinaryArchiveMiss` to disable fallback compilation. Another 246 descriptors without fragment shaders followed a separate path and were excluded from the denominator. All 48 expensive samples survived the rebuild. Coverage applies to the known set on the test device. A different device, system, or scene may change it.

### Why the next game run still stuttered

In the first RC4 run, a 200 ms gap occurred about 0.37 s before the engine logged scene entry. Three synchronous waits on submission 633 totaled 143.433 ms. The next submission had a separate 21.208 ms wait and a 33.33 ms presentation interval. Both shader pairs were familiar. The new pipeline keys differed in fragment texture scaling and decoding. That build recorded the complete keys just **0–7.792 microseconds** before synchronous creation. The slowest call took **96.967 milliseconds**. The trace cannot establish whether an earlier stage could have supplied those parameters.

| Sample window within that run | Valid intervals | Average FPS | 1% low | Longest gap |
| --- | ---: | ---: | ---: | ---: |
| Including transitions and exit menu, about 12 min 04 s | 21,702 | 29.980 | 27.024 | 200.00 ms |
| From scene confirmation until before the exit menu, about 11 min 40 s | 21,000 | 29.994 | 28.251 | 83.33 ms |

Reporting only the second window would miss the worst hitch. After exit, a simulated restart hit 14,507 / 14,507 measurable descriptors in strict offline replay. The new states were saved for later use. The first encounter had already incurred the cost.

RC5 looked back at the two affected shader pairs. Varying one texture slot produced 1,904 candidates and covered three of the four misses. Allowing two slots yielded 40,111 candidates to cover all four. This was an offline comparison of descriptors. The candidates were never compiled, archived, or timed, and exhaustive enumeration was not adopted.


## Menus and input

Version 0.40H kept SDL event processing on the main thread and let other threads read the published input state. That addressed one menu deadlock. RC3 then found that presentation could wait for the UI thread even when no dialog needed drawing. The presentation thread can now submit an empty overlay directly, while visible dialogs and achievement notifications retain their normal handling.

| First F7 press | RC2 original pacing | RC3 |
| --- | ---: | ---: |
| New frames displayed while waiting | 2 | 5 |
| Longest background interval | 133.33 ms | 33.33 ms |
| Keypress to visible menu | 188.75 ms | 210.15 ms |

The 20 RC3 openings covered 615 consecutive frames. All 614 intervals were about 33.33 ms. Dispatch alone took 157.51 ms on the first press. The median from keypress to visible menu was 62.68 ms for the next 19 presses. Background motion improved while first-open latency remained. Simultaneous achievements and F7, and the first opening with a physical controller, still need separate tests.

## Memory and heat

### Why an 8 GB machine can need a bigger heap despite free space

Free space scattered across a Metal heap cannot satisfy every contiguous allocation. In the RC4 memory experiment 04L, one texture needed 2.25 MiB. The heap had 80.34 MiB free, but its largest aligned block was only 2.11 MiB. The texture heap grew from 448 to 480 MiB. Total free space alone would have hidden the problem.

The branch separated some allocations and reclaimed old render targets only after they were idle and the associated GPU work had finished. Three reclamation events freed 26.125 MiB in total on 04L. The following observations overlap in time.

- Over the last five minutes, all 8,134 texture requests reused existing heaps. Metal allocations stayed at 2,376.20 MiB.
- Comparing the first and last 30 samples in that window, median process footprint still rose by 17.22 MiB.
- System memory pressure was at warning level for the last ten minutes. System-wide swap-outs increased by 101.5 MiB. The game’s individual share is unknown.

The main scene on 04L lasted about 20 minutes 42 seconds. Across 37,224 valid adjacent intervals, the average was 29.984 FPS and the 1% low was 28.44 FPS. Seven intervals exceeded 50.2 ms. The longest was 200 ms. The calculation excluded intervals across two gaps in presentation feedback. Variant 04F retained those runtime components and reduced diagnostic work before integration into 1.0. The [component fingerprints](../launcher/backend/Driver.hpp) and [launch settings](../launcher/backend/Bridge.hpp) identify the matching host, driver, and `split` memory configuration. These frame and memory measurements belong to 04L alone. Long-term memory stability remains unverified.

### Why start at 30 FPS?

The following runs on the same M2 Air each cover seconds 60 through 900 after entering the main scene. The windows have equal length. Routes, starting temperatures, and heat buildup varied.

| Historical settings | Average FPS | Mean / peak temperature | Time at the 30 FPS setting |
| --- | ---: | ---: | ---: |
| 0.40F, 1080p adaptive 35 | 34.30 | 86.04 / 97.23 °C | 12.45% |
| 0.40G, 1440p adaptive 35 | 34.03 | 87.33 / 98.19 °C | 18.80% |
| 0.40H, 1440p adaptive 35 | 33.53 | 88.31 / 99.65 °C | 28.71% |
| 1.0 RC, 1440p native 30 | 29.99 | 77.50 / 91.57 °C | Set to 30 throughout |

Moving from 30 to 35 FPS cuts the frame budget from 33.33 to 28.57 ms. At 35 FPS and above, the adaptive policy in 0.40F stepped down after 4 continuous seconds at or above 95°C. It also monitored rapid rises, warned at 97°C, and switched to 30 at 99°C or under serious system thermal pressure. These were control thresholds for that build. Temperature could still overshoot. Two older temperature traces triggered no downshifts on replay with the new policy. A subsequent live run triggered three.

On the reference Mac, start with 1×, built-in 1440p, MetalFX, VSync, and 30 FPS. When trying a higher cap, watch frame intervals and thermal changes after sustained driving. On an 8 GB M1, 1080p30 still needs testing.

## Test coverage

Run the following commands at the repository root on an Apple silicon Mac with the tools listed in the README. If an app with the same name already exists at the build destination, select a fresh output directory.

```sh
./tests/run.sh
./scripts/build.sh
```

| Check | What it covers | What still requires separate inputs or tests |
| --- | --- | --- |
| [Import tests](../tests/ImportTests.cpp) | Synthetic ZIPs, stored and Deflate entries, empty files, nested folders, truncation, and conflicting names | The 613 real files and full-image readback |
| [Session tests](../tests/SessionTests.mm) | Three launches of a stand-in process, invalid executable paths, working directory, lock inheritance and release, extra descriptor isolation, and exit status 17 | The actual game window, GPU shutdown, and system dialogs |
| [Default build](../scripts/build.sh) | Launcher, UI resources, arm64, and local ad hoc signing | Runtime components, game, Developer ID signing, and Apple notarization |
| Historical gameplay and offline replays | The listed devices, builds, caches, and measurement windows | The entire campaign and all cutscenes, other machines and displays, first use on a separate clean Mac, matched 30-minute cold and warm tests, and a two-hour route loop |

**Sources** include chapters 01–09 of the Loopwire development history through 1.0.2, the 0.39 city stress comparison, RC3 menu tests, RC4 archive regrouping and first playtest, 04L memory records, and local 1.1 import and process tests. The repository excludes the original internal reports, diagnostic logs, game files, and personal data. The tables preserve each test’s measurement window. Comparing averages from different routes cannot establish a release-to-release speedup.

[Project home](../README.en.md) · [Technology credits](../README.en.md#technology) · [简体中文](engineering.zh-CN.md)
