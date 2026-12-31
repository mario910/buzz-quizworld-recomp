# Buzz! Quiz World Recomp

Apply this guide to features, fixes, optimizations, reviews and releases. Keep CLAUDE.md as an import of this file.

## Plan coverage before editing

- Identify affected surfaces and their sources of truth. Trace a change from preparation through build, installation and game startup. Check existing tests and the matching code in mario910/buzz-mods when packages or APIs are involved.
- Start from the intended branch. Compare main with the latest release and outstanding hotfixes. Preserve user changes and avoid mixing worktrees, binaries or generated files from different revisions.
- Use general implementations. A reported machine, title ID, language, mod or player count is a regression case. Look for the same defect in sibling paths. Add a test for the original failure and a different supported case that would expose a hardcoded fix.

## Languages and content

- Deliver all supported languages of each affected surface in the same change. Discover them from current registries and catalogs. UI locale, disc region, question language, voice language and user-authored text are independent.
- Follow preparation/i18n/README.md (English source), studio/i18n/README.md (Polish source), studio/src/localization.cpp and studio/src/languages.cpp. Check port/mod_strings.h, the in-game UI, Android SetupActivity and mod manifests separately. Match each surface's full list, including regional variants.
- Cover visible errors, status, tooltips, options, instructions, prompts, accessibility labels, dynamic messages and plural forms. Preserve placeholders, markup, line breaks, Unicode and font coverage. Keep identifiers stable. Use fallback text for genuinely missing external content, never to hide unfinished translations.
- For localized media, include intros, icons with text, subtitles, commentary and voice selection where applicable. Keep authored questions intact. Test switching UI language independently of a pack, a long translation and a non-English non-ASCII locale. Run catalog tests and inspect layout at small resolutions.

## Game editions and compatibility

- Derive the target matrix from launcher/game_profiles.py (PROFILES and UPDATE_102_LANGUAGES). Cover original EU 1.00, original US 1.00 and updated 1.02 for every listed title ID, including Australia. Treat each supported profile as a first-class target while documenting its actual validation status.
- Check executable hashes, bindings, generated code, native adapters, regional assets and update overlays independently. A shared executable does not guarantee shared languages or archives. Preserve exact executable qualification and a tested fallback for unsupported code paths.
- Separate source recognition from destination capabilities. Prefer format, manifest, schema, available members and verified data over names, folders or region labels. Support readable releases and compatible cross-region packs. Convert against local resources when required. Reject unsafe or incompatible input with an actionable diagnostic and leave installed data intact.
- Test clean and previously prepared games, including cached 1.00 sources after an upgrade. Test supported profile mappings automatically even without the discs. Record which real discs were exercised.

## Platform parity and gameplay

- Share behavior across Windows, Linux, Steam Deck, macOS and Android by default. Keep OS, CPU, GPU and input differences in adapters. Check actual backends and build paths, including Vulkan, Metal, x86-64 and ARM64 where applicable. Provide a functional fallback and explain any remaining platform gap.
- Question Studio is desktop-only. This exception does not extend to playing content or managing mods. Design installation, activation, updates, removal and resource imports to work independently of Studio, including on Android. Check what is implemented before promising parity.
- Exercise keyboard, controller, buzzers and touch where relevant. Check focus, reconnects and buzzer LEDs separately. Test Deck Game Mode, controller navigation and compact layouts separately from a desktop Linux build.
- Reuse native Quiz World UI and mechanics for timers, scores, answers, player selection, animation and feedback. Keep mod-specific behavior in mods. Extend shared APIs for reusable capabilities.
- For rounds, check supported player counts, especially 2, 4, 5 and 8, solo where available, ties, wrong and missing answers, timeouts, media and transitions. Play through scoring and the next round. Check stale text, empty scenes, audio timing, saves and profile restoration after mod removal.

## Dependency policy

- Prefer the existing toolchain and libraries. Before adding a required tool, runtime or package, explain why existing dependencies are insufficient and assess the impact on supported platforms and clean installations.
- Python is fine for local research, profiling, experiments and one-off analysis. Do not introduce new Python requirements in the repository, including through generators, build scripts, tests, CI, packaging or shipped features. Keep existing uses, such as Question Studio TTS, confined to their current scope.
- Keep game preparation, code generation, compilation, installation and gameplay independent of Python and its packages. Use BuzzPrepare for shared native preparation and generation. When changing these paths, verify a clean build with Python unavailable and report which profiles were tested.

## Default performance and builds

- Make the normal Release build the best validated configuration for each supported profile. Enable proven optimizations in the shipped path without extra flags. Keep experiments opt-in until qualified. Respect explicit overrides, including zero, and retain safe fallback paths.
- Check compile-time options, embedded runtime defaults and launcher settings separately. Inspect port/runtime_defaults.inc, docs/runtime-defaults.md, docs/optimization-status.md, CMake, build scripts, Android Gradle profiles and module recipes. Verify direct launch, setup-generated builds and packaged binaries agree where intended.
- Benchmark comparable Release builds with the same scene, inputs, player count, resolution and hardware. Report frame times, pacing and correctness alongside FPS. Separate capture overhead, VSync and background throttling. Verify the optimization actually ran. Check fresh and reused caches.
- Update the optimization inventory when relevant and run `python tools/document-optimizations.py --check`. Use the profile and runtime-default tests under tests/ and tests/scripts/.

## Data, tests and shipping

- Preserve projects, settings, saves, profiles, installed content and manual enable/disable choices. Test upgrade, failed import, cancellation, rollback, removal and reinstall. Keep writes transactional. Use isolated copies for tests.
- Validate archives, paths, manifests, versions, dependencies, conflicts, sizes and checksums before activation. Keep discovery free of script execution. Test older supported APIs and packages. Preserve PS3/RPCS3 export without mod dependencies where conversion exists.
- Keep game data, private recordings, keys and credentials out of Git, logs and distributed artifacts. Use locally supplied assets for tests. Check redistribution rights, attribution, notices and generated package contents.
- Mirror relevant jobs in .github/workflows/. Run CTest for affected builds with `ctest --test-dir <build-dir> -C Release --output-on-failure`. Exercise actual packages and clean-machine dependencies. Update documentation, SDK examples, compatibility notes and regression coverage alongside code.
- Report tested revision, build configuration, profiles, languages, platforms and results. Distinguish mapping tests, compilation, startup, full gameplay and hardware tests. Name failures, skips and unavailable inputs. Never claim full coverage from a single successful configuration.
- For authorized merges and releases, verify CI on the exact commit and again on main after merge. Keep hotfixes in main or explicitly identify outstanding integration. Coordinate companion versions, publish the compatible runtime before dependent mods, and verify fresh Windows, Linux, macOS and signed Android artifacts, versions, checksums and public downloads. Test the public upgrade path. A tag or draft alone is not a published release.
