# Buzz! Question Studio

See [Mods and separate round exports](mods.md) for installing, creating and migrating extensions.

Native C++17 / Qt Widgets desktop editor for Windows and Linux. Version 0.3 adds
native Quiz World EDAT building and installation, using the selected content language.
It builds independently of the game, PS3 SDK and generated game code, and uses
the same Qt libraries (Core, Gui, Widgets) as BuzzSetup. It does not need Python.

## Start

Release packages (BuzzSetup) include Question Studio:

- **Windows:** in BuzzSetup select **Question Studio**, or start
  `BuzzPrepare\BuzzQuestionStudio.exe` (next to BuzzSetup, sharing its Qt DLLs).
- **Linux:** select **Question Studio** in BuzzSetup, run `./Question-Studio.sh`
  from the extracted package, or `BuzzSetup-x86_64.AppImage --studio`.

When you open Studio from BuzzSetup, it uses the prepared Quiz World copy
passed with `--game-dir`. When you open Studio directly, it checks saved paths
and looks for a prepared game in the release folder, including `game/` and
`recompdata/game/`. It also checks `RECOMPLAUNCHER_DATA/game/` when the launcher
sets that location. You can build and install before the game's first start.

## Import questions

Choose **Import** to start the three-step wizard:

1. Choose a disc image or question file. For an extracted PS3 or Knowledge Is
   Power game, choose its folder. You can also paste a path or drag the source
   into the wizard. For an extracted PS2 or PSP game, choose its `ROUND.PAK`
   or `MERGED.QDB` file.
2. Choose from the detected question languages and decide whether to add the
   questions to your current project or open them as a new project. For paid
   PS3 DLC, the wizard asks for the `.rap` license if Studio cannot find it.
3. Review the question totals, reasons questions were skipped and the original
   rounds in which repeated questions appeared. If images or clips can be
   recovered, **Recover game media** attaches them directly to their questions.
   The wizard reports what is still missing and lists unsupported standalone
   music separately. **Skip and go to the editor** leaves media recovery for later.

Studio keeps a game's source categories when importing questions. A source
section becomes a project category, with deeper levels combined into a
subcategory name to fit Quiz World's two levels. Compatible base Quiz World
categories retain their existing mapping. If the game supplies no category
name or the project reaches its category limit, Studio reports the affected
questions and keeps their source information.

Use the category assignment button in the summary to remap a source section
and its subsections to one Quiz World or custom category and subcategory.
The summary limits changes to newly added questions. The same action in the
main menu can map sections across the entire project. Each assignment is
one undoable change and keeps the original section available for later use.

Use **Open** to resume a saved Question Studio project.
New projects start in the interface language, which follows the system until
the user chooses another language. The example opens in the selected question language.

## Upscale question media

Choose **Improve media quality** in the import summary after media recovery,
next to the media in the question editor, or from the main menu. The editor
shows a low-resolution hint beside the action when applicable. You can skip
this step and build a pack with the imported media. Upscaling starts when you
choose **Process media** or confirm **Download and process**. In the panel, select
a question, the last import, or the whole project across all question
languages. You can select pictures and videos separately. By default Studio
selects media whose longer side is under 640 px. It processes shared files
once, preserves video audio, and applies the replacements as one undoable edit.

Pictures use Real-ESRGAN. Videos offer Real-ESRGAN for frame-by-frame processing
or RealBasicVSR, which uses neighboring frames to help reduce flicker. Studio
can reuse Real-ESRGAN from the game prepared by BuzzSetup or download it after
confirmation. For RealBasicVSR, Studio checks for a usable environment,
including the OmniVoice environment. If needed, Studio installs a private
copy of Python and its dependencies on Windows and Linux x64. When a supported
graphics card is detected, you can choose GPU acceleration or the smaller CPU
installation. The confirmation shows estimated download size, installed size,
and free space needed for setup. Video processing needs FFmpeg and FFprobe and
uses additional temporary disk space. Quiz World exports question videos at
640 × 368.

## Implemented

- Three-pane interface in the Buzz! game languages (Polish, English, German, French,
  Italian, Spanish, Dutch, Portuguese, Swedish, Danish, Norwegian, Finnish, Russian,
  Czech, Greek and Croatian). Switch it live under **… → Język interfejsu / Interface
  language**. On the first start Studio uses the system language and falls back to
  English. The preference is remembered independently of project data.
  Includes translated controls, validation, status messages and import errors.
- Category/text/media filters and a virtualized list.
- Create, edit, duplicate and delete questions; choose the correct answer and
  difficulty; map questions to Quiz World subjects/subcategories or to the
  project's own (see [Custom categories](#custom-categories)).
- Question preview with four coloured answers and aspect-preserving images.
- Question cards show text, image or video as the content type and indicate
  narration separately. The **With narration** filter includes any content type.
- Attach images, videos and narration files. Narration opens in the system's associated player;
  this is not yet an internal RSF/WEM player.
- Generate question audio locally as WAV, with voice selection, speed and
  pronunciation text: Windows SAPI voices on Windows, eSpeak NG on Linux.
  Generation runs off the GUI thread, writes atomically, then attaches the WAV
  as an undoable edit. Existing audio is preserved if generation fails.
- Undo/redo, unsaved-change prompts, atomic project saves and a recovery copy
  every 30 seconds while the project is modified.
- Open current buzzpack JSON, Question Studio JSON, or exported KiP JSON.
  The import dialog detects languages and lets the user choose; it preserves
  all KiP translations, including their correct-answer indices and media metadata.
  Questions without the selected source language are skipped, not imported as drafts.
- Native import of Knowledge Is Power / Wiedza to Potęga (PS4, CUSA09557) straight
  from the fake-signed `.pkg` (outer PFS decrypted with XTS-AES, compressed inner
  PFS read in place) or from an extracted folder (`Media/resources.assets`).
  Reads the `KIP_*` question tables, offers locales with translated questions,
  and imports the `QuestionImages.bytes` pictures and available `.wem`
  narration for each language version kept in the project.
  AES comes from the system (CNG on Windows, OpenSSL libcrypto on Linux).
  Sorting and linking with usable answer sets are converted to single-choice
  questions. Studio reads category names from the game's localisation tables,
  keeps the full source path, and uses its first three levels to group questions
  within Quiz World's category limit.
