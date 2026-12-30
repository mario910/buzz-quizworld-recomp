# Buzz mods

## Install and play

Start **Mods** in BuzzSetup, or choose **… → Mods** in Question Studio.
Both open the same manager. Choose the prepared game's runtime folder.
Install a trusted .buzzmod file or a folder containing manifest.json. Install
dependencies first. Lua runs inside the game and has access to its script
bindings. There is no separate sandbox for mod code.

The desktop **Mods** tab opens the same manager for local files and GitHub.
Paste a public GitHub repository URL or owner/repository and select **Check GitHub
release**. BuzzSetup and the in-game GitHub button start a check when opening the
manager. [mario910/buzz-mods](https://github.com/mario910/buzz-mods) and
[eftsev/BuzzQWMods](https://github.com/eftsev/BuzzQWMods) are preset choices.
The same discovery rules apply to every repository, in order.

1. Publish a schema 1 `catalog.json` in the latest stable release alongside the
   packages. The tag must match the release. Studio verifies the size, SHA-256,
   mod ID, version and declared API against the package. A broken catalog stops
   discovery instead of silently bypassing its checks.
2. Without a catalog, Studio lists standalone `.buzzmod` release assets and
   checks the size and GitHub digest when available.
3. Without a stable release or package assets, Studio searches the default
   branch recursively for regular `.buzzmod` files in any folder or at the root.
   Downloads must match the listed size and Git blob ID. Refresh after changes.

Studio checks the embedded `manifest.json` with the installer’s package validator
without running mod scripts. Unsupported APIs and packages requiring an external
`configure` step are excluded regardless of file name or folder. For Character
Roster Expansion, choose the package with the built-in Studio converter.

A listing supports up to 256 packages of up to 256 MiB each. Studio previews
up to 24 packages within 32 MiB and caches verified downloads for that listing.
Other packages, including catalog entries over 2 MiB, may appear before validation.
Studio checks them when you download them, before asking for install confirmation.

Review the publisher, ID, version and destination before installing. Checksums
come from the same publisher and do not establish trust. You can also [download individual packages](https://github.com/mario910/buzz-mods/releases/latest)
and install them offline. Remember Language and Skip Buzzer Instructions are optional.
Classic Rounds remains available from the bundled installer without network access.

The game reads the installed catalog on startup. Open **Mods** in the PC
menu to change enabled mods and their options. Restart after changes.
Activation and menu settings apply to every language variant of an ID.
A disabled or missing dependency deactivates dependent mods and hides dependent packs. Launch with the
environment variable BUZZ_NO_MODS=1 to skip mod activation and menu hooks.
Uninstall removes the installed archives and menu hook for the selected ID
and keeps user settings and question packs.

## Export and migrate

Build in Question Studio with separate mod export enabled (the GUI default).
Select the local source in advanced settings when needed. The output is a
PACKnnnn folder plus a sibling mods folder. Ordinary packs still work alone.
Use **Split old pack** to migrate a mixed Studio EDAT into an empty folder.
Install the resulting EDAT with the trusted mods option or install its mods
first. Keep original files for backup. A modular EDAT requires Studio
installation before play. For a pack whose content language differs from its
three-letter template slot, pass the content language on the command line.

```sh
BuzzQuestionStudio --mods split --file old/PACK0150/POLPACK0150.edat --language pl --out export
BuzzQuestionStudio --install-pack export/PACK0150/POLPACK0150.edat --runtime runtime --with-mods
BuzzQuestionStudio --mods list --runtime runtime
BuzzQuestionStudio --mods disable --runtime runtime --id buzz.quiz-tv.media
BuzzQuestionStudio --mods enable --runtime runtime --id buzz.quiz-tv.media
BuzzQuestionStudio --mods install --runtime runtime --file export/mods/buzz.quiz-tv.media.pl.buzzmod
BuzzQuestionStudio --mods uninstall --runtime runtime --id buzz.quiz-tv.media
```

## Classic Rounds

**Classic Rounds** (`buzz.classic-expansion`) is one optional API 4 mod.
It supplies AllThatApply, PointStealer, TopRank, FactOrFiction, HigherLower,
Globetrotter, Rollover, Virus, PicturePerfect, TuneWarp, WatchIt, NameThatTune
and NameThatArtist. Version 1.4.0 contains the round logic,
thirteen BC1 disc faces, globe geometry, flags, place names and optional voice bank.
Version 1.1.0 draws the globe, routes, plane and markers from Lua and ships
its own sound effects. The host provides input, native UI, texture upload,
scene primitives and audio mixing. BuzzSetup upgrades Classic Rounds when you update the game or use Play.
The offline command is `BuzzQuestionStudio --mods update-official --runtime runtime`.
It preserves disabled flags and menu options, skips newer versions and leaves
uninstalled mods alone. Question packs carry localized titles, data,
plan registration and small launchers. No other game is required.

BuzzSetup offers to install the expansion on first preparation. Studio can
install or update it from **Mods** without downloading anything. Installing a
pack using these rounds also installs a missing copy from Studio itself.
Updates preserve settings and disabled state. Enable a disabled copy before
installing a dependent pack. Restart the game after changes. Disabling the
mod hides **the whole dependent pack**. Rebuild older packs to add this guard.
The legacy single-argument launcher still works with the mod installed.

```sh
BuzzQuestionStudio --mods classic --runtime runtime
BuzzQuestionStudio --mods export-classic --file ClassicRounds.buzzmod
BuzzQuestionStudio --mods disable --runtime runtime --id buzz.classic-expansion
BuzzQuestionStudio --mods enable --runtime runtime --id buzz.classic-expansion
```

### Round libraries (API 3)

A global `roundLibrary` publishes a Lua entry of up to 256 KiB. For example,

```json
{"apiVersion":3,"id":"example.library","name":"Bonus logic","version":"1.0.0",
 "language":"all","type":"roundLibrary","entry":"scripts/bonus.lua","provides":["Bonus"]}
```

Declare the library ID in the round package's `requires` list. Call
`IncludeScript('@buzz-port/rounds','example.library')` in its launcher,
then call the function defined by the entry. Only the requested, active library
runs, in the calling guest Lua environment, each time the launcher calls it.
`provides` describes the methods available to pack authors. It does not
register ticket layouts. Use the registration example below for new types.
The Classic Rounds provider reserves its own ID and resource formats.
See [the manifest](../mods/classic-rounds/manifest.json) and
[Lua entry](../mods/classic-rounds/rounds.lua).

### Scenes and audio (API 3)

A round library can draw without an asset file. Call this from the guest Lua
update loop, then call `scene('hide')` when leaving the scene.

```lua
local function scene(op, ...)
  return IncludeScript('@buzz-port/scene', 'example.library', op, ...)
end
if scene('begin') then
  scene('circle', 0, 0, 60, 0x2266cc, 255, 0)
  scene('line', -60, 0, 60, 0, 0xffffff, 255, 3)
  scene('show')
end
```

Check the return from `begin` so gameplay continues without overlay support.
Each `show` publishes up to 512 commands together. The frame expires after
two seconds without a refresh. Coordinates are relative to the centre of a
1280 × 720 canvas, with Y increasing downwards. Use RGB integers and alpha
from 0 to 255.

| Operation | Arguments |
| --- | --- |
| circle | x, y, radius, RGB, alpha, stroke width (0 fills) |
| line | x1, y1, x2, y2, RGB, alpha, width |
| triangle | x1, y1, x2, y2, x3, y3, RGB, alpha |
| shade | y, fade height, RGB, alpha |
| sprite | group, x, y, scale |
| tint | face group, RGB, before drawing the mesh |
| mesh | x, y, scale, then four XYZ vectors (right, up, front, light) and light intensity |
| anchor | name, returns index and XYZ (index 0 for unknown names) |

List optional files in the manifest, e.g. `"resources":["scene.txt","effects.bin"]`.
The UTF-8 scene file (8 MiB maximum) uses one record per line. Define vertices
with `v x y z`, faces with `f i j k group RRGGBB` (zero-based indices),
segments with `l x1 y1 z1 x2 y2 z2 RRGGBB alpha` and sprite rectangles with
`r group x y width height RRGGBB`. Define anchors with `p index x y z key`
and aliases with `a index localized name`. One mesh per frame uses orthographic
projection and draws faces whose centres have positive depth.

`IncludeScript('@buzz-port/audio','example.library','effect','bell')` plays
a named clip from effects.bin. The bank starts with BGT1 followed by entries
with a zero-padded 32-byte name, little-endian uint32 byte count and canonical
PCM16 WAV (mono or stereo, 8–48 kHz). See the [bank generator](../tools/questions/build_round_sounds.py).
The music and speech channels use travel.bin from an optional audio provider.
Pass the scene library ID after a music name to resolve an alias to an anchor
key. Use `speaking` to check speech playback and `stop` to fade the channels.

Studio indexes `provides` for routing. Optional `packFiles` entries are lower-case
pack filenames ending in .clu, .rsf or .sdi. The legacy launcher uses
`presentation.discs` for the atlas and intro order followed by
`presentation.reactions` for voice cues. Only Classic Rounds may set
`presentation.legacyDefault`.

### Optional recordings

An older mixed Studio EDAT can be converted with --mods split.
For previously split packs, rebuild from the project or migrate the original
unsplit EDAT. Keep original game recordings local.

For CLI builds, --split-mods lets the pack use separately installed
presentations. In Studio this is enabled by default. To export recordings,
select the relevant option in Advanced settings or pass the flags below.
The source EDAT always uses Quiz World music and disc animations if the
optional mod is missing or disabled. The native bumpers play the expansion’s
synthetic announcements in the question language unless Studio or the port was built
with -DBUZZ_ROUND_VOICES=OFF. A movie with custom audio takes precedence.

| ID | CLI option | Local source |
| --- | --- | --- |
| buzz.quiz-tv.media | --quiztv-round-media --quiztv PATH | Quiz TV ISO or extracted disc, matching language PAK |
| buzz.classic-rounds.media | --classic-round-media | Legacy game references in the project |

Use --intro-voice omnivoice for locally generated round introductions.
Studio selects a Quiz World question and matching transcript in the requested
language from PACK0100, its sibling packs or the selected runtime, then falls back to the saved
language profile. It sends a batch to the local OmniVoice worker. This needs
FFmpeg, a video template and an installed model. The first setup can require
a large download. The generated introductions travel in the question pack.
This option and original round media export are mutually exclusive.
System voices remain available for the separate question narration editor.

Bundled installation retains an existing implementation of a round. Use
**Install .buzzmod** explicitly to update it, including to switch narrator.
Studio remembers the source EDAT and deployed digest under runtime/mods/packs.
Each deployed pack includes a native copy of the selected mod files, so
allow disk space for both the installed mod and the game copy. Direct
updates refresh matching managed packs. A changed or removed game copy
is skipped. Rebuild a project when changing its round list.

## Command line

```sh
BuzzQuestionStudio --mods install --runtime runtime --file example.menu.buzzmod
BuzzQuestionStudio --mods list --runtime runtime
BuzzQuestionStudio --mods disable --runtime runtime --id example.menu
BuzzQuestionStudio --mods enable --runtime runtime --id example.menu
BuzzQuestionStudio --mods uninstall --runtime runtime --id example.menu
```

This manager loads menu extensions. The archive can carry additional round
files for the separate question pack builder. Installing the archive alone
does not register new question types or change the game's disc archives.

## Create a menu extension (API 1)

Use a folder or an unencrypted ZIP with **Store** compression and the suffix
.buzzmod. Place the manifest at the archive root. This complete menu-only
example defines a switch and requires no pack.

```json
{
  "apiVersion": 1,
  "id": "example.menu",
  "name": "Example settings",
  "version": "1.0.0",
  "language": "all",
  "requires": [],
  "menu": [{"id": "tips", "label": "Show tips", "default": true}]
}
```

Optional menu.lua runs after Menu_Callbacks in dependency order. Use
`IncludeScript('@buzz-port/mod','example.menu','tips')` to read the switch.
Keep hooks idempotent. Inspect game-error.log for the Lua status of the hook.
Use a lowercase ASCII ID, a three-part numeric version and a canonical
language code or all. Dependencies are IDs. The installer prefers an exact
language match, then all.

To add a multiplayer round using ordinary questions, add a rounds array
such as `["Bonus"]`, write rounds/Bonus/register.lua and supply the
corresponding start script under rounds/Bonus/local/SCRIPTS/buzzmod_bonus.clu.
Use a unique type and numeric ID from 29 through 255. For example, a
registration using the host game's existing scoring convention looks like this.

```lua
AddRoundType(29, 'Bonus', 'RoundNamePointBuilder', 17, 'BuzzMod_Bonus',
  'RoundPlanNonAsset', 'AnswerOrderRANDOM', 'PointsBased', 'Normal', 'Normal',
  RoundThemeTuneNames.PointBuilder, 'Music-Loop-PB', '802442208', 6, 0, 2, 0, 2, 1, 2)
```

Install the extension, then select it under advanced build options or specify
--runtime runtime --addons example.menu. Studio adds ordinary question tickets
and inserts the round before FinalCountdown. New question binary layouts
require separate importer and builder support.

The installer maps local/ to the pack language slot and Global/ to the
archive root's Global/ directory. Put shared files in common/Global/.
The installer substitutes @PACK@ in textual registration and start scripts.
The pack-specific theme and answer tables and Fact or Fiction explanations
stay in the question pack. Mod IDs and round type names must be unique
within the resolved set. File collisions fail installation.
## Gameplay API 2 (preview)

The same manager accepts API 1 add-ons and API 2 gameplay packages. Use
[Pie Fight Scoring](https://github.com/mario910/buzz-mods/tree/main/mods/pie-scoring) and
[No Answer = Wrong Answer](https://github.com/mario910/buzz-mods/tree/main/mods/no-answer) as standalone templates.
Each runs independently, including in games without a custom question pack.
The commands below assume a sibling checkout of [buzz-mods](https://github.com/mario910/buzz-mods).
Use your own stable ID for distribution. Keep the license when adapting an example.

```sh
python tools/build_buzzmod.py ../buzz-mods/mods/pie-scoring pie.buzzmod
BuzzQuestionStudio --mods install --runtime runtime --file pie.buzzmod
```

The Python helper creates a new, stored ZIP. The Studio installer validates
the manifest and publishes its scripts into the runtime catalog. No edits to
the disc or patched game archives are needed. For example, to react to timeouts:

```json
{
  "apiVersion": 2,
  "id": "example.penalty",
  "name": "Timeout penalty",
  "version": "1.0.0",
  "type": "gameplay",
  "language": "all",
  "event": "eliminator.no_answers",
  "entry": "scripts/init.lua",
  "requires": []
}
```

In `scripts/init.lua`, return one synchronous function. The local `Buzz`
object provides `id`, `apiVersion` and `setting(key)` for the manifest's
optional menu switches. A script must fit in 256 KiB including its wrapper.

```lua
return function(context)
    return context.lives > 1
end
```

| Event | Context fields | Return |
|---|---|---|
| `pie.scoring` | `players`, `contestant`, `place`, `original` (round award) | Integer points from 0 to 100000 |
| `eliminator.no_answers` | `contestant`, `lives` | Boolean indicating whether to take one life |

The port owns the game bindings. Pie Fight uses remaining lives, then reverse
elimination order with shared places for ties. Scores are validated together
before any change. Over the Edge checks for a multiplayer timeout and skips
departed, eliminated and last-life contestants. A callback error or invalid
return leaves the stock award or life count intact. Keep callbacks free of
side effects. No sandbox is provided.

Reinstall pre-update API 2 packages to get the pre-initialization conflict guard. One provider per event runs in each Lua environment. The first successful
registration in dependency order wins. Disable conflicting providers and
restart. Game scripts can be reloaded, so the port reattaches the adapters
without rerunning an entry point that registered successfully. To verify
the adapters and example rules locally, run `lua5.1 tests/gameplay_mods.lua`.

## Character and asset overlays (desktop, API 2)

Create a folder with this manifest.json and a sibling assets directory.

```json
{"apiVersion":2,"type":"assets","id":"my.roster","version":"1.0.0","name":"Local roster"}
```

Supply complete, locally prepared archives in assets/GLOBAL.PAK (models,
animations and UI), assets/GLOBALSCRIPTS.PAK (disc roster definitions), or
assets/CHRSND00.PAK through CHRSND99.PAK (two-digit voice archive numbers).
Use the packaging command above with output outside the folder and install
the resulting .buzzmod locally. Never publish game files. Maximum 512 MiB per
file and 1 GiB total. The loader mounts exact paths read-only at startup and
preserves the original disc. Restart after enabling or disabling.
BUZZ_NO_MODS=1 disables overlays.

For example, the BCES00647 update uses complete plaintext archives named
`assets/BCES00647_GLOBALSCRIPTS.SDAT`, `assets/BCES00647_POL.EDAT` or
`assets/BCES00647_POLSCRIPTS.SDAT`. The language can also be CRO, CZE,
GRC or RUS. Only the matching file under the title’s `USRDIR/Patched`
directory is overlaid. Newly added CHRSND archives appear in the virtual
disc directory. This requires a desktop build with update overlay support.

### Studio WebAssembly in API 6

Set `apiVersion` to 6 and declare `studio.entry` as in API 5. During the build callback Lua can call `local bytes = Studio.wasm("studio/convert.wasm", input)`. Keep disc access, UI, archive selection and output validation in Lua. The game loads the resulting resource pack and never executes the converter.

Studio runs a fresh WAMR interpreter instance per call. Export only memory and `buzz_run(i32 size) -> i64`. Input begins at byte 1048576. Reserve all space below that for static data and stack. Return the nonzero output offset in the high 32 bits and the byte count in the low 32 bits. Studio copies the result before discarding the instance. Use the SDK helpers `buzz::input()`, `BUZZ_RUN` and `buzz::result(pointer, length)`.

Use freestanding wasm32 without imports, start section, WASI, bulk memory, threads or SIMD. Declare maximum memory up to 64 MiB. Modules are limited to 4 MiB, inputs to 24 MiB and outputs to 32 MiB. Budget for 200 million instructions per invocation and 512 calls per build. The 120 second build deadline is checked between calls and in Lua. This is an in-process interpreter. Install tools from trusted authors.

`Studio.inflateRaw(block)` and `Studio.deflateRaw(block)` operate on a single raw DEFLATE stream during an API 6 build. Use blocks up to 65536 bytes. Store incompressible data verbatim if the compressed representation exceeds the input limit.

### Regional resources in API 6

Set `resources.target` to `quizworld` for resources tied to the prepared game. Studio exposes `Studio.game.title`, `Studio.game.updated` and `Studio.game.languages`. The table is absent for an unknown or ambiguous installation. If the required list includes GLOBALSCRIPTS.PAK, also write TITLE_GLOBALSCRIPTS.SDAT on 1.02. Use LANG.PAK and LANGSCRIPTS.PAK on 1.00 or TITLE_LANG.EDAT and TITLE_LANGSCRIPTS.SDAT on 1.02. Studio records the detected edition in the exported pack. The game checks it again before activation.

An installed API 6 provider can opt into cross-edition imports with `"retarget": true` in its `studio` object. Studio validates the original inventory, schema and archives first. It invokes the installed build callback with default inputs, `Studio.retarget = true` and the incoming files accessible through `previous`. Rebuild against `Studio.game` and reject unsupported data. Studio validates the result for the local edition before changing the active generation.

### Optional API 6 disc previews

Asset tools may return a Lua `preview(inputs)` function and set `gallery="1"` on a text field. Question Studio groups the disc inputs into a single picker and passes selected item IDs as a comma-separated string to the original build callback. Use `titles` for exact title IDs separated by pipes and `match` for an optional fallback title fragment. Inspect the selected archives before conversion. A matching title does not guarantee compatible content.

Use `Studio.item(id, available, installed, rgba, sourceLabel)` during preview, with optional local 64×64 RGBA pixels. Studio only opens paths supplied by the user. Preview runs in the worker and cannot write resources. Use `Studio.progress(label, done, total)` in build to show completed steps. Check for the function first to support older API 6 builds. See the [SDK](https://github.com/mario910/buzz-mods/tree/main/sdk) for limits and examples.

### Mod API 5

Use matching desktop builds of the game and Question Studio. Existing API 1–4 mods keep their original behaviour. The [SDK](https://github.com/mario910/buzz-mods/tree/main/sdk) includes Lua language server annotations, command-line tools and examples for menu actions, question import and local asset conversion.

A `.buzzmod` can provide a Studio tool through `studio.entry`. A Studio-only importer uses `type: studio`. For a tool that also supplies a game mod, declare `resources` with an ID, schema version and required archives. Studio builds a native form from the tool's Lua declarations. The user selects files locally. The mod and its converted data install separately.

Install the provider first, then import the generated `.buzzresources` in Mods. The first successful resource installation enables the provider automatically. Later imports preserve the current activation setting. Game activation stays blocked if the required resources are missing, incompatible or damaged. Studio can still run the tool to repair them. Installations retain old resource generations on disk. Use Undo in Studio or `--mods rollback-resources` to switch back to the previous installation. Restart the game to apply changes.

### Character Roster Expansion

Adapted from [eftsev’s Character Roster Expansion](https://github.com/eftsev/BuzzQWMods/tree/2bbb82b795f5622ee84fc0000ba779e8ac5186cd/Character%20Roster%20Expansion), MIT, copyright 2026 eftsev. All game data stays local.

1. Prepare Quiz World from your own disc. Use the original game (1.00) or a complete prepared 1.02 update for that disc. Undo any in-place roster patches. Install CharacterRoster.buzzmod and open its tool in Question Studio.
2. Choose **Add ISO**. One disc is enough. Select one or more Quiz TV or Ultimate Music Quiz ISOs, or an extracted `PS3_GAME/PARAM.SFO` with `USRDIR/GAME` beside it. Studio identifies the disc from its metadata. When both Quiz TV regions are supplied the EU input takes priority.
3. Click the portraits to select characters. Missing discs are optional. **Extend** keeps the installed order and copies unchanged characters from the current pack. **Replace** keeps only the selection. Older API 6 builds and the CLI accept comma-separated names such as `RobotSuit,General`, with an empty selection meaning all.
4. Choose **Install** to build and install locally, or **Save as** to export a portable `.buzzresources` file. Studio enables the mod on first resource installation. Subsequent imports preserve your on/off setting. Restart the game. The progress percentage counts conversion steps including costumes, speech and packaging. Existing profiles resolve added characters by ID. Removing the pack temporarily substitutes a stock character. Selecting another character or changing the profile name can replace that preference.

| Tested source | Characters | Outfits |
|---|---|---|
| Quiz TV BCES00305 | Stevie, Nerd, Pelvis, ActionGirl, Gina, Ash, Napoleon, Sakura, CaveGirl | 4 each |
| The Ultimate Music Quiz BCES00828 | RobotSuit, Razor, Vampire, Ballerina, General | 3 each |

Studio reads GLOBAL.PAK and the required CHRSND archives directly. Source eligibility depends on the files and their formats, so compatible releases with different region codes can work. Internal paths may differ in case. Editions with different skeletons, archive layouts or missing members still need testing. Studio detects the Quiz World target separately from the source discs. Supported targets are BCES00647, BCES00644, BCES00645, BCES00440, BCES00646 and BCUS98209. Use Character Roster Expansion 3.2 with a Studio and desktop game build supporting the `quizworld` resource target (after BuzzSetup v0.3.32). To move characters between regions or between versions 1.00 and 1.02, install the saved `.buzzresources` file in the destination Studio. The installed mod reads the characters and costumes from the pack, rebuilds scripts against the local game and maps the available voices to its languages. This replaces the roster with the imported selection. Use Undo to restore the previous compatible generation. No donor discs are required for this conversion. Existing 1.02 BCES00647 resources remain compatible. When the source lacks a voice bank in the target language, the converter uses another available bank.

Local conversion and installation have been checked with both versions of BCES00647, BCES00644, BCES00440 and BCUS98209. BCES00645 and BCES00646 have automated mapping tests only.

Quiz World supplies definitions and voices for Razor, Vampire, Ballerina and General. RobotSuit uses CHRSND46.PAK from Music Quiz. For each target language, the converter prefers matching recordings, then Polish, US or English variants (including INE), then the first available language in alphabetical order. This can produce foreign-language audio. The converter does not synthesize voices.

The mod builds seven Pass the Bomb body animations and six matching prop tracks per outfit from the local Quiz World disc. It uses Gran for Ballerina, Razor and Vampire, Quizman for General and Wrestler for RobotSuit. The converter adapts the arm reach to each character, keeps the transfer frames fixed and starts the catch prop 17 frames into the body movement. Regenerate existing resource packs to get the new animations. Some taunts also use another take. Quiz TV uses substitutes for some Over the Edge clips. Effects and character materials can differ from the original games.

#### Command line import

```powershell
$rt = 'D:\Buzz\recompdata\game\runtime'
$id = 'eftsev.character-roster'
$inputs = @{umq='D:\MusicQuiz.iso'; mode='Extend'} | ConvertTo-Json -Compress
BuzzQuestionStudio.exe --mods install --runtime $rt --file .\CharacterRoster.buzzmod
BuzzQuestionStudio.exe --mods build-resources --runtime $rt --id $id --inputs $inputs --file .\Cast.buzzresources
BuzzQuestionStudio.exe --mods install --runtime $rt --file .\Cast.buzzresources
```

### Combining multiple replacements

On startup the desktop game combines competing complete PAKs in temporary
storage using the corresponding local disc PAK as their common base. Build
all snapshots against the same disc revision. ZIP timestamps, compression
and entry order do not affect comparisons. The original and installed files
are left intact. No Python or offline patching step is required.

* Different files can be changed independently. Identical edits are used once.
* For UTF-8 text up to 2 MiB per file (.lua, .clu source, .txt, .csv, .ini,
  .cfg, .xml and .json), distinct lines merge automatically. A change in line
  count produces a single edit from the first to the last changed line.
  Edits to that span may require a manual compatibility package. Matching
  lines do not guarantee compatible script behavior. Test the combination.
* Different changes to one binary or compiled script, incompatible new files,
  missing original members, overlapping edits or an unavailable base archive
  block the mods supplying that archive and their dependents for this run.
  Independent archives remain active. Check Add-ons or the game log for the
  archive, owners and conflicting entry. Disable one provider and restart.
* For example, one mod changing a costume and another changing a portrait
  inside GLOBAL.PAK work together. Two different replacements of the same
  costume require a choice. For gameplay changes prefer the event API.

Mods handle roster conversion through the Studio API. Patched title data retains its normal precedence over disc
content, including scripts. Test your roster against the target game version.

## Extended rounds for 5–8 players

Install [Extended Rounds](https://github.com/mario910/buzz-mods/tree/main/mods/eight-player-rounds) on the target PC.
The [gameplay mod guide](https://github.com/mario910/buzz-mods/blob/main/docs/gameplay.md)
lists the installation order and optional scoring rules. Existing example IDs
continue to work. CI pins the scripts to a reviewed revision in port-tests.yml.
For local Lua tests, clone buzz-mods alongside this repository or point
`BUZZ_MODS_DIR` at its `mods` directory.

For eight-player Pie Fight, rebuild the runtime with the SPU push buffer fix.
The game reserves eight 768 KiB buffers instead of eight 384 KiB buffers
(3 MiB additional guest memory). This prevents heavy frames from overwriting
the return command and hanging the game. Look for `SPU push buffers: verified`
during configuration. A mod update alone cannot change an older executable.

The Studio round planner marks Pass the Bomb, Pie Fight, Point Stealer and
Eliminator with a star in the 8-player tab. These are opt-in choices. Keep
the default plan for unmodified installations. Install pie-scoring separately
for placement-based points and no-answer separately for timeout penalties.

API 2 event round.support receives a table whose round is support, pie or
eliminator. It runs after relevant round scripts load and before any scoring
or timeout adapter. Return a callback from scripts/init.lua. Repeated loads
can replace game tables, so check the current functions before wrapping.
Guard gameplay changes with AmDoing8PlayerGame(). As with the other events,
only one provider is accepted. A failed callback is isolated by pcall, but
any changes made before the error remain in the Lua environment.

## Gameplay API 4

API 4 introduced Lua registration for `gameplay`, `frontend` and `roundLibrary` packages. Upgrade
the game and Studio together. Older releases cannot install API 4 packages.
The installer still reads APIs 1–3 using their original rules, including
returned event handlers, manifest hook declarations and API 3 script patches.

To migrate a gameplay mod, keep its ID, settings, dependencies and translations.
Increment the version, set `apiVersion` to 4, remove `event`, `events` and
`hooks` from JSON and register the functions directly in Lua. For example,
the following package observes two stages of round setup.

```json
{"apiVersion":4,"type":"gameplay","language":"all","id":"example.trace",
 "version":"1.0.0","name":"Round trace","entry":"scripts/init.lua"}
```

```lua
-- scripts/init.lua
local function trace(value) Buzz.log(tostring(value)) end
Buzz.include("scripts/pie/trace.lua")
Buzz.on("round.support", function(ctx) trace(ctx.round) end)
```

```lua
-- scripts/pie/trace.lua
Buzz.hook.after("AllocatePies", function(ctx) trace(ctx.target) end)
```

Use direct calls with literal quoted names. Register once, unconditionally,
and put conditional behavior inside callbacks. Gameplay accepts `round.support`,
`pie.scoring` and `eliminator.no_answers` with the existing arguments and
return values. Hook phases and targets follow [API 3](#gameplay-api-3).
Frontend uses [its own events](#frontend-packages-api-3) and supports multiple
listeners across packages. Libraries can include files and expose functions
to their callers. Only gameplay supports hooks.

### Splitting a mod into files

Keep the entry and source files in the archive. Studio expands `Buzz.include`
at the call site during installation. A path starts at the archive root.
Use case-sensitive names with letters A–Z or a–z, digits, underscores,
hyphens, slash separators and a `.lua` suffix. Include each file only once.
Limits are 128 files including the entry, 32 levels of nesting and 256 KiB
of combined source. Leave room for the generated wrapper. All files share
the enclosing Lua scope, including local variables declared earlier. Use
`do ... end` for private helpers. A `return` exits the enclosing function.
See the [Classic Rounds entry](../mods/classic-rounds/rounds.lua) and its
[round scripts](../mods/classic-rounds/scripts/rounds). Reinstall after edits.

### Registration and conflicts

Studio indexes literal calls without executing the Lua. The installed
metadata drives the Mods panel and conflict checks. Runtime registration
must match that index before callbacks become active. Computed names,
aliases and conditional registrations are unsupported. Install only trusted
mods. The scanner is neither a sandbox nor a Lua syntax checker.

Two API 4 packages claiming the same gameplay event are both blocked.
Legacy providers take precedence over API 4 for that event. Two `replace`
hooks on the same target conflict, including `_G.` aliases. Other hooks
compose in load order. Disable one claimant, check dependencies and restart.
For the trace example above, disable Extended Rounds first because it
already provides `round.support`.

## Gameplay API 3

Use a global gameplay manifest with apiVersion 3 and an entry under scripts/.
An API 2 event is optional when declaring hooks. For example, declare
`"hooks":[{"kind":"after","target":"AllocatePies"}]` and register it once
in the entry with `Buzz.hook.after("AllocatePies", function(ctx) Buzz.log(ctx.target) end)`.
The entry must return its event callback if an event is declared. Registration
is staged until the entry succeeds. Keep factories free of side effects.

Each detected support, Pie Fight or Eliminator script load rebinds hooks
to available globals and dotted table fields in that Lua environment.
Hook paths resolving to the same table field share a dispatcher. Conflicting
replacements via dynamic aliases fall back to the original. IncludeScript
and BuzzGameplay internals are reserved. Local functions and upvalues are outside this API. Use synchronous hooks.
Execution phases are before, modifyArgs, around, replace or original,
modifyReturn, after. Observers receive ctx.target, ctx.args and (after the
call) ctx.results. Treat these as read-only. Transformers return a new array
with optional n for trailing nils. An around callback gets (ctx, proceed)
and can call proceed() once during the callback. Only wrap non-yielding
functions with around. A failed observer is skipped. A failed replacement
falls back to the original. Side effects cannot be undone. Buzz.log writes
to the rounds trace with BUZZ_TRACE_ROUNDS=1. Use trusted mods only.

## Literal source patches

An API 3 package can use type scriptPatch without a Lua entry.

```json
{
  "id":"example.timer", "name":"Longer timer", "version":"1.0.0",
  "type":"scriptPatch", "apiVersion":3,
  "patches":[{"archive":"GLOBALSCRIPTS.PAK", "target":"Global/SCRIPTS/timer.lua",
              "operation":"replace", "find":"seconds = 10", "replace":"seconds = 15",
              "expectedMatches":1}]
}
```

This illustrative member must exist on the disc. Use exact paths and UTF-8
source (up to 2 MiB) in GLOBAL.PAK or GLOBALSCRIPTS.PAK. Compiled CLU files
require function hooks instead. Patched title data retains precedence.
Operations are replace, insertBefore, insertAfter (all use the replace
field) and remove. Literal non-overlapping matches on the original must
equal expectedMatches (integer 1–1024, default 1 only when omitted). Duplicate edits coalesce. Missing,
ambiguous and overlapping changes block the archive group and dependents.
Test the syntax of your resulting sources before publishing.

### Order and diagnostics

API 3 accepts an integer priority (-10000 to 10000, default 0) and loadAfter
(an array of optional mod IDs). Use requires for mandatory dependencies.
IDs remain supported. An API 3 dependency can also specify a minimum:
`"requires":[{"id":"buzz.examples.pie-scoring","minVersion":"1.1.0"}]`.
Studio checks all three numeric version components on install. The game
checks them again at launch and disables dependents after a downgrade.
Reinstall older Double Points packages to publish this requirement.
Among ready mods the smallest priority runs first, then the original dependency traversal order. Each phase
uses this order. The first around callback is outermost. Cycles, mods
blocked by cycles and competing replacements of one target are disabled
at startup. Required dependents are disabled transitively. Mods shows
active order, declared targets, patch operations and reasons for blocks.
A declaration does not mean the current round has loaded that target.
API 2 event arbitration still uses the first successfully registered provider.

### Running the gameplay examples together

Build the [official gameplay mods](https://github.com/mario910/buzz-mods/tree/main/mods) with their build.py script. Install
pie-scoring before double-points. Install eight-player-rounds and no-answer
in either order. Restart the game. The extended rounds mod remaps throw
positions through modifyArgs on Model.SetPosition. Pie Fight Scoring exposes
BuzzPie.points, so Double Pie Fight Points can modifyReturn without claiming
a second pie.scoring event. Only the new award doubles. No Answer handles
timeouts in Eliminator. To keep the baseline scoring, disable double-points.
Earlier API 2 archives still run with their existing event contracts.
Run lua5.1 tests/hooks.lua and lua5.1 tests/gameplay_mods.lua from the root.

## Frontend packages (API 3)

Use type `frontend`, language `all` and a Lua entry under scripts/. Install
with the same Studio as the runtime. Entries run once per Lua environment.
Register synchronous handlers with `Buzz.on("frontend.boot", function() end)`.
The boot event runs before the first frontend callback in that environment.
After InitNetworkConnection, frontend.locale runs when the flag picker is
available and frontend.buzzers receives the instruction table when present.
After Menu_Callbacks, frontend.menu and frontend.settings receive Menu.
Handlers can install wrappers, but let the game call yielding functions
outside the registration handler. Make repeated notifications idempotent.

Read menu switches with Buzz.setting(key). Declare a state array of objects
with an id and optional label. Buzz.save(key,value) persists a nonempty
token (letters, digits, dot, underscore or dash, up to 60 bytes) under the
installed mod folder. It emits frontend.save with key and value for that
package after a successful script write. Buzz.matches(key,value) compares
against disk. Buzz.choice(key,value) registers an available token for this
session. Labeled keys expose a dropdown and reset in desktop Mods.
Menu edits take effect on restart. State survives updates and uninstall,
as do menu preferences. Only install trusted scripts. BUZZ_NO_MODS=1
disables all frontend extensions.

### Skip Buzzer Instructions

Package examples/mods/skip-buzzer-instructions with tools/build_buzzmod.py.
The independent switches control the connection diagram and the two-set
warning. Optional first use is tracked separately for one and two sets.
Unplugged controllers keep the native prompt. The switches depend on
connected receivers at boot, before players join.

### Remember Language

Install examples/mods/remember-language separately. On a disc with a
language picker, confirm the first language in the game. The mod stores
its data code, not the position of its flag. On Windows press Escape and
open Mods. Game language lists the current disc's codes. Select another
code to use after restarting, or select Ask on next launch to clear it.
Always ask on startup forces the original picker every time. Missing codes
fall back to the original picker. Editions without a picker keep their native
language flow. This does not change the language of installed question packs.

## Downloads and menu languages

The Windows job in [Native preparation](https://github.com/mario910/buzz-quizworld-recomp/actions/workflows/native-preparation.yml) uploads a separate **ClassicRounds** artifact for 14 days. Sign in to GitHub, choose a trusted build, unzip the artifact and install `ClassicRounds.buzzmod` in the Mods manager. For normal installations use the official release. Only install scripts from sources you trust.

The game, BuzzSetup and Question Studio share the Mods menu translations in `port/mod_strings.h`. The English regional editions share English strings. Brazilian and European Portuguese have separate translations. The launcher passes the interface language to the game. For a direct launch set `BUZZ_MOD_LANGUAGE` (for example `pl` or `pt-BR`) to override system language detection. This does not change question packs or narration. Authors can supply a `translations` object in manifest.json. Each locale maps
`name`, `description`, and the IDs of menu options and visible state selectors to
plain single-line strings of up to 120 characters. Keep IDs distinct from the two
reserved labels. Missing translations fall back to the original manifest labels.
Reinstall with an updated Studio to refresh the game's local translation index.

```json
{
  "translations": {
    "pl": {"name": "Zapamiętaj język", "description": "Użyj ostatnio wybranego języka.", "ask": "Zawsze pytaj przy uruchomieniu", "locale": "Język gry"}
  }
}
```
