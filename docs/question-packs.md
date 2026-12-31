# Custom question packs

Custom packs register, appear in Pack Game and can display questions,
answers and pictures. The builder registers valid category IDs and
subcategory round records. Broader finale/player-count coverage and voice
quality still need manual validation. Byte-level formats are documented in
[question-format.md](question-format.md).

Tools: `tools/questions/buzzpack.py`, `buzzq.py`, `luadis.py` and `at3enc.py`.
Addresses below are specific to the executable named in the surrounding
reference; do not relocate EU 1.02 bindings into EU 1.00 by a global delta.

## Round settings and diagnostics

The pack launch selects the 4p or 8p plan. Each round uses its position in that
plan as well as its name, so two occurrences of Point Builder can use different
media and reveal settings. Media settings are preferences. Keep enough questions
of each requested kind in the chosen categories. Pass the Bomb, Pie Fight,
Final Countdown, Eliminator, On the Spot and Boiling Point default to text,
including outside pack games.

Set `BUZZ_TRACE_ROUNDS=1` before launch and look for `[rounds]` in the game log.
Tracing is off by default. It records no question text or player names.

| Log entry | Meaning |
| --- | --- |
| `start/` | Selected pack plan, empty for an ordinary game |
| `round/` | Round index, name, flags and question count. Zero flags mean no pack override |
| `log/plan/` | Replacement preference plan. Add 1 for text, 2 for pictures, 4 for music, 8 for video and 16 for gradual reveal |
| `log/resource/` | Resource selected by the game. `none` is text, `wave` is music, `video` and `picture` are visual media |
| `log/answers/` | Answer style passed to the game. `revealtext` means gradual, `nil` uses normal presentation |

Pass the Bomb keeps the game's three bombs and remains limited to the 2–4 player pack plan.

If an older custom pack shows a blank screen for a picture question, rebuild
and reinstall it from its source project. The new builders add trailing frames
to the picture sheet so the game can display the last picture even in a pack
with only one image.

## Capabilities

| Goal | Feasible? | Notes |
| --- | --- | --- |
| Read every question (text, answers, category, difficulty, media) | **Yes, done** | 6,173 POL questions decode; re-encoding is byte-exact |
| Write new round files | **Yes** | Huffman text, `.qak`/`.kaq` and indexes rebuild byte-exact; custom questions display in game |
| New packs selectable by players | **Yes, the menu already exists** | Pack Game and Manage Quiz Packs appear when DLC packs are registered |
| Text, picture, video and music questions | **Yes** | Pictures are frames in `pics00N.sdi`, video is `.sdi`, music is `.rsf` |
| Question speech / per-language sets | **Yes, with an ATRAC3 encoder** | All audio is ATRAC3 at 48 kHz; one PAK per language |
| Import Buzz! Quiz TV packs | **Very likely as whole packs** | Same containers and codec; Quiz World's loader accepts the Quiz TV file version |
| Import Knowledge Is Power (PS4) | **Yes** | Unpacked and exported: 4,862 Polish questions with Polish voice, 545 pictures. See [question-import-kip.md](question-import-kip.md) |

## Where questions live

Every `.PAK` is a **stored (uncompressed) ZIP**. Each language has its own PAK:

```
USRDIR/PACK0100/POLPACK0100.PAK
  POL/SCRIPTS/register.clu                      IncludeScript() of the generated scripts
  POL/SCRIPTS/GENERATED/questioncategories.clu  category tree (295 items)
  POL/SCRIPTS/GENERATED/questiondifficulty.clu  Easy=1 Medium=2 Hard=3
  POL/SCRIPTS/GENERATED/questionreveals.clu     picture reveals 1..7
  POL/SCRIPTS/GENERATED/addpackinfo.clu         AddPackInfo(...) then RoundPackages
  POL/SCRIPTS/GENERATED/roundpackages.clu       PackageData.NewPackage / AddRoundFile
  POL/ROUNDS/q_<subject>.{hdr,hst,qak,kaq}      11 subject files
  POL/NAMEDTEXT/default.{hdr,hst,ndx}           pack UI strings
  POL/QUESTIONASSETS/SPEECH/QUESTIONS/ONDEMAND/{6000000000+n}.rsf   one per question
  POL/QUESTIONASSETS/MUSIC/STREAMED/{1000000+n}.rsf
  POL/QUESTIONASSETS/VIDEO/{1000000+n}.sdi, pics001..003.sdi
```

POL pack 100 contents:

| Round | Total | Text | Picture | Video | Music |
|---|---|---|---|---|---|
| artsandliterature | 211 | 145 | 62 | 3 | 1 |
| events | 259 | 167 | 78 | 14 | 0 |
| leisure | 464 | 310 | 152 | 2 | 0 |
| miniquiz | 1455 | 1455 | 0 | 0 | 0 |
| movies | 729 | 591 | 100 | 35 | 3 |
| music | 1078 | 590 | 210 | 35 | 243 |
| people | 222 | 156 | 46 | 16 | 4 |
| scienceandnature | 312 | 121 | 120 | 71 | 0 |
| sport | 541 | 284 | 221 | 35 | 1 |
| theworld | 305 | 158 | 136 | 11 | 0 |
| tv | 597 | 459 | 108 | 29 | 1 |
| **Total** | **6173** | **4436** | **1233** | **251** | **253** |

