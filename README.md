# Buzz! Quiz World Recomp

**Play Buzz! Quiz World on Windows, Linux and Steam Deck.** Take on the quiz solo or gather friends around one screen. Buzz in with a keyboard, a gamepad or a phone on the same Wi-Fi.

[Download BuzzSetup](https://github.com/mario910/buzz-quizworld-recomp/releases/latest) · [How to play](#how-to-play) · [Buzzers and controls](#buzzers-and-controls) · [Question Studio](#question-studio)

![Three contestants at their podiums in Point Builder, with a timer, four answers with Xbox button hints, and the player scores on the right](docs/screenshots/us-point-builder.jpg)

> [!IMPORTANT]
> You need your own PS3 copy of **Buzz! Quiz World** and PS3 system software. BuzzSetup prepares a playable copy on your computer using those files. The download includes the native build prerequisites. Setup, play, and the optional texture upscaler work without Python or RPCS3.

## Add-ons

Use **Mods** in BuzzSetup or Question Studio to install trusted [.buzzmod extensions](docs/mods.md).
[Mod API 5](docs/mods.md#mod-api-5) adds Studio tools, local resource packs and native menu actions. [Character Roster Expansion](docs/mods.md#character-roster-expansion) uses [API 6](docs/mods.md#studio-webassembly-in-api-6) to convert Quiz TV and Ultimate Music Quiz characters directly from your discs.
The [API 4 mod guide](docs/mods.md#gameplay-api-4) covers Lua event registration, hooks and splitting a mod into files. Existing API 1–3 packages remain supported.

The [official catalog](https://github.com/mario910/buzz-mods/releases/latest) includes Classic Rounds, Remember Language and Skip Buzzer Instructions.
Open **Esc → Mods → GitHub / Manage mods** in the game to browse it.

## Features

- **Solo and local multiplayer.** Play on one screen without a PlayStation Network account. Friends can join with different types of controllers in the same game.
- **Phones as buzzers.** Scan a QR code to get five Buzz! buttons in your phone's browser.
- **Gamepad button hints.** Xbox and PlayStation button icons appear beside the answers and follow your button layout.
- **Display and audio settings.** Play in a window or fullscreen, change the volume, choose a 30 or 60 FPS limit or go uncapped, and render at up to 4K. AMD FSR 1 and texture packs are optional. [Display and texture guide](docs/pc-settings.md).
- **Custom quizzes.** Write your own quiz with pictures and audio and play it in **Pack Game**. [Question Studio](#question-studio).

## How to play

### What you need

- **Buzz! Quiz World for PS3**, in an ISO disc image or a folder containing `PS3_GAME`. Setup defaults to the original **EU or US 1.00** disc. For [update 1.02](docs/game-import.md#optional-game-update-102), tick **Install game update 1.02** below the disc and select your PKG or **Check disc and download 1.02**. [Supported EU discs](docs/disc-100-status.md) · [US disc](docs/us-100-status.md).
- **PS3 system software** as `PS3UPDAT.PUP`, or an existing `dev_flash` folder. BuzzSetup has a **Download PS3 firmware** button that opens the official PlayStation download page.
- **Windows 10/11 or Linux on a 64-bit PC**, including Steam Deck. You need a graphics driver with Vulkan support and a processor with AVX2 and FMA. Allow around **25 GB** for first-time setup from scratch. An ISO preparation session keeps an extracted disc copy until you remove the session.

### 1. Download and open BuzzSetup

**Windows**

1. Download **BuzzPrepare-windows-x64.zip** from the [latest release](https://github.com/mario910/buzz-quizworld-recomp/releases/latest).
2. Extract the whole ZIP to a short, writable path such as `C:\Games\BuzzPrepare`, then open **BuzzSetup.exe** inside the extracted folder.

**Linux and Steam Deck**

1. Download **BuzzSetup-x86_64.AppImage** from the [latest release](https://github.com/mario910/buzz-quizworld-recomp/releases/latest). On Steam Deck, do the first setup in **Desktop Mode**.
2. Right-click the AppImage, open **Properties → Permissions** and mark it executable. Then open it. On Linux, `chmod +x BuzzSetup-x86_64.AppImage` also works. If you prefer an unpacked copy, extract **BuzzPrepare-linux-x86_64.tar.gz** and run **BuzzSetup** inside it.

### 2. Choose your files and prepare the game

1. Under **Game disc**, choose **ISO…** for your disc image or **Folder…** for the folder containing `PS3_GAME`.
2. Under **Firmware**, choose **PUP…** for `PS3UPDAT.PUP` or **Folder…** for `dev_flash`. BuzzSetup retrieves the shared system keys when needed. Use **Browse…** to select your own key file. [Game and firmware import guide](docs/game-import.md).
3. If BuzzSetup shows missing tools, follow the buttons for your system.
   - **Windows** — On a PC without Visual Studio Installer, **Prepare game** can offer to install C++ Build Tools and the Windows SDK through WinGet, then continue preparation. You can also use **Install C++ Build Tools and Windows SDK** to install them separately. For manual setup, open **Individual components** in Visual Studio Installer. In Visual Studio 2022, select **MSVC v143 – VS 2022 C++ x64/x86 build tools (Latest)**. In Visual Studio 2026, select **MSVC v143 – VS 2022 C++ x64/x86 build tools (v14.44-17.14)**. Install or reuse one **Windows 10 or 11 SDK**, then click **Recheck tools** in BuzzSetup.
   - **Steam Deck** — Choose **Set up the build container**.
   - **Other Linux distributions** — Choose **Install Linux system tools** if offered. [Linux package and system requirements](preparation/README.md#linux-release-package).
4. Click **Prepare game** and keep BuzzSetup open while it builds your copy. When it says **Ready to play**, click **Play Buzz!**.

Use **Open game folder** in BuzzSetup to find your playable copy. New standalone packages put it in `game/` beside BuzzSetup. The build session is kept for resume and troubleshooting.

![The BuzzSetup window on Windows showing where to select the game disc, firmware and keys, and the Prepare game button](docs/screenshots/buzzsetup-windows.png)

### 3. Start a quiz

1. Use **Space** on the keyboard or **LB/RB** on a gamepad as the red buzzer to move through the opening menus. Choose a local game mode.
2. On the player screen, each person presses their red buzzer to join. The game assigns places in the order players press.
3. Load a profile or create one and pick a character, costume and buzzer sound.

![Character selection for a three-player game: two contestants are at their podiums while the third picks a superhero](docs/screenshots/us-character-select.jpg)

*Local multiplayer in the English US 1.00 build on Windows.*

Preparation is a one-time step. Next time, reopen BuzzSetup and click **Play Buzz!**. **Open game folder** takes you to the prepared copy, where you can also start **BuzzQuizWorldRecomp.exe** on Windows.

On Steam Deck, use **Add to Steam** in BuzzSetup, then find the game under **Non-Steam** in Game Mode. If you add the AppImage to Steam yourself, put `--play` in its launch options. The tar package includes `Play-Buzz.sh` for direct launch.

### Pick a subject and score points

In **Standard game**, contestants pick the subjects and Buzz picks the rounds. Use the colored buttons to choose from the subjects on screen.

![Three contestants choosing the next subject from four options, with a gamepad button displayed beside each option](docs/screenshots/us-category-select.jpg)

In **Point Builder**, answer before the timer runs out. The game reveals the correct answer and updates each player's score beside their portrait.

![Point Builder reveals the correct answer and awards points on the three-player scoreboard](docs/screenshots/us-point-builder-scores.jpg)

## Buzzers and controls

| Button | Xbox | PlayStation | First keyboard set |
| --- | --- | --- | --- |
| Red buzzer / confirm | LB or RB | L1 or R1 | Space |
| Blue | Y | Triangle | 1 |
| Orange | X | Square | 2 |
| Green | B | Circle | 3 |
| Yellow | A | Cross | 4 |

More keyboard sets are available. Their red buzzers are **Q**, **A** and **Z**, with the next four keys on each row answering blue, orange, green and yellow. Change the bindings under **Controls → Keyboard and pad bindings**. Windows supports Xbox-compatible controllers, DualShock 4 and DualSense. Original USB Buzz! receivers have experimental support on Windows, Linux, macOS and Android. Physical hardware testing is still needed. [Input guide](docs/input-and-offline.md) · [Original Buzz! receivers](docs/physical-buzzers.md).

### Change settings mid-game

Press **Esc** or **Start / Options** to pause the game and open PC settings. Use the D-pad to switch tabs or change options. **General** has volume, the frame limit and the performance overlay; **Display** has window size, internal resolution and upscaling. Choose **Save settings** to keep your changes.

![The in-game PC settings menu paused on the Display tab, showing display mode, window size, internal resolution and upscaling options](docs/screenshots/us-pc-display-settings.jpg)

### Play online with RPCN (experimental)

Start the desktop game from **BuzzSetup → Play Buzz!** and choose **Play online**
to sign in or create an RPCN account. Press **F8** to manage friends, invite a
player or join a private game. See the [RPCN guide](docs/rpcn.md) for matching
custom packs, RPCS3 compatibility and known limitations.

### Read custom questions aloud

On desktop, open **Esc / Start → General → Question Narrator** and confirm the
voice download for your game language. Narration starts off each session.
See [supported questions and offline playback](docs/dynamic-narrator.md).

### Use your phone as a buzzer

1. Connect the computer and phones to the same local network. The computer can use Ethernet if it shares the phones' network.
2. In the game, open **Esc / Start → Phones**, turn on **Host phone buzzers** and scan the QR code with each phone.
3. On each phone, enter a name and tap **Get ready**. Resume the game, then tap the red buzzer once the game's player screen appears.

<img src="docs/screenshots/phone-buzzer.png" width="360" alt="Connected Phone Buzzer on a mobile browser, with a large red Buzz button and blue, orange, green, and yellow answer buttons.">

[Phone buzzer guide and connection help](docs/phone-buzzers.md).

### Easy Setup in RecompLauncher on Windows

Choose **Easy Setup** in RecompLauncher and select your Buzz! Quiz World disc
image or extracted game. For firmware, choose an extracted `dev_flash` folder
or `PS3UPDAT.PUP` from the [official Sony firmware download](https://www.playstation.com/en-us/support/hardware/ps3/system-software/).
BuzzSetup retrieves and verifies the shared PS3 system keys when the selected
files need them. You can supply your own key file to override this step.
A matching game update is optional.

Easy Setup checks the Visual Studio C++ Build Tools and Windows SDK before
reading your game inputs. On a PC without Visual Studio Installer, it can offer
to install the tools and SDK through WinGet, then continue preparation. You can
also install the tools from Visual Studio Installer using the Windows steps above.
While WinGet runs, Easy Setup shows the time spent waiting for the installer.
The confirmation lists the missing or unverified tools, any usable SDK already
installed, and free space on the installation and temporary drives. Allow about
10 GiB for these tools as a planning estimate. The installer determines the
actual download and disk usage. [Microsoft Build Tools requirements](https://learn.microsoft.com/en-us/visualstudio/releases/2022/system-requirements#microsoft-visual-studio-build-tools-2022-system-requirements)
After the build, use **Play** in RecompLauncher.

Easy Setup checks the title ID when RecompLauncher can read it. For each of the
six supported disc editions, an exact size and CRC32 match earns the verified
badge for either Redump’s encrypted image or its reference decrypted image.
Other decrypted ISOs and extracted folders still go through BuzzSetup’s import
checks. [Redump PS3 catalog](https://redump.info/datfile/ps3/serial,version)

### Trophies

Open the in-game menu with **Esc** or **Start**, then choose **Trophies** to
browse the 15 tracked trophies and see your local progress. New unlocks show
a brief popup in the lower-right corner, including in standalone play.

The desktop game can report 15 offline PS3 trophies to RecompLauncher on
Windows and Linux. It reports new unlocks earned during a RecompLauncher
session. The game also keeps its local trophy progress in `runtime/gamedata/trophies/`
on standalone installs and `recompdata/saves/trophies/` on managed installs.

To enable the launcher’s **Achievements** tab, upload the Buzz! Quiz World
Recomp trophy list under **PC recomps → Achievements**.
[Trophy list](port/recomplauncher-trophies.json) · [RecompLauncher Developer Hub](https://recompstore.com/hub)

### Change settings in RecompLauncher

After preparation, change volume, frame rate limit, display mode, window size,
internal resolution, upscaling, controller button hints or phone buzzers on the
game’s **Settings** tab in RecompLauncher while the game is closed. **Show
Advanced Options** also exposes FSR sharpening, studio effects, texture packs
and the performance overlay. RecompLauncher creates a missing settings file
when you change a setting. You can also change these options in the in-game PC
menu.

## Question Studio

Create your own question packs for **Pack Game** with Buzz! Question Studio, the editor bundled with BuzzSetup on Windows and Linux. Open it with **Question Studio** in BuzzSetup. You can write questions from scratch, import them from your own game files, and build and install a pack from the editor.

### Import questions from a game

1. Select **Import** and choose a disc image, an extracted question pack, or a supported PKG. The wizard shows the question languages it finds in that source.
2. Choose a language and review the import. Studio keeps the original categories where available. You can also assign a category to a whole section at once.
3. Use **Recover game media** to attach supported clips in bulk. Use **Play** on an individual question to check its video, music or narration. Studio can recover the selected clip on demand. **Build Pack** shows which questions are ready and lets you leave out entries that still need attention.

### Play nine additional rounds

Build a pack with compatible questions in Question Studio, install it and
select **Pack Game** in Quiz World. BuzzSetup offers **Classic Rounds**
by default. Studio installs this [official mod](docs/mods.md#classic-rounds)
automatically when installing a compatible pack if the mod is missing.
The expansion includes **Top Rank**, **Fact or
Fiction**, **Higher Lower**, **All That Apply**, **Point Stealer**,
**Globetrotter**, **Rollover**, **Virus**, **Picture Perfect**, **Tune Warp**,
**Watch It**, **Name That Tune** and **Name That Artist**.
All thirteen support **2–4** and **5–8** local players. Rebuild older mixed
packs in Question Studio, then select the pack by name. The second option
requires two buzzer receivers (set the input configuration to eight players).
You can write your own questions without owning another Buzz! game.
Classic Rounds 1.1.0 animates the Globetrotter globe, flags and skippable
flights in Lua using the [scene and audio API](docs/mods.md#scenes-and-audio-api-3).
BuzzSetup updates an installed Classic Rounds from its bundled Question Studio
when updating the game or starting it with **Play**. Disabled mods stay disabled.
Use **Esc → Mods** for settings and **GitHub / Manage mods** to install or
remove packages. See [mod installation and updates](docs/mods.md#install-and-play). Question Studio
can [import optional travel audio](docs/question-packs.md#globetrotter-travel-audio)
from your own Mega Quiz PS2 disc image.
[Authoring guide](docs/question-studio.md#classic-rounds) ·
[Question formats](docs/question-format.md)

Each round has a localized disc intro. The default build includes 338
announcements and 546 in-game reactions across 26 language variants
(about 24 MB). The host reacts to events such as a successful steal,
a growing jackpot or a solved picture. Repeated lines have a cooldown.
All variants feature the same original presenter created with ElevenLabs
Voice Design and Eleven v4. Playback follows the question language and
works offline without an API key, Python or a model download.
Rebuild older packs in Studio to record the exact language. Choose **Build
pack → Voices and media** to replace the announcements with locally generated
narration or import supported original media from a disc you own.

Install trusted `.buzzmod` add-ons through **Mods** in BuzzSetup or Question
Studio. Use **Mods** in the game's PC menu to change settings, then restart.
Mods can run Lua scripts. Keep imported game files and voice samples local.
[Mod installation and authoring](docs/mods.md)

### Game editions tested for question import

| Platform | Tested sources |
| --- | --- |
| PS2 | *The Music Quiz* (UK and Europe), *The Big Quiz* (Europe and Australia v2.00), *The Mega Quiz* (Europe, Poland and USA), *Hollywood Quiz* (Poland and Finland), *The Pop Quiz*, *The Schools Quiz* and *The Sports Quiz*. |
| PSP | *Master Quiz* (Europe and USA), *Brain of the UK*, *Brain of the World*, *Danske Genier / Norgesmester*, *Quiz World* (European UMD and European and US PSN editions), and *The Ultimate Music Quiz* (Europe and Australia). |
| PS3 | *Buzz! Quiz TV* (Europe BCES00098, USA BCUS98145, Polish Special Edition BCES00305), *Buzz! Quiz World* (European base question packs, including BCES00644), *Brain of the UK* (BCES00347), *Brain of... / Brain of the World* (BCES00364), and *The Ultimate Music Quiz* (BCES00828). |
| PS4 | *Knowledge Is Power / Wiedza to Potęga* (CUSA09557), imported directly from a supported PKG. |

Media and languages vary by edition. *Brain Bender* on PSP was also checked and contains puzzle minigames without a quiz question bank. For supported files, DLC licenses, FFmpeg setup and media limitations, see the [Question Studio guide](docs/question-studio.md).

### Generate narration offline

Choose **… → OmniVoice…** to add optional local text-to-speech. Studio installs the OmniVoice 0.2.1 package and downloads the multilingual `k2-fsa/OmniVoice` checkpoint and its Higgs Audio 2 tokenizer when you confirm setup. When building a pack, choose CPU (about 7.3 GB) or GPU (about 11.5 GB on NVIDIA) on first use. These Windows estimates include the shared model. Allow extra temporary space during setup. You can preview a voice, narrate one question, or fill missing narration for a language in one pass. When the installed game has a matching voice, Studio can select a reference recording for you.

The OmniVoice code is Apache-2.0. The downloaded model weights are licensed for noncommercial use under CC BY-NC, and the tokenizer has separate Boson and Meta terms. The weights and reference recordings stay outside the BuzzSetup release. Clone only voices you have permission to use. [OmniVoice model card](https://huggingface.co/k2-fsa/OmniVoice#license) · [Question Studio setup](docs/question-studio.md#local-voice-cloning-with-omnivoice) · [Third-party notices](THIRD_PARTY_NOTICES.md#optional-omnivoice-narration).

![Question Studio showing an illustrated multiple-choice question imported from the PS2 release of Buzz! The Mega Quiz](docs/screenshots/question-studio-preview.png)

*An imported Mega Quiz question in the player preview, with its picture and all four answers.*

## Updates, saves and help

BuzzSetup shows its own version and the installed game build. Close the game and Question Studio before updating BuzzSetup. The updated AppImage and the Windows ZIP package install the update and restart the wizard automatically. For the tar.gz package, extract the update over the existing installation and reopen BuzzSetup. The wizard automatically rebuilds an older stable game from the new package using your prepared disc and firmware. You can also choose **Update installed game** to retry or check for a newer game release. Your profiles, saves and controls are kept in the prepared game's `runtime/` folder. To make a backup, locate it with **Open game folder** and copy `runtime/` while the game is closed.

- **Preparation stopped.** In **Advanced options → Resume session**, select the existing session from `build-files/runtime/setup/sessions/` and choose the same inputs again. Enable **Show activity log** to see where setup stopped.
- **BuzzSetup rejects the disc or firmware.** Check that you selected the original EU or US 1.00 disc, the folder containing `PS3_GAME` if using a dump, and the firmware file or folder. Uncheck **Install game update 1.02** for 1.00. [Input requirements](docs/game-import.md#supported-inputs-and-checks).
- **Keyboard or gamepad does nothing.** Click the game window and check the bindings in the PC settings. On the player screen, press a buzzer button to join.
- **The phone page does not open.** Make sure the phones can reach the computer on the same network and allow the game through the firewall on your private network. [Phone connection help](docs/phone-buzzers.md).

Local play is supported. PSN and MyBuzz are unavailable. Performance varies by hardware and scene, and original Buzz! receivers and larger multiplayer sessions still need more testing. The Android APK prepares the game on ARM64 devices with Android 10 or later. [Android setup guide](android/README.md) and [current limitations](android/README.md#current-android-limitations).

If you run into a problem, include your OS, game region, BuzzSetup version and the steps to reproduce it. For setup failures, include the relevant lines from **Show activity log**. Remove personal paths before sharing. [Report an issue](https://github.com/mario910/buzz-quizworld-recomp/issues).

### Game files, saves and logs

| Installation | Game folder | Logs folder |
| --- | --- | --- |
| Standalone ZIP or Linux tarball | `game/` | `logs/` |
| Standalone Linux AppImage | `~/BuzzQuizWorld/game/` | `~/BuzzQuizWorld/logs/` |
| RecompLauncher | `recompdata/game/` | `recompdata/logs/` |

Standalone saves are in `runtime/gamedata/dev_hdd0/home/00000001/savedata/`
inside the game folder. RecompLauncher's **Saves** tab uses
`recompdata/saves/dev_hdd0/home/00000001/savedata/`, so you can restore a backup
before preparing the game.

Older standalone installations can still play from `build-files/dist/`.
Updating the installed game through BuzzSetup moves that folder to `game/` and
archives the older game and build logs in `logs/legacy-…/`. Update any custom
shortcut that pointed directly to the old executable.

On Windows, RecompLauncher can reuse the prepared game when a release only
updates tools such as Question Studio or BuzzSetup. It rebuilds from the
existing copy when the game's build inputs change.

If your older Windows copy is managed by RecompLauncher, run Easy Setup after updating.
It moves your prepared copy and settings into `recompdata/game/` and your PS3
user data into `recompdata/saves/`. If you already restored a backup to that
folder, setup keeps it active and leaves the older data under
`recompdata/game/runtime/gamedata/` for recovery.

Open **Open logs folder** in BuzzSetup or **Open Buzz logs** in RecompLauncher's
game settings. `buzz-game.log` is the latest desktop game log and
`buzz-setup.log` is the latest preparation summary. Each build writes one dated
`buzz-build-*.log` in the same folder with the full translation and compiler
output, including warnings. Older game binaries can still write `game.log` and
`game-error.log` in their `runtime/` folder until you update the installed game.

In RecompLauncher, choose **Report a Problem**, select Buzz! Quiz World Recomp,
and include the log when offered. For a compilation failure, attach the newest
`buzz-build-*.log` to your issue. If setup stopped before the build could start,
attach `buzz-setup.log`.

## For developers

The project uses [PS3Recomp](https://github.com/sp00nznet/ps3recomp) and pins the [Buzz SDK fork](https://github.com/mario910/ps3recomp). [Build from source](docs/development.md#build-from-source) · [Command-line preparation](docs/game-import.md) · [Documentation](docs/README.md) · [Release notes](docs/releases/README.md) · [Contributing](CONTRIBUTING.md).

## Credits

### Community contributors

- [@rodrigolinhas](https://github.com/rodrigolinhas) tracked down multiplayer slot loss and [improved controller assignment and phone reconnection](https://github.com/mario910/buzz-quizworld-recomp/pull/67).
- [@eftsev](https://github.com/eftsev) created [BuzzQWMods](https://github.com/eftsev/BuzzQWMods), including RoundFix, Multiple Categories + No Repeats and Big Packs, and [tested wired and wireless Buzz! controllers](https://github.com/mario910/buzz-quizworld-recomp/issues/23).

### Testing and feedback

- [@edremix](https://github.com/edremix) reported installation issues, crashes and [a game freeze with imported questions](https://github.com/mario910/buzz-quizworld-recomp/issues/52).
- [@erich1997](https://github.com/erich1997) reported [missing Hungarian audio when importing Knowledge Is Power questions](https://github.com/mario910/buzz-quizworld-recomp/issues/15).
- [@FireGate13](https://github.com/FireGate13) raised questions about [Greek edition compatibility](https://github.com/mario910/buzz-quizworld-recomp/issues/3) and [disk space needed for setup](https://github.com/mario910/buzz-quizworld-recomp/issues/25).
- [@jkrucken](https://github.com/jkrucken) tested Question Studio and [explained where the pack-building workflow became harder to use](https://github.com/mario910/buzz-quizworld-recomp/issues/60).

### Open-source projects and third-party acknowledgements

Thanks to Ned Heller / sp00nznet and the PS3Recomp contributors, and to the FFmpeg, PPSSPP, stb and zlib authors. Optional narration uses OmniVoice by Han Zhu and the k2-fsa contributors. [OmniVoice paper](https://arxiv.org/abs/2604.00688).

Built with Higgs Materials licensed from Boson AI USA, Inc., Copyright Boson AI USA, Inc., All Rights Reserved and Meta Llama 3 licensed under the Meta Llama 3 Community License, Copyright Meta Platforms, Inc., All Rights Reserved. Built with Meta Llama 3. [Tokenizer license](https://huggingface.co/k2-fsa/OmniVoice/blob/3fc979d1cd72492cd679c5ac2611e0d7ac047ba1/audio_tokenizer/LICENSE) · [Meta Llama 3 license](https://www.llama.com/llama3/license/).

Buzz! and PlayStation are trademarks of their respective owners. This is an unofficial project independent of Sony and Relentless Software. The repository's [MIT license](LICENSE) covers its source code. The [synthetic announcement bank](THIRD_PARTY_NOTICES.md#synthetic-round-announcements) has a separate CC BY-NC 4.0 license to the extent the contributors hold rights in it. Credit the contributors, identify changes and use the audio only for noncommercial purposes. To build without the bank, configure Question Studio with `-DBUZZ_ROUND_VOICES=OFF` and omit `mods/classic-rounds/rounds.adpcm` from source bundles. Your locally built game contains material under separate licenses. [Third-party notices](THIRD_PARTY_NOTICES.md).