- Native read-only import of stored ZIP PAK / plaintext EDAT question archives
  from Quiz World and Quiz TV. Parses Huffman text, QAK records and category
  metadata; never executes imported Lua bytecode. Imported speech is cached
  locally. Still-picture questions use the frame index in the QAK record to
  import the matching frame from the pack's SDI picture sheet as a cached PNG.
  This uses the format of the pack, not a list of game IDs or languages. Use
  FFmpeg next to Studio, on PATH or selected in the Studio menu. If FFmpeg
  is missing or a sheet cannot be decoded, the questions and their original
  references are still imported with a warning. Use **Decode source media**
  on an imported movie question to read its original SDI, or use **Recover game
  media** for the whole project. Import from a decrypted PS3 ISO or question
  pack copies music automatically. On older projects, **Play** can recover just
  the selected question’s clip before opening the player. Studio stores the
  clip separately from narration and includes it as streamed music in Quiz World packs.
  Copying music works without FFmpeg. Questions whose clips could not
  be recovered report the missing music and are skipped by default at build time.
  Use **With music** to see all questions that use a music clip, including
  questions still waiting for recovery. **Play** beside music, narration or
  video opens a player in Studio. Previews of RSF and WEM use FFmpeg.
  Quiz TV questions with four text answers keep all their correct choices.
  Four-picture questions with one correct picture keep their answer order and
  picture-sheet references. Other unsupported answer sets (such as a mix of
  text and pictures) are skipped and counted in the import summary. See
  [Authoring Quiz TV question types](#authoring-quiz-tv-question-types) for
  editing, recovering missing images and playing these questions in a pack.
- PS3 sources are read in place without unpacking the whole disc or package:
  - Decrypted disc images (`.iso`) of Quiz TV, Quiz World, Brain of..., and The Ultimate Music Quiz: every
    `PS3_GAME/USRDIR/PACKnnnn/<LANG>PACKnnnn.PAK` in the chosen language is
    imported at once. An image whose files are still encrypted is reported.
  - PSN packages (`.pkg`, e.g. the Quiz TV Comedy/Horror/Sci-Fi/Video Games
    packs): the package is decrypted with the published package key and its
    NPDRM `.EDAT` packs block by block, each block hash checked. Paid DLC uses
    your own `.rap` license. Studio checks the last `.rap` you chose, then looks
    for `<content ID>.rap` next to the package, next to an installed pack or in
    `dev_hdd0/home/*/exdata`. If none matches, Studio asks you to choose one and
    remembers its location. Game updates (no `PACKnnnn` folder) are recognised
    and refused.
  - Installed DLC (`dev_hdd0/game/<title>/USRDIR/PACKnnnn/*.EDAT`) and extracted
    games: open the `.EDAT` itself, or the folder's `PARAM.SFO` to import all of
    its packs. The title comes from `PARAM.SFO`.
  The RAP conversion and NPD constants are the published ones also used by the
  runtime (`ps3recomp/libs/filesystem/edat.c`); no console- or buyer-specific key
  is included. EDATs locked with a game's own key (data in game updates) are
  not question packs and are refused.
- Native read-only import from the PS2 and PSP games, straight from a disc image
  (`.iso`, PSP `.cso`) or from the extracted files:
  - PS2 The Music Quiz, The Big Quiz, The Mega Quiz, Hollywood Quiz, The Pop
    Quiz, The Schools Quiz and The Sports Quiz. Studio reads the media links
    from the game's own round tables. It supports RSV pictures and PAL/NTSC
    video, Sports Quiz's separate image and indexed IPU archives, and VGP
    music and sound clips. Sports Quiz's question narration is available in
    its own player. Questions with four picture answers need a compatible
    replacement to build as single-choice Quiz World questions.
  - For the Polish Mega Quiz (SCES-54690), Studio applies the verified picture
    offset correction to the original `rri.dat`. Australian Big Quiz v2.00
    also has a verified correction for the picture sheet's ZIP checksum.
  - PSP Master Quiz, the regional Brain quizzes, Quiz World (UMD and PSN),
    and The Ultimate Music Quiz. Studio detects the languages present on the
    disc and attaches imported pictures and music clips. **Play** recovers the
    selected film or narration on demand. Studio combines the original PSP
    video and soundtrack in an MP4 and uses the original narration when
    building the pack if the source is still available. Brain Bender contains
    puzzle minigames and has no quiz question bank to import.
  The correct answer is stored first in these games. Studio keeps the category
  names it can read or identify from the source. Comparison and true/false
  rounds with identifiable correct
  answers are converted to the four-choice format. An ordering table that labels
  the first item can be converted to asking which item comes first. Rows without
  a usable answer key and tables left in another language are skipped.
  Select an imported question and click **Play** next to its video. Studio
  uses FFmpeg to recover that clip, attaches it as an MP4 and plays it in the
  editor. When the source clip includes its own audio, the MP4 includes it.
  The **Play** buttons for narration and music can also recover their own
  source audio on demand. When building a Quiz World pack, Studio encodes
  recovered music and sound clips as stereo RSF and stores narration separately.
  **Recover game media** tries missing images and clips in the current project.
  It reuses shared images and clips, keeps existing attachments and edits, and
  allows you to undo the recovered attachments together. Build Pack opens a
  list of questions that still need media, with an option to recover them or
  open a question to attach a replacement. The pack builder opens once recovery
  clears the list.
  The Quiz World pack builder plays the attached clip with its own audio.
  If Studio cannot find FFmpeg, **Recover game media** offers to install it
  through WinGet on Windows, APT, DNF or pacman on Linux, or Homebrew on macOS.
  Studio checks the installed executable and resumes recovery. You can also
  select an existing executable or open the [FFmpeg download page](https://ffmpeg.org/download.html).
  Linux installations use the configured repositories. Studio offers a terminal
  command when graphical authorization is unavailable and a manual executable
  on systems such as SteamOS.
  If an existing MP4 looks scrambled into blocks, remove the old video and
  its generated still in the editor, then run **Decode source media** again and
  rebuild the pack to use the corrected macroblock order. Unsupported
  media keep their original references for manual replacement. Older imports
  need to be reimported if they lack video references.
  PSP Brain Bender has puzzles only.
- Import into the current project with identity-based duplicate handling.
  Importing another language of the same Buzz question merges its translation;
  existing text/media is preserved and entirely empty drafts can be filled.
  Reimporting can supply missing original narration for a matching question
  and language whose prompt has stayed the same.
- Export JSON for the existing buzzpack CLI, moving the correct answer first.
  That export requires complete questions and valid template category mappings.
- Build aligned, stored-ZIP plaintext `.edat` packs directly in the application:
  native QAK/KAQ, Huffman text, CLU registration, NAMEDTEXT, SDI picture sheets and
  ATRAC3 speech. No Python process is invoked. Media conversion uses FFmpeg.
- Install a built or existing custom EDAT into a selected runtime, checking
  categories against installed packs and backing up an existing version before
  an atomic replacement. Build/install runs in the background and can be cancelled.

## Build and install a pack

1. Select the content language in the header, complete its questions and category
   mappings, and attach images/audio or generate WAV with **Generate speech**.
2. Click **Build pack** and enter a **Pack name**. Studio fills in the Quiz World
   template, runtime and game version when it finds your prepared game. It prefers
   a template in the question language, then English, then another available language.
   If the template is blank, choose an original file such as `ENGPACK0100.PAK`
   in `runtime/disc/PS3_GAME/USRDIR/PACK0100/` inside your Quiz World game folder.
   Use this template even when you imported questions from another game.
   The name is shown in the game and on the saved folder. **Automatic** picks the
   first free **Pack number** from 101 onward. It checks the saved packs folder
   when saving and the selected game's packs when a runtime is available. It also
   picks an available category range. Once a pack is saved or installed, the project keeps its
   number for future updates. Turn **Automatic** back on to build a separate copy,
   or choose a number manually. The template determines which language to select
   in Quiz World.
   For example, you can build Hungarian questions with `POLPACK0100.PAK` and
   select Polish in the game. Questions, answers, attached narration and custom
   category names stay in Hungarian. Built-in category names come from the template.
3. Review the preliminary counts for ready, incomplete and empty questions in
   the active language. Click **Needs fixes** to see the questions and their
   reasons. Open a question in the editor, move through the list with
   **Previous question** and **Next question**, then use **Back to build** to
   keep your settings and refresh the counts. Studio checks the template and
   decodes media during the build.
4. Choose **Save an .edat copy**, **Install in game**, or both, then click **Build**.
   To save only, leave **Install in game** unchecked. You can leave **Game runtime**
   blank. To install, check the game version and choose the folder containing
   `EBOOT.elf` and `disc/` if needed. This is usually `game/runtime/` or
   `recompdata/game/runtime/`. The completion dialog shows the copies you
   selected and any backup.
   Existing packs can also be installed using **… → Install an .edat pack…**.
   Installing over an existing pack in the same language asks you to confirm the
   replacement and keeps a backup. An existing `.edat` has its number built in.
5. Restart the game and choose the pack in the quiz-pack game mode. To start
   another project in Studio, click **New pack** in the header.

Studio saves `PACKnnnn - Pack name/LANGPACKnnnn.edat`. You can rename the exported
`.edat` file before installing it. Studio reads the language and number from
the archive. Renaming a file does not renumber the pack or change its in-game title.
The game uses
`PACKnnnn/LANGPACKnnnn.edat` inside its data folder. Only the selected language is emitted.
Studio skips incomplete questions, invalid category mappings, and questions
with missing or unreadable media. The build report lists excluded questions
and their reasons. Select an entry to open the question in the editor. Empty
translations for the selected language are counted separately. The project keeps
all questions, and a question can be included after fixing it and rebuilding.
If every question is excluded, Studio preserves the previous output.
Images retain their proportions in a 16:9 letterboxed canvas. Studio supports
up to 2,278 distinct images per pack.
An attached video takes precedence over the still image. Studio supports up to
2,048 distinct clips per pack and up to 120 seconds per clip, within the
4 GiB ZIP pack size limit. FFmpeg supplies the MPEG-1 video and stereo
48 kHz ADX audio. Studio writes a native `.sdi` movie using metadata from the
selected Quiz World `PACK0100` template. A template without a compatible movie
header reports an error rather than silently substituting a still. The
converted media are inside the installed pack; the game does not need FFmpeg.
Supported audio includes WAV/generated TTS, RSF and KiP ATRAC9 WEM; FFmpeg decodes
foreign audio and the native encoder writes ATRAC3. Successfully encoded speech
is cached by content and gain. Imported native SDI/video/music references require
conversion or a replacement image or video; they are never silently dropped.

In **Advanced settings**, select FFmpeg if it is absent from the application
directory and PATH. Change the category base if the installer reports a collision:
custom category IDs must remain disjoint and fit 500..999. Defaults for packs
101..105 use bases 500, 600, 700, 800, 900. The actual category count also has to fit.
Supported title IDs are BCES00647, BCES00644, BCES00645, BCES00440 and BCUS98209.
The installer writes only the selected language's custom pack (number >=101),
and keeps backups under `runtime/pack-backups/<title>/PACKnnnn/`. Cancelling a
replacement leaves the prior installed file intact. Builds use a document snapshot;
edits made while building belong to the next build. Building does not save the project.

## Manage installed packs

Open **… → Manage installed packs…**, or use the same button after installation.
Select the game runtime and version to see the installed custom packs by name,
pack number, and language.

The list checks pack numbers automatically when it opens or refreshes. It compares
the number in the category records and the pack registration with the filename
and folder. It flags numbers used by multiple packs in the same game language.
Select a flagged row to see the details.

- **Install an .edat pack…** adds a saved pack to the selected game.
- **Remove pack** moves the selected language's installed file into the runtime's
  `pack-backups` folder. Other language versions and saved exports stay in place.
- **Restore removed pack…** opens the backups folder. Select the removed `.edat`
  and install it again.

Restart Quiz World after changing installed packs.

## Custom categories

**… → Kategorie paczki…** (or **Własne kategorie…** next to the category picker)
creates the project's own subjects, such as "Harry Potter" or "Christmas", each
with one or more subcategories. Every category has a name per project language,
up to 40 characters. Own subjects appear after the Quiz World ones in the
question's category picker. Removing a subject leaves its questions without a
category; the change can be undone.

When building, each own subject becomes a subject of the pack with its own round
file, next to any Quiz World subjects the pack uses. Its name goes into the
pack's NAMEDTEXT under a pack-specific `CAT_PK<number>_OWN<n>` key, which the
category chooser displays. Internal names are `p<number>_OwnA`, `p<number>_OwnB`, …
Imported categories use their source name when no translation is available.
A manually created category still needs a name for the language being built.
Own and Quiz World categories share the pack's limit of 499
categories in the category base range. Own categories have not yet been checked
in the game's category chooser with players; the buzzpack JSON export refuses
them.

Use **Also in → + Category** to list a question under additional subjects
or subcategories. The editor keeps one question across translations. Each
pack copy shares its speech ID, including for questions without narration.
Rebuild older packs and update both the recomp and Classic Rounds to share
question history across local rounds, including the opening and finale.
An automatically generated Tune Warp version shares its original card’s
identity. Different questions about the same song remain separate.

The game prefers the least played cards in the current subject, round and
media pool. When all eligible cards have appeared, another pass can begin.
A new game clears the history. Native rounds keep the media type already
prepared by Quiz World. If the native picker keeps returning used cards
(for example, due to a difficulty filter), retries are bounded so play can
continue. Network and ordered online quizzes keep their original sequence.

Quiz World can return an empty prompt when a small bank runs out of native
question slots. For short native banks, Studio adds complete passes until
the EDAT has at least 64 slots, subject to the pack’s ID limits. The game
can pick each music reference separately while the references share the
same recording. The matching `.slots` file holds the original card count. Studio reads each question once on reimport.
Native PS3/RPCS3 exports do not contain this extension.

Build an `.edat` pack in Studio to keep additional categories. The legacy
buzzpack JSON export rejects questions with extra assignments. Each distinct
assignment counts toward the limit of 99,998 question entries per pack.
If an extra category is missing or belongs to another subject, the build
stops. With skipping enabled, Studio excludes the whole question and reports
the invalid assignment.

## Round plans

Open **… → Round plans…** to edit the solo, up to four players, and up to eight
players plans independently. Select a round to change its type or question
count, move it, add another round after it, or remove it. **Default** uses the
pack's usual question count for that round. Some rounds can end early under
their normal rules. Each mode needs at least one round.
**Restore defaults** resets the selected mode. Studio saves the plans in the
project and uses them when building an `.edat` pack.
The four-player **Play a pack** menu uses the game's shared pack design
instead of that embedded round list. Editing the list does not force a
particular first round in this menu.

Multiplayer plans support 11 round types for 2–4 players and 10 for 5–8
(Pass the Bomb is unavailable in the latter). Each round can prefer text,
pictures, music or video and reveal answers gradually over ten seconds.
Keep at least one type selected. Rebuild and reinstall an older pack to
include these settings. No additional launcher or mod installation is needed.
After selecting a custom pack in the game, choose **2–4** or **5–8** players.
The second option requires two connected buzzer receivers.

Studio adds the thirteen Classic Rounds modes automatically to both multiplayer
designs based on the question formats in each subject. Rebuild older mixed
packs to add the selector. With five to eight players, Point Stealer and Virus
use the coloured answer bars to select a rival. When more than four rivals
remain, choose a pair first, then select one name. A single name selects
that rival directly. Third-party round scripts stay on the four-player plan.

## Project format

Save projects as `name.buzz.json`. The root has `format: "buzz-question-studio"`,
`version`, `pack`, and `questions`. Studio reads versions 1 to 3 and writes
version 3 when a project uses regional questions or shared media.
Each question keeps its stable id, four
answers in editor order, explicit zero-based `correct_index`, and unknown source
metadata. Legacy JSON without `correct_index` defaults to answer zero.

`pack.categories` (optional) lists the custom categories as `{id, parent, names}`:
ids from 10001, `parent` 0 for a subject or the id of one of the project's
subjects, and `names` keyed by language code. Imported categories also keep a
source key and fallback name. Questions refer to them through
`subject`/`category` like Quiz World ids. `pack.titles`/`pack.descriptions`
(optional) hold per-language titles; `pack.title` is the active language's.

`pack.language` selects the currently edited language; `pack.languages` lists
the project's languages. Each question's `translations` object is keyed by
language code and stores question text, four answers, correct index, topic,
image, audio and pronunciation text. Flat fields mirror the active language for
compatibility. Original per-language metadata is retained within each variant.
Buzz identities include their QAK/game version so Quiz TV and Quiz World IDs
cannot accidentally merge. Studio 0.1 Buzz IDs are migrated using source metadata.

Click the **PL / EN / …** button in the header, or **… → Pack languages**, to
switch the edited version or add a language. Common language choices are supplied;
other language/region codes, such as `en-GB`, can be entered. Adding a new project
language creates empty drafts for authoring; importing sources skips questions
without the selected language. Neither operation substitutes another language. Switching
content language is undoable. Category mappings are shared; the pack title (and
description) is kept per language: renaming changes the edited language's title,
and a language without its own title uses the current one until renamed.
The interface language does not translate authored questions or change their data.

For a multilingual quiz, add languages such as `pl` and `en-US`, then switch
between them to enter each question and its answers. Use **Availability** in
the question editor to include a question in specific versions. For example,
choose only `pl` for a question about Wigilia. The question appears in the
editor and pack exports for the selected versions. Studio keeps any existing
translations when you change availability. **All versions** also covers
languages added later.

Attach a file and use **Shared media… → Use the current file in all versions**
to share an image, video, music clip or recording for that question. A file
attached in a specific language takes precedence over the shared file of
the same type. The portable `.buzzproject` archive includes the shared files.
Version 3 stores these settings in `included_languages` and `shared_media`.

For Buzz archives, only the selected language is read; import the archive again
with another language to merge it. Native folder codes (POL/ENG/FRE/GER/etc.) are
normalized to editor codes. Missing requested languages fail explicitly. Source
media references remain language-specific, even where previews are unavailable.
The existing buzzpack JSON export emits **only the active language** and requires
its questions to be complete; saving a Studio project preserves all languages.

A project is a **folder**: the `.buzz.json` file and the media it uses,

```
Moja paczka/
  Moja paczka.buzz.json
  media/images/<name>-<hash>.png       pictures
  media/audio/<language>/<name>-<hash>.wav|rsf|wem   speech per language
  media/video/<name>-<hash>.mp4        videos
```

Saving the project (**Zapisz projekt** / **Zapisz jako…**) copies every picture,
recording and video that still lives elsewhere into `media/` and relinks it:
files you attached from other folders, generated speech, and speech imported
from games (which starts in the application cache). Files already inside the
project folder stay where they are. The name keeps the original file name plus
the first 8 hex digits of its SHA-256, so the same file is stored once and a
second save copies nothing. The JSON holds only relative `/` paths, so the
folder opens the same on Windows and Linux. Links to files that no longer
exist are kept and reported (status bar and per-question problems).

Each question (and each language variant) has `image`, `speech` and an optional
`video`. Video is kept with the project and opened in the system player.
The pack builder uses the video and its audio if attached; a poster image
is optional.

**… → Eksportuj projekt z mediami (.buzzproject)…** writes the project and all
its media into one file (a ZIP: the `.buzz.json` at the root plus `media/`).
Opening a `.buzzproject` unpacks it into a new folder next to it (an existing
folder is never overwritten; a second copy gets a ` (2)` suffix) and continues
from there; later saves go to that folder. Archives may contain only the project
file and `media/` paths.

Recovery/cache/settings use Qt's platform-specific standard paths. No user or
machine-specific paths are compiled into the application. Imported source files
are not modified. Opening a non-Studio source requires Save As to create a project.

## Build on Windows

Install Visual Studio 2022 C++ tools, CMake 3.21+, Ninja, and Qt 6.2+ for MSVC x64
(Qt Base, Qt Multimedia and Qt Tools/Linguist). Qt 6.8.3 was tested. zlib comes from the
`third_party/zlib` submodule.
From PowerShell:

```powershell
.\scripts\build-question-studio.ps1 -QtPrefix C:\Qt\6.8.3\msvc2022_64
.\Launch-Question-Studio.cmd
```

If using the repo's private CMake/Ninja toolenv, set `BUZZ_TOOL_ENV` to its root.
The script builds, runs tests, installs into `dist-studio/`, and uses windeployqt
to collect Qt's runtime dependencies (no software OpenGL, DXC or VC++
redistributable installer) plus the Visual C++ runtime DLLs. The release workflow
places `BuzzQuestionStudio.exe`, its image plugins and the Windows playback backend
next to BuzzSetup in `BuzzPrepare/`. It publishes the Qt Base and Qt Multimedia
source archives. Running the resulting application needs
neither Python, PowerShell nor a development Qt installation.
For images or audio conversion, install FFmpeg, select its executable in the build
dialog, or include an actual standalone executable using the build helper's
`-FFmpeg C:\path\to\ffmpeg.exe` option. Do not pass a package-manager shim when
preparing a portable directory. FFmpeg is a separate licensed dependency.

## Build on Linux

Ubuntu 22.04/24.04:

```sh
git submodule update --init third_party/zlib
sudo apt-get install build-essential cmake ninja-build libssl-dev qt6-base-dev qt6-multimedia-dev \
  qt6-tools-dev qt6-tools-dev-tools qt6-l10n-tools ffmpeg
cmake -S studio -B build-studio/linux -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-studio/linux --parallel
ctest --test-dir build-studio/linux --output-on-failure
./build-studio/linux/BuzzQuestionStudio
cmake --install build-studio/linux --prefix "$HOME/.local"
```

This installed Linux build uses the system Qt libraries. The BuzzSetup release
package and AppImage instead bundle Question Studio with BuzzSetup's Qt and the
image plugins it needs (`tools/package-preparation-linux.py`). X11 and Wayland use Qt's platform plugins. Automated
Linux verification runs in CI (Ubuntu 22.04/24.04) with the offscreen platform;
this does not establish Wayland compositor coverage.

Local TTS on Linux additionally needs `sudo apt-get install espeak-ng`.
On Windows, the voice list contains installed desktop SAPI voices (not all
OneCore/Narrator voices are necessarily exposed through SAPI). Choose a Polish
voice for Polish questions. Generating WAV neither calls a cloud service nor
requires an API key. Changing a question later does not regenerate its speech;
use **Generate speech** again. Undo detaches a generated WAV but keeps the saved file.

### Local voice cloning with OmniVoice

On 64-bit Windows and Linux (x86-64), open **… → OmniVoice…** and click
**Install OmniVoice…**. Review the download and disk space requirements and
confirm to start. Studio creates a private Python environment, installs
OmniVoice, PyTorch and FFmpeg, and downloads the model and speech codec. Allow
several GB of downloads and disk space on first setup. Installation works with
standard user permissions. After setup, synthesis runs offline.

Studio selects CUDA for eligible NVIDIA cards and ROCm for eligible AMD GPUs.
On Windows 11 it uses AMD's ROCm 7.2.1 wheels for compatible Radeon and Ryzen
devices. On Linux it uses the PyTorch ROCm 6.4 wheel for the GPU architectures
included in that build and requires access to the AMD kernel driver. The installer
tests an FP16 operation on the GPU and switches to CPU if GPU setup fails.
Choose **Reconfigure OmniVoice…** to detect hardware again after changing the
GPU or its driver. Studio shows the selected backend when setup finishes.
[Windows Radeon compatibility](https://rocm.docs.amd.com/projects/radeon-ryzen/en/docs-7.2.1/docs/compatibility/compatibilityrad/windows/windows_compatibility.html) ·
[Linux PyTorch wheels](https://pytorch.org/get-started/previous-versions/#v280)

For an existing environment, use **Choose Python…** with a Python 3.11 or newer
interpreter that has [OmniVoice 0.2.1](https://github.com/k2-fsa/OmniVoice#installation).
The OmniVoice code is Apache-2.0. The pretrained weights are for noncommercial
use under CC BY-NC. The Higgs Audio 2 tokenizer has separate Boson and Meta license
terms. Studio links both licenses before setup. [Third-party notices](../THIRD_PARTY_NOTICES.md#optional-omnivoice-narration).

1. Select the **Question language**. If you have no saved profile for it,
   Studio looks for a reference in the game prepared by BuzzSetup. It reads
   one narrated question in that language. To use a different reference,
   choose **Use imported narration** or select an audio file.
   A clean 3–10 second recording works well. Check that the transcript matches
   what the speaker says and use only voices you have permission to clone.
   Studio asks for confirmation when you use an imported recording, an audio
   file or a saved profile. You can use the automatically selected sample
   directly.
   The FFmpeg installed with OmniVoice converts game formats such as RSF and
   WEM and can also encode generated narration when building the pack.
2. Use **Preview voice** to hear the current text. **Save profile** remembers
   your choice for that language on this computer and gives it priority over
   the automatic sample.
3. Use **Generate for question** for the current question or **Fill missing
   narration** for every question with text in the selected language. Existing
   files and narration recoverable from an available game source are kept.
   Studio uses a question's pronunciation text if it has one.

Batch generation reports progress and can be cancelled. Completed clips are
attached together as one undoable edit. WAVs become part of the project when
it is saved or exported, and the normal `.edat` builder encodes them for the game.

`--demo` opens authored sample questions. `--open <file>` opens a library.
`--inspect <file>` runs a headless importer and reports counts/languages/errors;
add `--language en` to select a source language.
`--smoke` builds the interface and fails on any Qt warning.
`--demo --screenshot <png>` captures the editor; add `--preview` for the preview.
`--demo --tts --screenshot <png>` captures the local voice-generation dialog.
`--ui-language en` sets a session-only interface override without changing the
saved preference. `--show-languages` opens the content-language dialog for capture.
`--show-build` opens the build dialog for capture; `--show-categories` opens the
custom-category dialog after `--open` has loaded the project.
`--game-dir <folder>` names a prepared game folder (the one containing `runtime/`);
BuzzSetup passes it so build/install suggestions use that copy.

Native command-line building uses the same implementation as the GUI:

```sh
BuzzQuestionStudio --build project.buzz.json --language pl \
  --template /games/QuizWorld/PS3_GAME/USRDIR/PACK0100/POLPACK0100.PAK \
  --out /home/user/BuzzPacks --pack 103 --category-base 700
BuzzQuestionStudio --install-pack /home/user/BuzzPacks/PACK0103/POLPACK0103.edat \
  --runtime /games/buzz-runtime --title-id BCES00647
```

You can omit `--category-base` even with a fixed pack number such as
`--pack 150`. Studio honors a category base saved in the project. Otherwise
it looks for a free range in 500–999, checking the template, output folder
and installed packs when you supply `--runtime`. An explicit
`--category-base` overrides the project value.

Add `--ffmpeg <executable>` to override media conversion; add `--install --runtime
<folder>` to build and install together. Results are JSON with paths/counts and
SHA-256. In PowerShell, pipe the GUI executable's output to `Out-Host` to wait for
completion, or use `Start-Process -Wait` with redirected output.

## Remaining implementation stages

1. Decoded native media previews (SDI/RSF/WEM, video thumbnails).
2. Split PS3 images (`.iso.0`/`.iso.1`) and encrypted ones (`.dkey`); decoding
   additional PS2/PSP media formats.
3. Additional TTS adapters (Piper and HTTP services), internal audio playback,
   batch generation and a generated-audio cache. `src/tts.h` is the provider
   boundary; the first local Windows/Linux adapters already produce WAV.
4. Larger-library tooling, an in-game check of custom categories with players,
   additional interface translations
   and broader Linux desktop coverage.

Preserve the v7 pack rules: global category ids 1..999, disjoint installed-pack
ids, pack-specific internal category names, native nine-argument AddGame calls,
round registration for subcategories, and 16:9 image metadata/letterboxing.
Keep byte-exact reference fixtures and game smoke checks when changing the binary
writers. The compiled builder shares the v7 registration/progression rules.

## Verification

The same five CTest suites run on both platforms: project format/native fixtures,
controller/import/undo/local TTS, native pack builder (including synthetic ISO/CSO,
PS2/PSP, PFS/XTS and KiP imports), actual widget editing/dialogs and UI smoke. Builder tests compare every byte of a complete authored pack and
non-silent ATRAC3 output against frozen Python reference fixtures. FFmpeg tests
decode encoded audio (SNR >15 dB) and picture sheets (portrait proportions).
Installation tests cover backups, category collisions, invalid archives, cancellation
and symlinks escaping the selected runtime. UI tests click the build action and
verify the resulting selected-language EDAT. Controller tests exercise asynchronous
build/install/backup and cancellation.
Language tests cover KiP variant retention, native language discovery/selection,
missing-language source filtering and authored drafts, per-language answers/audio/media rebasing, v1 migration,
active-language export, identity merging and undo. UI tests switch PL/EN live,
verify unchanged saved content and exercise both import/project language dialogs.
The English TS catalog is checked for missing translations and altered format
placeholders/file filters.
The TTS integration test skips if no local voices are installed; Linux CI installs
eSpeak NG. Local Windows and Linux runs generated real RIFF/WAVE files, not mock
provider responses. Tests cover preserving an existing file when TTS fails.

Real-library checks: 4,562 questions from KiP JSON and the v7 EDAT; 489 supported
unique questions from Quiz TV pack 18, with explicit unsupported-type/media and
duplicate notices. Retail source files remain local and are not test fixtures.
The multilingual KiP source contains 6,263 question identities with EN/PL/RU
coverage; not every question exists in every language. Import skips questions
without the chosen language and reports their count. EN imports 4,763 questions
(1,500 skipped); PL imports 4,862 (1,401 skipped). Other translations of accepted
questions remain editable.

Studio 0.3 also built the full Polish KiP library with WEM audio and pictures:
4,562 questions, 10 round files, 30 categories, 304 pictures, 198,662,235 bytes.
The independent Python archive validator passes; every RSF matches the game-tested
v7 byte-for-byte. Linux also built a real KiP WEM/image sample with system FFmpeg 4.4.2.
A background/muted game boot opened the new pack from the test runtime. Full
round progression with players/buzzers has not been retested for this generated
pack; earlier v7 gameplay verification is not a new Studio gameplay test.

## Classic Rounds

When a game import contains questions for these rounds, Studio asks how to
handle them before changing the project. **Keep mod rounds** retains the
original mechanics for Recomp. **Convert without mods** creates single-choice
Quiz World questions for a pack without the Classic Rounds dependency. Choose
this for a PS3 or RPCS3 target and check the [PKG requirements](#ps3-package-exchange).
This choice applies only to incoming questions. Existing project questions and
explicitly added extensions can still require mods. Cancel to leave the project unchanged.

Conversion turns multiple correct answers into combinations, asks for the first
item of a ranking and puts four picture answers on one numbered board. Two-way
questions gain “both” and “neither” options. Other special rounds retain the
ordinary question and its media without the special gameplay. Review the
import report for skipped questions, including incomplete picture sets.

The [Classic Rounds mod](mods.md#classic-rounds) supplies the thirteen scripts
and their presentation. Install or update it in **Mods**. Installing a pack
that needs it also installs a missing copy from Studio’s resources. Enable a
disabled copy manually. Rebuild older packs so they hide when the mod is off.

Use the round selector next to the subcategory to choose a question type.
Automatic selection recognizes multiple answers and sets of four pictures.
For Top Rank, enter answers in the correct order. During play, the numbers
on the answer bars identify the buttons. Each player's panel shows their
sequence. The reveal numbers the answers in the correct order. All That
Apply uses the same panels to show which answers are currently selected.

Fact or Fiction accepts two answers and an optional explanation. For Higher
Lower, use one landscape image with two equal halves. Put A on the left
(blue) and B on the right (orange). The game translates the default A/B
labels into directions and keeps custom labels. Rebuild older packs in
Studio to add the coloured borders. Studio leaves the source image intact.

### Music and video rounds

Use Classic Rounds 1.4.0 or later. Import a local Ultimate Music Quiz PS3
disc with media extraction enabled and keep the original round types. Studio
recognizes the four dedicated question files and looks for shared media in
the international archive. For a custom project, select a round and supply
four answers with one correct choice. You can build a music-only pack for
the recomp, including the opening round and Final Countdown.

* **Tune Warp** accepts a music clip. Studio changes its pitch and applies
  vibrato and tremolo during export. The source file stays unchanged.
* **Name That Tune** and **Name That Artist** use the clean recording.
  Enter song titles or performers as the answer choices.
* **Watch It** plays a video before the questions. Attach the same video
  file to several questions in one subject to group them. The game uses
  up to six questions per round. Use at least six per clip to keep the
  entire round on one video. The answer clock starts after playback.

A correct answer earns 200 points. All active contestants can answer.
The pack contains the question media. The mod supplies the introductions
and host reactions. For PS3 or RPCS3, convert to standard questions at
export. Standard mode plays each question's media separately and does
not apply the pitch effect to original source audio.

### Music from earlier games

Choose **Keep mod rounds** during game import. The Pop Quiz on PS2 has
dedicated Name That Band, Name That Tune and Video Stars tables, including
the hard variants. These map to Name That Artist, Name That Tune and Watch
It. The PSP edition of Ultimate Music Quiz supplies video questions too.
In the automatic multiplayer plan, Watch It opens the game when every
subject has clips for it. Point Builder moves into its former slot.
Each music round defaults to at most six questions, capped by the smallest
nonempty deck for that round across subjects to avoid repeats.
Use the media recovery button after import to read missing clips from
your own source. A source reference alone cannot be played in an EDAT.

The Music Quiz and other mixed PS2, PSP and PS3 banks also contain questions
about dates, albums and film dialogue. Studio checks the task as well as the
media. Recognized title and performer prompts with an audio clip get their
respective rounds. Ambiguous wording stays in the original format. Review the
round selector before export, especially for localized and custom packs.

To add Tune Warp to an existing project, open the pack builder and select
**Also use music questions in Tune Warp** (CLI option `--add-tune-warp`).
The count includes ordinary music questions and title or artist questions
with four choices and one correct answer. Pictures, videos and existing
Tune Warp entries are excluded. Check which clips you include, as older
games can also store spoken samples in music slots. Studio builds extra
cards with processed audio while keeping the clean originals. The project
does not change. Native PS3/RPCS3 output ignores this option, including
when exporting an EDAT and a native PKG together.

For a music-only quiz, import the recordings with the questions and build
the EDAT. There is no need to add text questions or change the round plan.
Studio uses ordinary music questions first. If a subject has no ordinary
questions, the native rounds share the larger of its Name That Tune and
Name That Artist banks (titles win ties). With only Tune Warp available,
they use the distorted clips. Sharing a bank adds no copies to the project
or the pack. Include enough tracks to avoid repeats in short banks.

Watch It videos alone cannot supply the finale. These instructions apply
to the recomp. The original PS3/RPCS3 game controls its own media rules.

### Globetrotter, Rollover, Virus and Picture Perfect

Each question needs four answers and one correct choice. Keep ordinary text
questions in each subject for the finale and Picture Perfect trivia.

* For **Globetrotter**, enter the country or city in the field below the
  selector. Use several destinations per subject to let players choose.
* For **Rollover**, enter the topic players see when picking a category.
  An empty field uses the category name.
* In both rounds, attach a picture or video to the question and use the
  **+ Music** button for an audio clip. If both a picture and a video are
  attached, the video takes precedence. Choose a clip without narration
  when adding a separate soundtrack. Globetrotter shows the globe during
  music-only questions and replaces it with the picture or video for visual
  questions. Travel anthems are independent of question audio.
* For **Virus** and **Picture Perfect**, add one image to the question.
  Studio creates 12 intermediate frames plus the final picture. Large sets
  may require separate packs because the image sheet has a frame limit.
  Use an image with recognisable details at different resolutions.

Mega Quiz locations use the country names from the source language table.
Master Quiz and Brain of the World picture records with mode 7 or 15 select
Virus or Picture Perfect. Recover the images before building. Shared PSP
questions can supply Rollover and the ordinary plan in the same pack.
Explicit Rollover questions replace that shared deck.

## Authoring Quiz TV question types

For an **All That Apply** question, enter four answers and tick every correct
one. To turn it back into an ordinary question, leave only one tick. At least
one answer must stay selected.

For **picture answers**, choose an image beside each of A–D, then select the
one correct slot. The preview shows the four images; the × beside a thumbnail
removes that image. Assign all four before building. Save or export a
`.buzzproject` to carry the images with the project.
If Quiz TV answer images were not decoded at import time or are missing on disk,
use the bulk media recovery action with the original source available. It fills
only missing answer slots and preserves any pictures you replaced yourself.

Include ordinary single-correct text or music questions in each subject
for the opening round and the finale. To play these rounds, rebuild the pack in
Question Studio and install it in a matching recomp build. In
**Play a game → Quiz Pack game**, select your pack
by name (not **Play all packs**) and choose **2–4** or **5–8**. Point
Builder comes first: ordinary questions there are expected. If every subject
in the pack has multi-answer questions, round three is **All That Apply** and
round four is **Stop the Clock** (**Zatrzymaj zegar** in Polish), using
ordinary questions again.
If every subject has picture-answer questions, round five is **Point Stealer**.
With partial subject coverage the corresponding type is a candidate, not a
guaranteed round. Final Countdown remains the finale.

A Quiz TV All That Apply question stays in this round even when only one
answer is correct. Reimport the disc or rebuild from the original project
to recover these questions from older exports.

In All That Apply, press each colour you want to select; press it again to
deselect. When time runs out, each selected correct answer adds 100 points
and each selected wrong answer subtracts 100. Unselected answers have no effect.
Two correct choices and one wrong choice earn 100 points. A single wrong choice
costs 100 points. In Point Stealer, press the
red Buzz button while the correct picture is on screen. Choose a rival
on the same buzzer. With up to four contestants the colours follow studio
seat order. With five to eight, follow the names on the answer bars,
selecting a pair first if necessary. The built-in transfer takes up to
300 points from the rival's balance.

**Quiz TV round presentation.** Under **Build pack → Advanced settings**, select
your Quiz TV ISO or `PS3_GAME/USRDIR/GAME/GLOBALSCRIPTS.PAK` (you can also paste
the disc root). This source is optional for picture answers.
To include the original round intro films and music, tick **Copy round videos
and music from Quiz TV (local use only)**. It is unchecked by default.
Build with FFmpeg and the matching language PAK available. Studio copies the
original films, music and host lines to a .buzzmod file and mixes narration with the intro
music for playback. The pack requests the Quiz TV
theme music and plays the subject's intro film through Quiz World's movie player.
If the stream fails or times out, the script requests the standard introduction.
For a mixed pack, include ordinary text or music questions with one correct
answer in every subject for Final Countdown.
Use a matching recomp build for the DLC media lookup. Keep packs containing
retail recordings local.

### Voices and media

The import summary shows the new round types and questions without recordings.
Use the recovery action for missing pictures, movies and music while the source
is still available. Open **Build pack → Voices and media** from the summary,
or **Intros, music and question voices** below the editor.

- **Built-in round announcements** plays the synthetic male voice bundled
  with the port during each of the thirteen built-in round bumpers. The question
  language selects the voice. British English uses the English set.
  Rebuild older packs to store the exact locale. For packs without a locale,
  the port matches the translated title, falls back to the base language for
  regional variants and skips announcements if the language is ambiguous.
  The same voice provides 16 event reactions per language. These require
  a pack with an explicit locale. Changing the intro movie replaces just
  the intro. Optional travel prompts take priority during flights.
  Playback requires no downloads, Python or additional game discs.
  Original media and Studio-generated intro movies take priority. Review
  [audio credits and terms](../THIRD_PARTY_NOTICES.md#synthetic-round-announcements)
  before redistributing builds.
- **Intro scripts** prepares a localized title and a short instruction for each
  built-in round present in the project. You can edit them, or regenerate the
  defaults. Saved edits and the intro voice selection are shared by projects
  in that question language. The game language slot can be different.
- **OmniVoice** uses a matching host sample and transcript from Quiz World.
  If that language is unavailable, supply an authorized recording and its
  exact transcript. On first use, choose CPU or GPU before generating.
  Studio installs a private Python, libraries and the shared model (3.27 GB).
  Measured Windows totals are about 7.3 GB for CPU, 11.5 GB for NVIDIA CUDA
  and 15.4 GB for both. Allow extra space for downloads and temporary files.
  Use the OmniVoice button to switch devices, or run
  `BuzzQuestionStudio --install-omnivoice cpu` or `--install-omnivoice gpu`.
  GPU setup checks the accelerator and reports failure without switching to CPU.
  Playback needs no Python. Review the [model license](https://huggingface.co/k2-fsa/OmniVoice#license)
  and permissions for any reference voice before sharing recordings.
  No system voice is substituted. Switch project languages to build other variants.
- **Fill missing question recordings only** is independent of the intro setting.
  Studio keeps existing recordings, attempts supported source recovery, then
  uses the narration override or the question text. Generated speech goes into
  the exported pack. Studio caches the WAV files locally by language, reference
  audio, transcript and script. The project keeps its original file references.
- **Mods** opens the selected runtime’s manager. Studio suggests original
  disc paths from the imported questions where possible. Select original
  media export to extract a mod, then use **Build and install** to deploy
  the pack and its bundled media. Leave original media off to use Quiz World
  music without another game. See [round media and voice setup](mods.md).

For command-line builds use `--intro-voice omnivoice` for round scripts and
`--narrate-missing` for questions without recordings. Both switches are optional.
Use `--classic-source PATH` with `--classic-round-media` to supply a missing
classic disc path. Do not combine original intro export with generated intros.

## Dependencies

Application sources use the repository's MIT license. Qt is a separate dependency
with its own module licenses; include the appropriate Qt notices and distribution
materials when distributing a runtime package. No game assets or questions from
retail games are included. Example questions and the icons are authored here.
zlib (bundled, zlib license) and the system AES library (CNG / OpenSSL) are also used.
Optional FFmpeg is executed as a separate program and retains its own license;
the applicable license depends on the selected build/configuration. The local
Windows development package uses a GPL-enabled FFmpeg build. Preserve its notices
and corresponding distribution materials when distributing that executable.

## Exchange audio with an editor

Use the narration and music controls on a question, or the clips submenu in
the overflow menu. Export each language and clip type to its own empty folder.
Studio writes a UTF-8 CSV and copies clips, converting game audio to editable
WAV where needed. Keep the bracketed question ID when renaming a file, or
edit the CSV file column while keeping its id column. Import reads only audio
files in the selected folder. One Undo reverses the batch. Keep that folder
until the project has been saved with its media.

## PS3 package exchange

To export a project that already uses Classic Rounds, enable **Save PKG
(RPCS3/PS3)** and leave **PKG · Convert without mods** checked. Studio uses
the [same conversion rules as game imports](#classic-rounds) on a copy of the
selected question language. It leaves out round extensions, mod introductions
and optional round media. Question images, clips and narration remain part of
the quiz. Check the build report for the PKG question count and any exclusions.

You can save an EDAT or install in Recomp during the same build. These outputs
retain the original mechanics. Studio builds a separate standard pack for the
PKG when needed, so exporting both can take longer. Turning off conversion
preserves the original format, which can require desktop-only mods. The CLI
also converts by default with `--build --pkg`. Add `--keep-mod-rounds` to opt out.

Choose **Package key file (RPCS3/PS3)** from the overflow menu and select
your own 16-byte binary key. Studio saves only its path. The environment
variable BUZZ_STUDIO_PKG_KEY_FILE overrides this setting. Enable **Save PKG**
when building, or use --pkg with --build. Use the same key to reimport a
Studio package. The game must accept that key to load the pack.

**Build a mod data PKG** combines one or more prepared mod folders containing
USRDIR. Supply console-ready files, up to 512 MiB combined. Duplicate paths
are rejected. This does not translate desktop Lua extensions to console code.
Tested with synthetic round trips in Studio. Console compatibility is unverified.

## Studio modes

Simple is the default. Use the category and round shortcuts above the editor.
Build reviews Solo, 4-player and 8-player plans before opening the export dialog.
Cancel to discard pending round changes. Advanced goes straight to export and
exposes batch audio, upscaling and package tools in the menu. Switching modes
keeps the open project and editor intact. Studio remembers the choice locally.

## Host Voice (BuzzToolkit)

In Advanced mode open Host Voice from the menu or the narration editor. Select
a trusted local BuzzToolkit directory and Python environment. Use **Trust BuzzToolkit** to confirm the displayed paths. Changing either requires a new confirmation. The bridge runs
Python code from that directory with your permissions. No model or game audio
is bundled. Use only voices and recordings you have permission to use.

Set the language and pronunciation, preview the prepared text, then generate
and compare takes. Use Undo to restore the previous recording. Pronunciation
overrides and narration text belong to the individual question language.
Use [pause] or [pause 1.5] for pauses. Other engines substitute punctuation.