## Format summary (details in question-format.md)

- **Text** (`.hdr` + `.hst`): frequency-table Huffman over UTF-16 code units.
  `0xFEFE` ends a string, each string is byte-aligned, and string numbers are 1-based. The game decoder
  is `func_004D9110`. Re-encoding reproduces all shipped files exactly.
- **Questions** (`.qak` LE, `.kaq` = field-wise byte-swapped twin): 36-byte
  question records with id, difficulty, reveal and row links to media, text,
  answers (4; correct one listed first, flag 5) and category/subcategory/round.
  Also contains sorted lookup indexes (all rebuildable).
  Loader `func_000E4828` accepts versions 1002 (Quiz TV) and 1003 (Quiz World).
- **Lua** (`.clu`): Lua 5.1 bytecode, big-endian, float32 numbers. We can ship
  source compiled by a matching `luac` build, or generate bytecode ourselves.
- **Audio** (`.rsf`): 32-byte header + raw ATRAC3 frames, 48 kHz. Speech is mono
  with 0x98-byte frames, music is stereo. Decoding works with FFmpeg; **encoding needs an ATRAC3
  encoder** (e.g. open-source `atracdenc`) or a port-side PCM path.
- **Video / pictures** (`.sdi`): `SDIVIDEO` header + packet index + MPEG-2 PS,
  640x368. Picture questions point at a frame slot (1..414) in `pics00N.sdi`.
  New pictures mean encoding stills as MPEG-2 frames (FFmpeg) and writing the SDI index.
- **NAMEDTEXT hash:** `crc32(key) ^ 0xFFFFFFFF ^ 0xFABCDEF7`, interpreted as
  signed int32. The builder adds its own title, description and game-name keys.

## Pack selection already in the game

- Main menu > **Pack Game**: play one pack, or "Play All Packs".
- Extras > **Manage Quiz Packs**: enable or disable each pack, or delete DLC packs.
- Both appear when `PackManagement.HaveDownloadPacks()` is true. The C++ side
  exposes `GetNumberOfPacks`, `GetPackDetails`, `Enable/DisablePackAtIndex`.
- `BUZZ_HIDE_PSN_STORE` only removes the Store item, not these menus.

## Injection points in the port

1. **Filesystem**: the runtime maps `/dev_hdd0` and `/dev_bdvd` to host folders,
   so custom `PACKnnnn/<LANG>PACKnnnn.PAK` files can live outside the original
   disc data. **Next step**: trace which DLC directory and file names the title probes
   (`DLCHDD_PATH`, `%s/GAME/%s/%s`, `.edat`) by logging failed opens and opendir.
2. **Lua**: `port/frontend_policy.cpp` already runs port-owned Lua in the
   title's VM after a named include. The same mechanism can call `AddPackInfo` and
   `IncludeScript` for packs that the native scan doesn't find.
