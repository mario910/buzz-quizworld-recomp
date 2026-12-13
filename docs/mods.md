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
BuzzQuestionStudio --mods disable --runtime runtime --id buzz.quiz-tv
BuzzQuestionStudio --mods enable --runtime runtime --id buzz.quiz-tv
BuzzQuestionStudio --mods install --runtime runtime --file export/mods/buzz.quiz-tv.pl.buzzmod
BuzzQuestionStudio --mods uninstall --runtime runtime --id buzz.quiz-tv
```

For command-line builds add --split-mods to --build. Without this option,
existing build scripts keep producing self-contained files unless --addons is
specified. The following extensions are generated locally for the rounds
present in the project.

| ID | Rounds | Input |
| --- | --- | --- |
| buzz.quiz-tv | AllThatApply, PointStealer | --quiztv with the user's disc image or extracted game. PointStealer requires two game scripts or an installed matching mod. --quiztv-round-media adds local recordings, video and music. |
| buzz.classic-rounds | TopRank, FactOrFiction, HigherLower | Project source references for the local legacy games. |

Choose a system voice for the question language to synthesize short
introductions locally (Windows SAPI or Linux eSpeak NG). For example,
--intro-voice pl on Linux uses Polish eSpeak NG. This option needs FFmpeg
and the video template. It skips source round media and cannot be combined
with --quiztv-round-media. Polish and English include a short greeting.
Other languages speak the localized title. This doesn't reproduce an actor's
voice, generate reactions or replace scripts or question assets.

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
Use a unique type and numeric ID from 25 through 255. For example, a
registration using the host game's existing scoring convention looks like this.

```lua
AddRoundType(25, 'Bonus', 'RoundNamePointBuilder', 17, 'BuzzMod_Bonus',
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
The built-in extensions also use a context marker for pack-specific theme
and answer tables. Those tables and Fact or Fiction question explanations
stay in the question pack. Mod IDs and round type names must be unique
within the resolved set. File collisions fail installation.
