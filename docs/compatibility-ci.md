# Compatibility checks

The Compatibility workflow runs on every pull request, push to main and release tag. It needs no game data.

- Run `python -m unittest discover -s tests -p test_compatibility.py -v` from the repository root. It compares the two Qt language selectors and catalogs, shared menu fields, voice clip inventory, regional resource languages, Windows compiler options, Android recipes and selected shipped defaults.
- The literal scan covers local T helpers and direct Qt application translation calls. It cannot infer dynamic keys or judge translation quality. The existing omissions in tests/known_untranslated.json are a baseline. Translate new messages in all UI languages. Remove an entry when its translations land or the source is removed. Do not regenerate the baseline to make CI pass.
- Run the same discovery command with test_disc_profiles.py, test_renderer_profiles.py and test_narrator.py, then `python tools/document-optimizations.py --check`. The Windows job uses tests/build-profile-test.ps1 with a Python virtual environment in toolenv to check every profile and explicit overrides.
- The Question Studio workflow builds API 5 examples, an API 6 WASM example and Character Roster Expansion from the pinned buzz-mods checkout. It checks SDK language mappings, installs and removes the packages and executes a synthetic WASM conversion. Run `PYTHONPATH=. python tests/verify_mod_sdk.py --studio /path/to/BuzzQuestionStudio --mods /path/to/buzz-mods` with ziglang 0.14.1 installed.

Review the pinned SDK commit and the supported option sets when qualifying a new version. These tests check selected defaults and compatibility. Use real media, hardware tests and release benchmarks for claims about playability or performance.