3. **UCQ / MyBuzz**. For local files see [MyBuzz XML](#mybuzz-xml).
   Online quiz delivery still depends on the network service.

## MyBuzz XML

Choose Import in Question Studio, open a local XML file, and select the language
of the questions. Review the answers and build a regular custom pack using
your disc template. The importer creates a MyBuzz subject and a subcategory
named after the file. The XML supplies text only. You can add media in Studio.

This experimental reader follows the field names in Quiz World 1.02.
It has been tested with synthetic files. A live Revival export is still needed
to verify interoperability. Each standard question needs four answers and
exactly one correct answer. The importer rejects DTDs, files over 8 MiB,
unsupported round types and incomplete questions. It does not import server
ratings, playlists or media.

```xml
<root>
  <round version="1.0" type="standard">
    <question>
      <questiontext>What is 2 + 3?</questiontext>
      <answerset>
        <answer><answertext>4</answertext><answercorrect>0</answercorrect></answer>
        <answer><answertext>5</answertext><answercorrect>1</answercorrect></answer>
        <answer><answertext>6</answertext><answercorrect>0</answercorrect></answer>
        <answer><answertext>7</answertext><answercorrect>0</answercorrect></answer>
      </answerset>
    </question>
  </round>
</root>
```

## Importing other games

### Buzz! Quiz TV (BCES00305, on disk)
- Packs `PACK0002..0006, 0018, 0023` (5,512 questions), plain ZIPs, same
  Huffman/qak/rsf/sdi formats, same `AddPackInfo` 13-arg signature.
- No ID collisions with pack 100 (question ids 7556-63258 vs 362053-373460).
- Differences to handle: Quiz TV registers rounds with the older 13-arg `AddRound` +
  `AddGame`/`AddGamePlanRounds` (Quiz World still registers these natives, arity
  unverified). Pack title, description and subject strings live in Quiz TV's base NAMEDTEXT,
  so they must be imported too. The category table is a single `UNCATEGORISED` node. Video
  runs at 25 fps (vs 29.97).
- Fallback: convert questions into Quiz World-style `q_<category>` files using the encoder.

### Knowledge Is Power (PS4, CUSA09557)
- Unpacked with `tools/questions/ps4pkg.py` (Python port of the fake-PKG
  algorithms, all-zero passcode). It is a Unity game. Questions are TSV TextAssets and
  `.loc` text (24 languages), pictures are a ZIP of JPEGs, and voice is Wwise ATRAC9
  (pl/ru/en), which FFmpeg decodes. Details: [question-import-kip.md](question-import-kip.md).
- `tools/questions/kip_export.py` exports 3,812 trivia + 750 Polish-only + 300
  finale questions in Polish, plus en/ru.

## Pack builder (`tools/questions/buzzpack.py`)

Builds `<LANG>PACKnnnn.edat` (a plain ZIP; see the in-game results below) from a JSON
source, or from a KiP export. Packs register, list and play in game.
Everything is checked by re-parsing the output.

```
python -I tools/questions/buzzpack.py from-kip kip_questions.json kip_pl.json --lang pl --images <KiP JPEG dir>
python -I tools/questions/buzzpack.py build kip_pl.json <USRDIR>/PACK0100/POLPACK0100.PAK <out> --pack 102
```

Pieces, each verified independently:
- `buzzround.py`: round writer. Rebuilding all 11 shipped rounds from their parsed form
  is byte-exact for `.qak`, `.kaq`, `.hdr` and `.hst` (`buzzround.py selftest`).
- `sdi.py`: picture sheets. FFmpeg encodes MPEG-1 intra pictures, and the tool writes the CRI
  Sofdec mux, header packs, index and loader checksum. The checksum formula is verified on all
  shipped SDIs, and the output decodes in FFmpeg.
- `rsf.py`: ATRAC3 `.rsf` info and decode to WAV via FFmpeg. It can also generate a
  digitally silent clip (−91 dB), used as placeholder speech.
- `clu.py`: generated scripts (categories, round packages, register) plus the patched
  `AddPackInfo`.

KiP Polish result (pack 102): 4,562 questions in 10 subject rounds, 304 pictures, 30 categories,
15.4 MB. Spot check: the Einstein question's slot 1 frame decodes to the Einstein picture.

Current builder registration:
- Category ids are global **1..999**, enforced by `AddQuestionCategoryItem`
  (`func_0013C6E8`, range check at 0x13C744). The template has 295 categories,
  with ids reaching **436**. An out-of-range registration returns without adding
  anything; having nonempty strings in the archive does not ensure a playable question.
- Default category blocks: pack 101 starts at 500, 102 at 600, through 105 at 900.
  Set `pack.category_base` in the source JSON for another free block. A pack uses
  consecutive ids from that base (up to 99); co-installed custom packs must have
  disjoint ranges. Invalid ranges and collisions with template ids fail before
  expensive media encoding.
- Internal category names are `p<pack>_<original name>` in both category registration
  and `AddRoundNew`. Name lookup is global (`func_000E28F0`), so retaining a disc
  category name can select the disc's id. Existing `CAT_*` keys still supply the
  localised display names. There is no `ClearAll`.
- Round-file indices are 1..k in `AddRoundFile`, question records and categories;
  file names are `p<pack>_<subject>`.
- Question ids are `pack*100000+n`, and the topic line is a fixed pack string.
- `AddPackInfo` points to this pack's own NAMEDTEXT keys and `p<pack>PackGame*` plans.
- `Generated/RoundPackages` includes `Generated/RoundSetup` before the package list.
  The latter registers the Quiz World games, plans and `AddRoundNew` entries.
- **v6:** `AddGame` needs nine arguments, matching the native binding and
  Knowledge games: `(name, id, kind, maxPlayers, 0, -1, 1, 0, 4)`.
  The earlier eight-argument call put 4 into a boolean flag and left the choice
  count at 0. The user reported repeating Arts and Literature / Point Builder
  across rounds. v6 corrected the call; v7 below fixed the remaining selection bug.
- **v7:** `AddRoundNew` must cover **every registered category, including
  subcategories**, pointing to its subject's question file. Native selection
  descends into the category tree; `func_0010D668` maps selected category ids
  to these entries. With only roots registered, that mapping returned no
  choices, and `SelectNextRound(1)` fell back to the first Arts / Point Builder
  entry. Registering all 30 categories fixes native selection: the same test
  changes from 0 choices and repeated Point Builder to 2 choices, different
  category ids and subsequent FastestFingerFirst / TriggerFinger rounds.
  The user reported v7 looks correct in manual play. The automated probe has
  no contestants, so player-count restrictions affect its plan. The finale,
  all player counts and exactly four category choices need separate coverage.
- The 4-player plan starts with Point Builder, then Pass The Bomb, Fastest Finger
  First, Pie Fight, Point Stealer, Bet It and Final Countdown. Starting a fresh
  game with Point Builder is intentional; repeating it throughout a game is not.
- **v6 pictures:** raw media +0xE is the aspect-ratio enum, not a sheet flag.
  Set it to 4 (16:9), and fit images in 640×360 before storing them at 640×368.
  A synthetic encode/decode test verifies portrait, square and wide proportions.
- Speech: `.rsf` sources are copied, and any other audio (wav/mp3/ogg, KiP `.wem`) is encoded
  by our own ATRAC3 encoder. Questions without speech share one silent clip.

### ATRAC3 encoder (`tools/questions/at3enc.py`, needs numpy)

This is our own implementation, so no third-party encoder is needed. It produces mono 48 kHz,
152-byte frames: the format of the game's question speech.
- **Synthesis model:** mirrors FFmpeg's decoder exactly (QMF tree with band order 0/1 and 3/2,
  odd-band reversal, 512-point IMDCT, the decoder window, overlap-add). The analysis is its inverse:
  the transform round trip is 75.5 dB.
