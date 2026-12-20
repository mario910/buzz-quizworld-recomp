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
A disabled or missing dependency deactivates dependent mods. Launch with the
environment variable BUZZ_NO_MODS=1 to skip mod activation and menu hooks.
Uninstall removes the installed archives and menu hook for the selected ID
and keeps user settings.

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
