# Buzz mods (API 1)

## Install and play

Start **Mods** in BuzzSetup, or choose **… → Mods** in Question Studio.
Both open the same manager. Choose the prepared game's runtime folder.
Install a trusted .buzzmod file or a folder containing manifest.json. Install
dependencies first. Lua runs inside the game and has access to its script
bindings. There is no separate sandbox for mod code.

The game reads the installed catalog on startup. Open **ADD-ONS** in the PC
menu to change enabled mods and their options. Restart after changes.
Activation and menu settings apply to every language variant of an ID.
A disabled or missing dependency hides the dependent pack. Launch with the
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

## Built-in rounds and optional recordings

AllThatApply, PointStealer, TopRank, FactOrFiction, HigherLower,
Globetrotter, Rollover, Virus and PicturePerfect ship
in the recomp. A new pack supplies question data, localized titles and a
small launcher for each applicable round. No other game or round mod is
required. An older mixed Studio EDAT can be converted with --mods split.
For previously split packs, rebuild from the project or migrate the original
unsplit EDAT. Keep original game recordings local.

For CLI builds, --split-mods lets the pack use separately installed
presentations. In Studio this is enabled by default. To export recordings,
select the relevant option in Advanced settings or pass the flags below.
The source EDAT always uses Quiz World music and disc animations if the
optional mod is missing or disabled. The native bumpers play the built-in
synthetic announcements in the question language unless the port was built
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

## Create an extension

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