- **Coding:**
  - CLC mantissas (selectors 1/3/5/6/7) and scale factors `2^((i−15)/3)`.
  - Allocation binary-searches a per-frame noise threshold to fit 1,216 bits, vectorised across frames.
  - No gain control or tonal components.
- **Decoder conventions it follows:**
  - IMDCT polarity is inverted vs the textbook basis.
  - FFmpeg derives the band count from the *start* of the last listed subband. When that
    subband begins a QMF band (0/18/26/30), one uncoded subband is appended.
- **Verified with FFmpeg's decoder** on Polish KiP speech: gain 0.994, SNR 20.1 dB, segmental
  21.6 dB, 1,162-sample (24 ms) latency.
- KiP voice gets +4.5 dB to match Buzz's speech loudness (peak stays below −4 dBFS).
- In-game decoding goes through the firmware ATRAC decoder lifted in the port. That is the
  remaining check.

Registration regression checks (synthetic fixtures, no game assets):
`python -I -m unittest discover -s tests -p test_buzzpack.py -v`.
These cover the native category range, collisions, parent/child references,
pack-specific lookup names, round indices and decoded question/answer text.

## Installation and discovery

### Using loose packs on desktop

Create `QuestionPacks` next to the prepared game executable, for example
`game/QuestionPacks/My movie quiz.edat`. Put the files directly in that
folder and restart the game. Use plaintext, stored ZIP packs exported by
Question Studio. The runtime reads the language and number from the question
databases, then lists the archive under the name the engine expects. It
leaves the original file in place. The in-game title comes from the pack.

The game remembers each loose pack's number in `QuestionPacks/pack-ids.tsv`
using its language and the SHA-256 of the original archive. Keep this file
with your packs when moving them. Renaming a file or adding a new loose pack
does not change existing assignments. Editing or rebuilding an archive changes
its hash and makes it a new pack. Byte-identical duplicates are skipped.

Installed packs take priority. Next, the game restores saved assignments for
present packs, then reserves unclaimed original numbers for new files in filename
order. Conflicts get the lowest free number from 101 to 9999 in that language.
For example, with 101, 102, 104 and a second 101, the second 101 becomes 103.
Adding a new loose 103 later gives it 105. An absent pack keeps its assignment
until another loose pack takes that slot. To reset all assignments, close the
game and move `pack-ids.tsv` out of the folder.

This uses a temporary copy with updated registration, category and question
IDs, text keys and media references. Allow enough temporary disk space for
each conflicting archive. If the format is unsupported, the
copy fails or there are too few free IDs, the game skips the conflicting
pack. Check `[packs]` in `logs/buzz-game.log` for assignments and errors.
This applies to loose desktop packs. Studio and Android still ask before
replacing installed packs.

### Installing in the game data

**How to install a custom pack:**
`runtime/dev_hdd0/game/BCES00647/USRDIR/PACKnnnn/<LANG>PACKnnnn.edat`.
- **Installed name:** the archive must be `<LANG>PACKnnnn.edat` (no `.PAK`). The game ignores
  `<LANG>PACKnnnn.PAK` on the HDD; it only accepts DRM names there. The `.PAK.edat`, `.sdat`
  and `.PAK.sdat` variants are probed but not mounted.
- **Content:** a plain stored ZIP. The runtime passes non-NPD `.edat` files through as
  plaintext, and its `sceNpDrmIsAvailable` reports the content as available.
- **Discovery:** the boot scan lists `/dev_hdd0/game/BCES00647/USRDIR` (and `BCES00195`)
  and adds every `PACK*` directory to the search paths. The pack archive is opened after the
  language choice, together with `POL.PAK` and the disc's `POLPACK0100.PAK`.
- **Registration:** `RunPackageRegistrationScripts` (frontend1, after network init) runs
  `SCRIPTS/register` for every mounted pack.


### DLC discovery, from the recompiled EBOOT
- `func_00265AC0` (ppu_recomp_013.cpp) is the pack scanner. For each entry
  of a directory list it calls `cellFsOpendir`/`cellFsReaddir` and keeps entries
  with `d_type == 1` (directory) whose name starts with `PACK` (strncmp 4). It
  formats `"<name>/"` and registers the pack (`func_00264AF8`, `func_00261700`).
  `func_00266E80` is a second pass over the same list.
- Call chain: boot `func_00255C10` (HDDGameCheckThread / PRODUCT.DAT) leads to
  `func_0024FDC0` (only if `*(0x8ED86C) != 0`), then `func_00267190`, which calls
  the scanner (only if the list at `0x8ECDE8` is non-empty).
- The same boot loop walks that list and runs `cellGameDataCheckCreate2` per entry.
  The log shows `BCES00647` and `BCES00195`. So packs are expected under
  `/dev_hdd0/game/<title>/USRDIR/PACKnnnn/` (host:
  `runtime/dev_hdd0/game/BCES00647/USRDIR/PACKnnnn/`).

## Category and round registration

Category IDs must be in 1..999: the native binding rejects values outside
that range. Default custom ranges start at `500 + (pack_no - 101)*100` for
packs 101..105. `pack.category_base` can select another unused range;
co-installed packs require disjoint IDs and pack-specific internal names.
Display text keys remain separate.

RoundSetup must register subcategories as well as subject roots. The chooser
can select a subcategory, and the native round lookup needs a record for that
exact ID. Missing records leave zero choices and can repeatedly select the
first round. Each category record references its containing subject file.

## Quiz TV round types in a pack

Question Studio keeps Quiz TV questions with several correct answers ("all that
apply") and with picture answers, and builds them into rounds of their own.
The Polish Quiz TV music pack includes 77 All That Apply questions. Ten have
only one correct answer. Studio preserves the original round for these questions,
including when reimporting a Studio pack with a matching route manifest. Rebuild
from the original project or disc if an earlier export mixed them into ordinary
rounds.

Findings from the recompiled game (Ghidra on the 1.02 EBOOT and background runs):

- **The pack game plan.** The menu starts a pack game with
  `SetGameLaunch('GAMEPLAN_PACK_4P', <pack 4p game>)`. That design comes from
  `gameplans.clu`; a pack's own `AddGamePlanRounds` calls do not change it.
  Studio gives each new mixed-format pack separate designs for 2–4 and 5–8 players. The recomp
  selects it only for that pack's multiplayer menu entry; it does not replace
  the shared design for other DLC or "All Packs". Point Builder opens the game
  and Final Countdown closes it. If every subject has multi-answer questions,
  round three is All That Apply. If every subject has picture answers, round
  five is Point Stealer. Otherwise the supported type joins the corresponding
  phase's candidate pool instead of taking a guaranteed slot. Rebuild older
  exports to get a pack-specific plan.
- **Two-player eligibility.** The planner removes a round when its minimum
  exceeds the contestant count, even if the design names the round explicitly.
  In EU 1.02 the sixteenth argument to `AddRoundType` becomes the minimum
  at offset `0xec`. The imported picture round sets it to two; the stock
  three-player minimum for PointStealerMix would skip the round in a duel.
- **Lua source in a pack.** A pack `.clu` may be Lua source; the title compiles it.
  Pack scripts (`<LANG>/SCRIPTS/name.clu`) are found by name during a game too.
- **All that apply.** Quiz World still ships `AllThatApplyRoundStart`,
  `AllThatApplyRound` and the natives they use, but registers no such type. The
  pack calls `AddRoundType(20, 'AllThatApply', …)` and starts the round through its
  own `BuzzAllThatApplyRoundStart`, which supplies three helpers Quiz World
  dropped. `SetTheme.Resources`, `Mix_Studio_Lighting.CutsceneNames` and
  `RoundBumperOverlays.Rounds` are keyed by round type and the title stops on a
  missing key, so the script aliases `AllThatApply` to `BoilingPoint`, again
  after every `IncludeScript` (each round reloads those scripts).
  Verified: the round starts, plays its questions and the game moves on.
  In a two-player mixed-pack test (fixed first round), the judgement opened for
  12 seconds and the game recorded one answer for player 1 and two for player 2.
  Registering separate QAKs with `AddRoundNew` alone is insufficient: the
  pack frontend still asks for the selected subject's ordinary file. A
  two-player run confirmed that routing the preload to the dedicated QAK
  displays the intended multi-correct question. The stock reveal nevertheless
  reported zero after selecting two correct options. Its scoring depends on
  avatar mini-answer icons as well as the contestant's recorded choices.
  Use the native selection parity (pressing a colour twice deselects it)
  for the reveal's participation checks, not the presence of an animated
  icon. The original reveal awards +100/-100 per selected correct/wrong
  choice. Do not call its setter a second time: it adds to the round total.
- **Transition between rounds.** `RoundEnd` runs in a new Lua environment.
  The executable's include hook installs matching current/next file lookups
  there; the DLC supplies a data-only `Generated/BuzzRoutesNNNN` script.
  A Lua global or type metatable is not shared reliably between the frontend
  and this script. The recomp remembers which variant was selected for each
  pack/subject, so the new VM can resolve it without replaying pack registration.
  Resolving the QAK alone is not enough: the game's ordinary wildcard lookup
  can also miss a round script in a mounted DLC. The recomp records the mount
  that supplied the route manifest and looks up the four Studio round scripts
  there. This also distinguishes two installed packs using the same script names.
  Two-player EU 1.02 tests reached the next round in both orders. A shortened
  three-round match reached the winner sequence; selecting both correct answers
  or only one gave the two players 200 and 100 points respectively.
  Rebuild the executable for this fix;
  rebuild older packs if they do not have a route manifest.
- **Picture answers.** A Quiz TV question row stores the picture sheet at +20
  (2 = `pics002.sdi`) and a group at +22; each group is five frames: an overview,
  then the pictures of answers 1–4 (frame 0 is the placeholder). Answer rows point
  at media rows (flag 2). The recomp runs the picture cycle on the Quiz World asset
  stream. Contestants buzz on an image and each has one attempt. The winner
  chooses a rival through Quiz World's native point transfer interface.
  No Quiz TV scripts are needed.
- **Optional round presentation (local builds).** Pass `--quiztv <source>
  --quiztv-round-media` to copy the matching Quiz TV round intros and music
  into the optional media mod. This reads the matching language PAK directly from
  a disc dump or ISO (a selected GLOBALSCRIPTS.PAK needs its sibling language
  PAK). Studio does not modify either disc. The option is off by default.
  The Polish source supplies six themed films and a host narration per
  round, a shared music bed, two All That Apply music files and one Point
  Stealer track. Studio copies only resources for included types. With both
  types enabled this means 18 unmodified files. For the selected themes
  and Default, Studio also builds playable `BQC-MX_*.sdi` copies. FFmpeg mixes
  the host voice and music bed to stereo ADX. Studio scales the entire
  1280×368 studio wall to 640×184 and centres it in a 640×368 movie with
  black bars above and below. The copy contains its own audio to avoid
  contention with the previous round's music. This path expects 300-frame
  Quiz TV films and a Quiz World template with a stereo movie header.
  Rebuild existing packs to enable the Quiz World disc introduction.
  All That Apply uses a checklist and Point Stealer a moving point token.
  Both display the translated name under the icon before the 3D title flies
  in. The disc also works without the optional Quiz TV recordings.
  With recordings enabled, stream 0 supplies the localized voice and music
  while the native camera stays on the disc. If the disc is unavailable,
  the script plays the subject's SDI full screen. If neither presentation
  works, it returns to the standard intro (5 seconds to start a video,
  45 seconds total). Round registrations select `BQC-BL_ATA`
  and `BQC-BL_PS`. The recomp pins wildcard lookups for the films
  and round loops to the DLC mount selected for the scripts.
  Mixed plans require ordinary single-answer questions without pictures,
  movies or music in each subject. With only media questions, Final
  Countdown can stall on an empty question. Speech is allowed.
  Keep EDATs containing retail assets local.

## Other round formats outside the Quiz World PS3 plan

The following examples were checked against the source games' round
registrations or setup scripts and Quiz World's `roundtypes.clu`. A script
filename alone is inconclusive because some discs include unused scripts.

| Source | Examples in the source game |
| --- | --- |
| PS2 Mega Quiz (Poland) | HigherLower, Globetrotter, TopRank |
| PS2 Hollywood Quiz (Poland) | FactOrFiction, TopRank, Rollover |
| PS2 Schools Quiz (Europe) | FactOrFiction, TopRank |
| PS2 Pop Quiz (Europe) | NameThatBand, WallOfSound, VideoStars |
| PSP Master Quiz (Europe, En/Pl) and Brain of the World (Europe) | TopRank, PicturePerfect, Virus, Rollover |

Check `Scripts/RoundSetup.clu` inside the PS2 `SCRIPTS.PAK` and the
`RT_*` entries in `DATA/SCRIPTS/GAME.LUA` on PSP. Names here are internal
identifiers. Picture Perfect reveals tiles of a single image, whereas Quiz TV
Point Stealer cycles through separate answer images.

### Classic local rounds

Import a supported PS2, PSP or PS3 source, map its categories, and build an EDAT.
For Ultimate Music Quiz, enable media extraction and retain the original round
types. Studio groups the disc sections under one music subject so they can
share the finale. Tune Warp, Name That Artist and Name That Tune need music.
Watch It plays each clip before the associated questions. Each correct answer
earns 200 points within a 15-second window.
The recomp can play a music-only finale. Studio uses the ordinary bank
when available. Otherwise it shares a title or artist bank with the native
rounds, falling back to Tune Warp when there are no clean banks. Supply
ordinary text or music questions for subjects with only video or pictures.
Rebuild older EDATs for shared question history. The native rounds and
Classic Rounds count the same card once even when it also appears in an
automatically generated Tune Warp deck. A new game starts a fresh history.
Choose
the pack by name and select 2–4 or 5–8 players. A format present in all
subjects gets a fixed slot. Formats available in only some subjects join
the phase pool. Both multiplayer plans include the special question files.
Solo keeps ordinary questions. Rebuild older mixed packs to enable 5–8.

| Format | Input and data |
| --- | --- |
| Top Rank | Enter all four answers in the intended order in Studio. In play, press each coloured button once in the requested sequence. Imported from Mega Quiz, Hollywood, Schools, Master Quiz and Brain of the World. |
| Fact or Fiction | Choose blue or orange. Studio preserves the truth flag and explanation from the PS2 statement tables. |
| Higher Lower | Blue selects the left picture and orange selects the right. Studio decodes both Mega Quiz RSV frames into one board and exports it in the question image sheet. A wrong answer or timeout eliminates a player until the next series. |
| Globetrotter | The game picks the first stop. Everyone answers for 200 points each. The fastest correct player has 15 seconds to choose the next stop with a coloured button. The game picks again if nobody gets it right or the fastest correct answers arrive in the same frame. |
| Rollover | The active player chooses a topic. Each turn adds 200 to the pot. A correct answer wins the pot. A miss or timeout passes it on. |
| Virus | The target has 12 seconds to recognise a gradually sharpening picture. A correct answer earns 200, with deductions of 20 per second and 75 per distinct wrong guess. Scores stop at zero. |
| Picture Perfect | A correct trivia answer earns 200 and exposes one of 12 tiles. Buzz in with red, then use a colour to identify the picture for 500. A wrong guess locks that player out of further guesses on that picture. |

Top Rank displays the correct sequence from top to bottom. In All That
Apply the four positions on the avatar panel correspond to the four
buttons. For example, `1-3-` means blue and green are selected. Higher
Lower shows the stake before the answer and an X for eliminated players.
Fact or Fiction replaces the statement with its explanation on the same tab.

Point Stealer and Picture Perfect draw uniformly among eligible buzzers
on the first frame with a valid press. Controller order gives no advantage.
Virus stops charging time when the answer is registered, before decoding
the final frame. Rollover shows the pot during topic selection and keeps
the question bar free for the question itself.

Quiz World displays one question and one set of answer bars at a time.
In Picture Perfect, wait for the picture question and the BUZZ! prompt
before pressing red. If nobody buzzes, the picture stays partly revealed
and the next trivia question replaces the picture question. In Rollover
and Globetrotter the same bars switch from topic selection to answers.
Both rounds support stills, movies and music. The card selected by the
player determines the sheet frame and streams. A visual replaces the globe
until the answer is revealed. A music-only card keeps the globe visible.
Rebuild the pack with the updated Studio to include those references.

All thirteen rounds use Quiz World's clock in the upper right. In Globetrotter
the destination menu has its own 15 seconds. The clock disappears during
travel and resets for the next question. In Picture Perfect, buzzing resets
the clock to five seconds for the player's answer. In Point Stealer, one
clock covers the full picture cycle.

On PC the globe rotates to the starting country. A plane follows the route
between successive stops, with coloured markers for visible destinations.
Use localized country names or two-letter country codes for geographic
placement. Custom topics still work without a matching outline. If the
overlay is unavailable, the quiz proceeds without waiting for the animation.

These are local multiplayer adaptations. The Quiz World version uses simultaneous
buzzers for trivia and a shared picture. It has no PSP campaign or solo medals.

See [Globetrotter travel audio](#globetrotter-travel-audio) for optional PS2 recordings.

The Studio project stores the format in `round_type`. The built archive has
separate question files with suffixes `t`, `f`, `h`, `g`, `r`, `v` and `p`, a route manifest,
a launcher for the Classic Rounds mod and `GENERATED/classic.json` for recovering explanations.
The four-answer file layout reserves the last two fields of binary questions.
Use a recomp build with the corresponding route support.

On BCES00647 1.02, newly built packs use the Quiz World bumper camera,
disc and particles for these seven rounds. The port temporarily replaces
the Fastest Finger First icon and restores it when the bumper ends. On
supported PC overlays the port extrudes a system font into animated 3D
lettering over the game frame. The name slides up below the upright icon,
then flies in diagonally as the disc tilts. Both stages use the pack string
`BC<pack number>_<round type>` in the selected language. A translation
does not require another icon or animation. Studio supplies names for
all languages in its language picker and Croatian through `classicTitle`.
These are project translations. The overlay needs a system font covering
the title, including a CJK font for Chinese, Japanese or Korean.

Studio uses the project language to select text and recordings, even
when a different language slot is needed to install the pack. It prefers
the selected region, then a recording in the same base language. PSP
numbered folders use the disc's LOCALE.TXT or the importer's selection.
The Classic Rounds announcement is the default for the four new rounds when
no local recording matches. Builds with round voices disabled can display
the translated bumper without speech. Explicit Quiz TV media exports report
a missing language archive instead of using an unrelated recording.

Without the overlay the game displays a localized 2D caption. If the
native disc is unavailable the player uses the generated SDI movie.
Studio still needs FFmpeg and a Quiz World template with an SDI header
for the soundtrack and fallback video. The stage uses existing Quiz World themes. The native player panels show each score change.

Keep the imported source disc available during export. Studio looks for
localized PS2 Mega, Hollywood and Schools round media. PSP discs with DATA
or DATA2 folders can supply Top Rank, Virus, Picture Perfect and Rollover
movies, music and host introductions. It stores original
presentations and available speech takes converted to Quiz World formats
under `<LANG>/CLASSIC/<TR|FOF|WSO|GT|RO|VI|PP>/<source number>/`. The new disc animation
plays with the first matching host take and the round loop. When several
sources supply the same round, a dedicated movie takes precedence over a
Mega Quiz interlude. Extra takes, instructions and available Fact or Fiction explanation
recordings are kept in the archive. Schools Quiz has no dedicated Fact or
Fiction music loop on the tested European disc, so its round uses the
Quiz World music fallback. The game does not replay the original reaction scripts.

Reimport PS2 questions to pick up question narration references for all three
rounds. User-supplied speech takes priority. Higher Lower uses the RRI sound
bank and the QQI take number. Missing takes leave the question text playable.

Top Rank uses 50 points per correct placement plus 50 for the fastest perfect
sequence. Fact or Fiction awards 100 points. These are port scoring choices.
Higher Lower uses the four Mega Quiz values of 50, 75, 100 and 150. Quiz World
selects the pairs from the subject pool, so the sequence can differ from the
original disc. Studio recognises the original Polish Mega Quiz media table by
CRC and corrects known frame offsets, including comparison-only rows.
Preview pictures when using a modified table or a different disc revision.

#### Globetrotter travel audio

Press the red BUZZ button after the first half-second to skip a flight.
The plane and arrival effects work out of the box. To add anthems and
presenter prompts, open **Mods** in Question Studio, choose **Globetrotter •
Mega Quiz (PS2 ISO)**, select your own ISO and restart the game. The same
import is available on the command line.

```sh
BuzzQuestionStudio --mods globe-audio --file "Mega Quiz.iso" --runtime runtime
```

Studio installs `buzz.globetrotter.audio` separately from the question pack.
The Polish disc provides 50 anthem excerpts and 45 presenter takes. Only
matching countries and pack languages use the imported recordings. The game
keeps the normal effects when no recording matches. Disable or remove this
mod in Studio to revert to the built-in sounds. Keep the imported files local.

### Solo challenges and imported packs

The two solo challenges rank categories across enabled packs. The original
DLC loader only indexes filenames containing `_pointbuilder` for solo. For
custom packs (101 through 9999), the native generator also indexes successful
`PackageData.AddRoundFile` registrations with a positive local index and a
nonempty name. The engine matches those entries to enabled categories by
pack ID and local round-file index. The filename need not encode either ID.
Pack directories, archive names and internal pack IDs must still agree.
Rebuild the game with the updated generator to use existing exports unchanged.

If the ranked categories have no matching solo rounds, the selector can
reuse the disc's first round and logs `[solo] No matching challenge categories`.
This recovery is limited to Stop the Clock and Over the Edge.

To check issue #52, use a copy of a save that has played the disc pack more
often than the imports. Enable packs 101, 102, 104, 105 and 106, then start
each solo mode separately. Check the first question against the source
archives. Repeat with a copy whose internal round filenames and references
use arbitrary names without pack numbers. Keep the pack and category metadata
unchanged. Confirm an imported question appears without a fallback warning.

## Limitations and debugging

For the full comparison sheet test, set `BUZZ_TEST_POLISH_MEGA_ISO` to
the Mega Quiz ISO and `BUZZ_TEST_POLISH_QW_TEMPLATE` to Quiz World's
`PACK0100/POLPACK0100.PAK`. Run `studio_builder_test localPolishMegaQuizRoundTrip`
to build and decode a sheet spanning several index sectors.

To reproduce the Polish retail import test locally, set
`BUZZ_TEST_POLISH_QUIZTV_USRDIR` to Quiz TV's extracted `PS3_GAME/USRDIR`
and `BUZZ_TEST_POLISH_QW_TEMPLATE` to Quiz World's `PACK0100/POLPACK0100.PAK`.
Run `studio_builder_test localPolishQuizTvRoundTrip` with Qt and FFmpeg on
the path. It imports the music pack, selects 48 ordinary (including 40 text-only), 12 All That Apply
and 12 picture-answer questions, edits and reopens the project, then builds
and installs it into a temporary runtime. It compares all 18 exported round
media files byte for byte with the language PAK. To keep that runtime for a match
on the standard pack plan, set `BUZZ_TEST_KEEP_LOCAL_PACK=1`. The test does
not install into your game. Do not publish the generated pack or project.

To check the playable pack (EU 1.00, US 1.00 or EU 1.02), build against a
template for the installed game's language and use an isolated runtime:

1. Choose **Quiz Pack game** and select the pack **by name**, not the combined
   pool. Join with two buzzers. Keep the full plan and default question counts.
2. In round three, select two correct answers on one buzzer and one correct
   answer on the other. Check the two score changes independently. On another
   question select two correct answers, then toggle a wrong answer on and
   back off. Expect +200. Leaving the wrong answer selected gives +100.
   A wrong answer alone gives −100. Round four should return to ordinary
   questions (**Stop the Clock** in US English, **Zatrzymaj zegar** in
   Polish; internal round ID `TriggerFinger`), not repeat All That Apply.
3. In round five, compare the overview and rotating pictures with the four
   answers in Studio. Buzz red on the correct picture, then use that same
   handset to select the other player's podium colour. Compare scores **by
   player name**, since their positions can swap. The amount lost must equal
   the amount gained, visible before the next question, not just in the finale.
4. Continue through the next picture question, Final Countdown, winner and
   postgame menu. A successful export, one correctly drawn question or a
   successful shortened round is not a full match check.

Buzz defaults to `PS3_CAMERA=0` and skips the PS Eye photo scene.
With the virtual camera explicitly enabled, custom-pack games can still stall
in `eyetoyscene_onyourmarks` while speech remains active after `StartCamera`. Keep manual full-game/finale, player-count
and speech-quality validation distinct from a successful question display.

For EU 1.00 Lua calls, `PS3_CALLTRACE=40000000` with
`PS3_CALLTRACE_FROM=4829D8` traces `luaD_precall`; `BUZZ_BOOT_TRACE=1` logs
script inclusion and `PS3_FSLOG=1` logs file operations. Use a binding map
from the matching executable. Capture through the renderer's explicit GPU
readback. Keep diagnostic packs/probes and save changes in an isolated runtime,
then restore the normal archive before manual play.
