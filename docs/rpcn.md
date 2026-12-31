# Experimental RPCN client for Quiz World

## Build and service configuration

Public desktop packages, Android and the CLI-only preparer ship offline.
The panel, F8 shortcut, sign-in, service worker, pack helper and DNS override
are absent by default. A Debug configuration alone does not enable them.

Use a fresh build directory for each configuration. To enable the desktop
developer defaults, configure with
`cmake -S preparation -B build-online -DBUZZ_ONLINE_DEVELOPER=ON`.
BuzzSetup passes the four effective options to the game build. For a standalone
port or host test build, supply the same options to its CMake configure step.

| CMake option | Scope | Requires |
| --- | --- | --- |
| BUZZ_RPCN | RPCN accounts and friends in BuzzSetup | Desktop |
| BUZZ_REVIVAL | In-game panel, guest session and service routing | BUZZ_RPCN |
| BUZZ_ONLINE_CUSTOM_PACKS | Studio pack catalog and slot mapping | BUZZ_REVIVAL |
| BUZZ_ONLINE_EXPERIMENTAL | Seeded sofa plans and previews | BUZZ_REVIVAL |

All four default to OFF in a fresh public build and ON with developer defaults.
Individual options can be overridden. CMake caches options across reconfiguration.

Build the worker with `python tools/build_rpcn.py <launcher-bin-directory>`.
For developer distributions only, pass `--rpcn` to the Windows or Linux
package script, or to `tools/prepare_sources.py` when staging macOS sources.
Keep the worker alongside the launcher and out of the native tool bundle.
The public workflows never distribute the developer test build.

Before launching, set `BUZZ_REVIVAL_IPV4` in the launcher's environment to
the IPv4 address supplied by the service operator. No address is bundled.
Missing or malformed configuration disables game integration. Standalone
RPCN account operations use the standard RPCN endpoint and pinned certificate.
To disable both integrations set `BUZZ_ONLINE_DISABLED=1` and restart the
launcher and game. Unset the variable entirely to restore access.

The RPCN account and transport code lives in `tools/rpcn*.py`. The provider
boundary is `port/online_config.h` and the guest adapter in `port/rpcn_bridge.cpp`.
Lobby state, invitations and pack selection live in the game layer under
`port/rpcn_lobby.h`, `port/rpcn_social.h` and `port/frontend_policy.cpp`.

This is a developer integration pending operator agreement and validation
across networks, platforms and regional builds. The following instructions
apply only to enabled builds with a configured endpoint.

## In-game RPCN panel

Start the prepared desktop game with **Play Buzz!** in BuzzSetup.
Choose **Play online** in the game to open sign-in when disconnected.
After login, choose **Play online** in the panel to resume the original
connection flow. To manage friends at any time, open
**RPCN** from the Esc menu or press **F8**. Use Tab and Enter, the mouse,
or controller directions and confirm. Use a keyboard to enter text.
The panel uses the launcher's UI language. F8 closes the overlay and
resumes play. Esc returns to the previous menu.

The first time you open the panel in a session, a remembered account
signs in automatically. Otherwise sign in manually or choose **Create
account**. Signing out leaves the game running. Use **Forget account**
to remove saved details. The panel shares the system credential store
with BuzzSetup.

The game can start without connecting to RPCN. The packaged helper
handles the session on the game's private pipes. Only the login form
sends the entered secrets to the helper. The helper never returns stored
passwords or tokens to the game. Starting the executable alone bypasses
the helper. Older game builds can still use the launcher's online option.
After sign-in, close the panel and select **Play online** in the game.
From the main menu, open F8, select an online friend, choose the standard
game or a pack and press **Invite to game**. This shortcut starts a private
game with one local player per side. The guest can join or decline from
the friends panel. Joining requires an invitation. The host can cancel
with F8. For other local player counts use **Find friends online**.

RPCN friends may see a presence comment of the form
`BQ1/menu/2/-`. It includes activity (menu, lobby or match), the number
of installed packs and the selected pack UUID when applicable. Other
clients may show the raw comment. The guest resolves the UUID to a local
title and slot. The lobby still verifies the pack digest. No pack files
are transferred. The original game invitation travels separately.

## Create an account

Open **Online · RPCN** in BuzzSetup. The panel follows the launcher language.
Registration and login work without RPCS3 or a prepared game.

**Remember account on this device** is off by default. After successful login,
the launcher can save one account for the current OS user in Windows Credential
Manager, macOS Keychain or the Linux Secret Service (requires
`/usr/bin/secret-tool` and an unlocked keyring, including on Steam Deck).
If storage is unavailable, you can still log in manually. Sign out to end
the session. Use **Forget account** on the login screen to delete the saved
credentials.

After signing in, use **Friends** to send requests by RPCN ID. Select a row
to accept or decline an incoming request, cancel a sent request or remove
a friend. Choose **Play online** to launch the prepared game.

1. Choose **Create account**. Pick a public ID of 3–16 characters.
   Start with a letter for compatibility with the game's player ID handling.
   Use letters, digits, hyphens and underscores.
2. Enter an email address you control, choose a unique RPCN password and
   repeat it. Review the ID and address before confirming registration.
   The launcher sends them and the RPCN password digest to the official
   server over TLS. RPCN uses the ID as the display name and its default avatar.
3. Check your email, including spam. Return to Sign in, enter the password
   and the 16-character token, and choose **Sign in**.
   The friends list opens once RPCN confirms your login.
   Keep the token and password privately for future logins.
4. If the email did not arrive, use **Resend email token** with your ID
   and password. Observe any server cooldown. After a network interruption,
   check the inbox before attempting another registration.

Each account needs a separate address. See [RPCN account handling](https://github.com/RipleyTom/rpcn/blob/master/src/server/client/cmd_account.rs).
For multiplayer tests each player signs in with their own ID from a separate
game installation. Close any existing session with that ID before signing in.

For play, use a prepared desktop build of Quiz World 1.02.
[Buzz Revival's connection guide](https://www.buzz-revival.online/connect)
lists compatible releases.

## Running

From a checkout with Python 3.11 or newer, run
`python tools/rpcn.py --probe` to check the pinned TLS certificate and RPCN
protocol version without signing in. For a rebuilt game use
`python tools/rpcn.py --game /path/to/BuzzQuizWorldRecomp`. On Windows
`Launch-RPCN.cmd` supports a rebuilt dist folder or a paired local test
build (BuzzOnline.exe and BuzzRPCN.exe). For a local BuzzSetup build, run
`python tools/build_rpcn.py <directory-containing-BuzzSetup>` to install
the companion service beside the launcher. The legacy Tk interface is
available via `python tools/rpcn.py --launcher`. Android has no RPCN launcher.

Enter the RPCN username, password and token in the window or local terminal. Password and token input is hidden. Never enter PSN credentials.
No RPCS3 configuration is examined and no password file is created.
When launching from the separate online dialog, leave it open while playing.

## Connection path and limits

The launcher connects to np.rpcs3.net on TCP 31313 and checks protocol 34.
The private trust store contains the self-signed public certificate observed
on that endpoint on 26 December 2026. Its initial fingerprint has not been
independently confirmed by the operator. A changed certificate stops startup.
The certificate is only used by this process. No system DNS or trust settings
change. The RPCN login goes over TLS. The game's own connections to third-party
servers are separate and may use plain HTTP.

After login the launcher requests network time and starts the game with two
inherited anonymous pipes. It forwards ticket requests and returns the original
ticket bytes. The game reads ticket fields and queues NP manager callbacks.
The launcher does not send its password or token to the game. The game uses
the account name, host sockets and a process-local address mapping for
buzzps3.online.scee.com. The mapping handles both gethostbyname and the
DME client's own IPv4 DNS queries on UDP port 53. For the latter, the game
receives a local reply through its bound socket. Other domains use normal
SDK resolution. The normal offline start does not install these hooks.

In logs/buzz-game.log, look for the [rpcn] session attachment, DME DNS
reply queued/read, and ticket request/read results. The SDK's internal
ManagerGetStatus diagnostic may print OFFLINE while checking initialization.
The [rpcn] status line reports the actual bridge state. Avoid sharing the
whole log publicly as other modules can include account names.

Quiz downloads and standard matchmaking worked on Windows. The bridge
ignores unrelated social notifications and does not implement RPCN signaling
or automatic port mapping. The game handles its own lobby through Buzz
Revival. No public game is joined automatically.

## Private games with RPCN friends

Sign in from the panel or BuzzSetup to open **Friends**. Type a player's RPCN ID and choose
**Send request**. The other player selects the incoming request and
chooses **Accept request** or **Decline request**. Select a sent request
to cancel it or a friend to remove them. Each operation asks for confirmation.
The launcher checks the current relationship again before sending a command.
RPCN maintains these changes on the account. The list tracks incoming and
outgoing requests and shows friends as offline, online or playing Quiz World.
See [RPCN friend commands](https://github.com/RipleyTom/rpcn/blob/master/src/server/client/cmd_friend.rs).

Close the panel or use **Play online** in BuzzSetup to continue with the same
connection. You can reopen the panel in the game to manage friends.
Both players must be friends on RPCN before starting a private game.
Sign into RPCN and Buzz Revival and leave Quiz World at the main menu.
For a standard private game, on the host use
Play online → Find friends online → local player count → Invite friends.
Select the friend and wait for acceptance. Finish inviting and select
Friends only. The alternative open game option can admit other players.

The launcher reads the RPCN v34 friend snapshot and tracks online status,
presence and removals. When Quiz World sets its presence, RPCN friends
can see that the player is in the game. The NP Basic bridge queues guest
events for the original localized menus. Invitations and replies use
SendMessage (29) for NPWR00540_00 with a friend-only recipient check.
RPCS3 can show a message notification in addition to the game dialog.
Pack checks and rematches do not use this outbound social channel.

Tested on Windows with two accounts, one local player per client and
BCES00647 1.02 in Polish on one machine. Two recomps started a private
match. A recomp hosting RPCS3 also started a match. Declining on RPCS3
disabled inviting that friend again until the host recreated the lobby.
With RPCS3 hosting, cancelling left an existing invitation dialog visible,
but accepting it failed the game's permission check. A new invitation
allowed the recomp to join. The first round showed identical question and
answer order and a 250–0 score on both clients after two questions.
These checks do not establish server-side
access control against a third client or connectivity across separate NATs.

## Two-client matchmaking check (2026-12-27)

Two muted, offscreen Windows instances of BCES00647 1.02 (POL) ran on
one PC with separate writable runtimes, separate RPCN accounts and one
local player each. Both received tickets. Choosing Play Online, Start,
One in each instance put them in the same lobby without an invitation.
Both showed the same profiles, category selection, questions and answer
order. Alternating which player answered correctly gave 250–0 and then
250–250 on both clients. That public matchmaking test stopped during round one.
Separate networks were not tested.

### Play with matching custom packs (experimental)

Choose **Sign in and play** in the updated RPCN launcher. Pick the same
game language on both devices, then open **Play Online** in Quiz World.
The normal Start entry uses standard matchmaking without sending pack data.
Two updated clients with installed packs can instead choose the same option.

* **Shared packs** rotates through matching packs, one per round. This
  option appears with 1–16 compatible packs enabled in the game language.
* **Choose a pack** opens the same localized titles and descriptions used
  for offline play. Both players choose the same pack before selecting the
  local player count. Disabled packs are excluded from both modes.

After both players select their pack, the next menu offers **Start** for
public matchmaking and **Find friends online** for invitations. For a private
match the guest stays on this menu without selecting Start. The host chooses
Find friends online, selects the local player count, invites the guest and
chooses Friends only. Accept the invitation on the guest. The pack check
starts with the native lobby countdown, because the guest can arrive while
the host is still inviting players. The invitation itself contains no pack
metadata. An unmodified RPCS3 guest cannot play a custom pack this way.

Keep technical slot numbers and file names out of the player-facing menu.
The inventory fixture in `tests/round_policies.lua` checks that multiple
packs share one submenu and that each title selects the correct slot.

Choose the local player count and enter matchmaking a few seconds apart.
The Revival lobby is still public. The launcher never asks for the other
player's ID. With exactly two accounts in the contestant lobby, a pack
client tries to meet its counterpart in a temporary RPCN Matching2 room.
The alphabetically first account creates the two-seat room. The other
searches by protocol marker and a digest of the two normalized account
names, checks the owner and joins. The creator checks the joining account.
This room is searchable, not a secret or a private Revival game. Its owner
and search marker can be visible on RPCN. The marker contains no pack list.

Both sides use room unicast addressed to the verified member. There is
no direct RPCN SendMessage command in the pack handshake. A client outside that room does not
receive the handshake. The two launchers exchange mode, language and fresh
session values before sending offers. Each leaves the room after agreement
or failure. The common communication ID BCES00647_00 is a protocol namespace,
independent of the locally installed pack title. Other regions need testing.

The v3 launcher confirms both participants before refreshing the unlocked
native countdown. Players claim a buzzer before voting. A mismatch opens a
decision screen with shared titles, standard play and an exit. Both players
must vote for the same choice. A split vote prompts another decision within
the original 80 seconds (up to five votes). If a confirmed pair fails negotiation the game exits the custom lobby.
If RPCN cannot confirm a partner before the pack handshake (for example
when the other player uses RPCS3 or selected a normal match), the pack
player can explicitly choose Standard Game or Leave Lobby. A failed
discovery does not identify a particular emulator. The other player gets
no pack message. The normal countdown still runs. Choosing standard
clears the selection and restores retail round limits for this game.
The next explicit pack selection restores the two-player override.

Each side confirms the same ordered UUID and SHA-256 pairs and resolves them
to its own local slots for the network rounds. The adjacent BuzzPackMap
helper uses Studio relocation to normalize archive paths, metadata and script
references in a temporary copy. Content hashing includes media. If conversion
is unavailable only byte-identical archives can match. No files or credentials
are sent to the other player. With more than 16 enabled packs the selected
mode advertises only the requested pack. See [test coverage](online-pack-plan.md).

Use installed Studio archives under
`runtime/dev_hdd0/game/BCES00647/USRDIR/PACK0103/POLPACK0103.edat`
(adjust the language and number). Ambiguous slots and loose files in
`QuestionPacks` with runtime slot allocation are excluded. The optional
root file `PACK.UUID` contains an ASCII UUID. Older archives get a
deterministic UUIDv5 based on language and the named text resource.
That fallback can change when titles change and can coincide across
projects. The full digest is always required. The launcher checks local
files again after agreement. Keep the installation unchanged while playing.

The first PointBuilder category of a compatible Studio pack supplies the
network rounds. The pack design keeps five rounds even for two contestants.
Returning to standard matchmaking clears the agreement. Run `python tests/test_rpcn_packs.py` and the
Lua 5.1 fixture `tests/round_policies.lua` for offline checks.

### Playing with RPCS3

Use the normal online game on both clients. Leave the optional test seed
unset. In Quiz World EU 1.02 the retail sofa plan needs three contestants
for Bet It. Count individual contestants, including local players on each
sofa. With two contestants the order is Point Builder, Boiling Point,
Trigger Finger and Final Countdown. Lowering the global minimum to two
can leave a guest waiting after round three while the host goes on alone.

The launcher can have packs installed without changing this order. Only
the pack menu selects the separate five-round design. If both clients
vote to use disc content inside that lobby, the design stays in place
until they leave. The one-sided fallback before pairing uses retail
limits instead. The local multiplayer designs still allow two players.

### Rematch with RPCS3 (EU 1.02)

Choose Rematch on both results screens within about 20 seconds of each
other. Confirm the local profiles again. RPCS3 creates a private game on
Revival. The recomp waits up to 29 seconds for the world ID instead of
creating a competing lobby. It does not silently start a public search.
If the peer declines or times out, use Find New Players for a new search.

Quiz World sends a native NP Basic general message (NPWR00540_00, type 12)
with the Medius world ID. The launcher accepts only the previous opponent
from a two-console lobby, checks the embedded sender and discards malformed
or out-of-range IDs. It retains a recent announcement for up to 15 seconds
so RPCS3 may select Rematch first. The port sends no rematch messages via NP Basic.
If both standard clients are updated recomps, a temporary Matching2 room
confirms mutual participation before the normal paired world exchange.
This requires the matching launcher and game builds.

The Windows test used a muted RPCS3 instance and recomp on one PC with
separate RPCN accounts. RPCS3 sent a type 14 acknowledgement and then
a type 12 announcement. The recomp joined the advertised world. Both
clients showed the same two players and avatars at the next game intro.

### Character selection

On EU 1.02, if a saved local profile uses a character already confirmed
by the opponent, the port warns the player and redirects Ready to Edit.
Select another character and confirm the costume and buzzer. Only the
native editor changes the profile. Matching profile names are fine.
The selector also ignores the red button on a character already taken
by the other console. Scroll to another character to confirm normally.

If two consoles confirm the same character, the guest selects again
in the existing lobby. With RPCS3 the recomp always selects again,
including when it hosts. Only the affected seat returns to the picker.
Confirm the new character, outfit and sound before the countdown ends.
The remote profile is refreshed when the game starts.

After a late conflict in a standard lobby, the launchers check for
reselection support in a temporary two-member Matching2 room. The
recomp guest returns to the picker immediately. The host keeps its
choice once the other port confirms support. Without confirmation
within a few seconds the host yields too, as it would with RPCS3.
A pack agreement already confirms support. No invites are sent.

If a confirmed character conflict appears with 1–20 seconds remaining,
the recomp host broadcasts the original game's StartCountdown message
and restarts its own 60-second timer once. This requires an open lobby.
A guest does not initiate a reset. If RPCS3 hosts, the original deadline
still applies. A very late update can arrive after the lobby has locked.
Two Windows recomps both recorded 5 → 60 seconds. With the recomp hosting
RPCS3, the host reset at 16 seconds and both displayed 36 seconds after
the new selection.

Windows EU 1.02 POL checks with two muted clients on one PC covered
simultaneous confirmation on two recomps and an RPCS3 player taking
the recomp host's previously confirmed character. Both pairs entered
the game with matching lineups after reselection.

In the muted Windows test, both games finished four rounds and four more
in the rematch, agreeing on the winner. After the second result the
recomp opted in first and reached a third shared lobby. A separate
two-recomp test confirmed that repeated presses on a taken character
were ignored and choosing another character produced matching lineups.

### Rematches with two custom pack clients

Both players choose Rematch after the result screen, then confirm their local
profiles again. Leave both launchers running. The agreed players need the
updated game and RPCN launcher on each machine. The 1.02 adapter checks
the Unity method bindings at runtime. Disc 1.00 keeps the original rematch path.

Revival still creates and hosts the game. The first RPCN name in lowercase
ASCII order creates the rematch. The other player waits for the Medius
world ID through a new two-member Matching2 room with the previous peer.
The launcher limits this exchange to 25 seconds. The guest sets the native
rematch ID and takes the join transition after leaving the previous game.
The original create transition is restored when the leave state finishes.
There are no direct RPCN messages or manual account IDs. If a player
declines or times out, leave the waiting lobby and start a fresh search.

The game retains the local pack selection, discards the previous agreement
and negotiates UUIDs and digests again once both are in the new lobby.
The two local slots may differ. The question history is per match, so
questions can repeat across games. Custom pack negotiation requires two updated recomps.

Two muted Windows clients on one PC (BCES00647 1.02, POL) completed
five rounds, selected Rematch simultaneously and completed five more.
Hollywood QA resolved to local slots 103 and 107 in all ten rounds.
The clients agreed on 31 then 33 question texts in order, and both mixers
reported 64 Piper starts. One question recurred between games. Five video
questions played on both clients. Image 10300024 was blank on both as
described below. No separate-network or physical audio test was performed.

### Private lobby regression (Windows, EU 1.02, POL)

Two muted, offscreen clients on one PC selected Hollywood QA as slots
103 and 107. Both the derived UUID and normalized content hash matched.
The invited guest waited in character selection before the host finished
inviting. Discovery began on the countdown and succeeded on both sides.
Both clients finished five rounds, chose Rematch and completed another
five without reselecting the pack. Both resolved the same local slots on
every round and agreed on the winner. The narrator saw 41 then 47 matching
question texts in order, with 88 playback starts per client. Four texts
recurred across games. This was a muted test, not an audio quality check.

Afterwards the test accounts removed and re-established their RPCN friendship.
A new login confirmed membership and the launcher tracked offline → online →
offline. Cancelling an outgoing request and declining an incoming request
were covered by offline fixtures only.

### December multiplayer regression (Windows, EU 1.02, POL)

Two muted clients on one PC with no forced sofa seed played Hollywood QA
from slots 103 and 107 for two consecutive five-round games. The narrator
received 40 then 50 identical question texts in order on each side. Both
mixers recorded 90 starts. Selected still images and changing video frames
were checked visually. This does not establish full audio playback or that
every asset in the pack is correct.

A standard 2+1 game entered Bet It. After the single-player process stopped
abruptly, the other client removed that player and completed the remaining
rounds locally. Find New Players then matched the restarted client for a
2+2 game. Both clients completed five rounds, including Bet It. A client
in a mixed lobby also survived loss of the RPCS3 host and accepted a new
opponent. These tests cover process termination, not a physical network
outage or reconnecting to a match already in progress.

### Original game pack negotiation

On the same setup, start the first client's search a few seconds before
the second. Simultaneous searches once left each player waiting alone.
Check both profiles are in one lobby before interpreting the pack list.

The EU 1.02 Lua binding `SetAgreedPackListForNetworkGame` (0x1511a8)
passes a vector of 32-bit entries to the copy routine at 0x0f1c1c.
For this build, compare the source at network object offset 0x58 with
the destination at pack object offset 0x164. Read both clients again
after the countdown as the destination can be empty in the lobby.
These are local game state observations, not a packet capture.

All three matches started. Both clients agreed on the following IDs.

| First client | Second client | Both lists after countdown |
| --- | --- | --- |
| Base + 103 A | Base + 103 A | 100, 103 |
| Base + 103 A | Base only | 100 |
| Base + 103 A | Base + 103 B | 100, 103 |

Pack 103 was the custom Polish Hollywood QA pack. In the second test
the first client's source list changed from [100, 103] to [100] when
the other player joined. In the third test, B changed one question's
wording and rebuilt the round's HDR/HST files. Both archives retained
the same size, registration scripts and question IDs. Their SHA-256
prefixes were 7980ec7c56829a and 0a2e429dc10914.

The agreed list uses numeric pack IDs. Matching full archive hashes
or question text was not required. This does not exclude other checks
on metadata or prove that a custom question was drawn. For custom
matches, compare content versions separately before relying on an ID.

### Forced Hollywood QA round (Windows, EU 1.02, POL)

In two isolated clients, narrowing the agreed list to [103] alone led
back to the end-of-game menu after contestant selection. Registering
extra NetworkGame rounds on its own did not solve this. A diagnostic
run reported zero choices and zero next-round packages.

The successful test used the original disc scripts, a temporary copy
of 103 with extra NetworkGame registrations and a Lua fallback. Two
test registrations also used type 0 as on the disc. The automatic
selection still returned zero. On an empty selection the fallback
called `AddRoundChoice("103601")` for the newly registered PointBuilder
round (category 700, PACK0103, p103_owna). This produced one choice
and one package. The ID is specific to this fixture. Both clients
used the same test configuration. The original questions, answers,
media and categories were unchanged. This is not a shipped feature.

Both clients played an eight-question round. In order, the IDs were
10300027 (moving video), 10300011 and 10300001 (pictures), 10300055
(text), 10300013 and 10300024 (pictures), 10300048 (text) and
10300003 (picture). Both showed 250–250 after two and 500–500 after
four. Presentation timing differed slightly. The image for 10300024
was blank on both clients. It uses slot 14 in a legacy 15-frame sheet,
including slot 0, without the five read-ahead frames used by current
builders. The other four pictures appeared on both screens.

All 86 questions reference a silent RSF. Two independent Polish Piper
Gosia instances produced nonzero PCM for the same eight texts in order.
Both game mixers logged playback starts for all eight.
The output devices were muted, so this does not verify audible quality,
film sound or completion of each utterance. Later rounds and mixed
clients are unverified. No MyBuzz service changes were used.

In a targeted repeat, both clients used the same last picture and
question text in every test slot. Repacking the 15 original frames
unchanged with five trailing frames restored the image on both clients.
This repeat also reached PointBuilder with the explicit choice and
without changing any registered round types to 0.

## MyBuzz language observations

Windows, BCES00647 1.02, Polish game data (`POL`), Buzz's Choice for
two to four players. Checked the game's normal requests and response field
names in a temporary diagnostic build. No request parameters were changed.

- The first service configuration request used `languageID=18` before
  the UCQ locale table was available. Its numbering is unconfirmed.
  The server then provided UCQ mappings including POL=9, ITA=5 and ESP=7.
  Subsequent requests with a language parameter used `languageID=9`.
- The list request sent `Accept-Language: pl` and query parameters `list`
  and `agecat`. No explicit `languageID` appeared in that query.
- The SVML list used `MYBUZZ_V1` entries with `type`, `name`, `quizid`,
  `filename`, `description`, `author`, `playcount`, `agecat`, `rating`,
  `userrating` and `difficulty`.
- All 50 file requests carried the same Polish language header and query
  fields `agecat`, `fileID`, `fileNameBeginsWith` and `fileTypeID`.
  Each XML response contained a round with questions and answers.
  Neither the list entries nor those XML elements had a language field.

### List language experiment (2026-12-27)

Tested Windows Vulkan build 08732a7 with local RPCN changes, BCES00647
1.02 and POL, muted with no game window. Selecting Knowledge > All quizzes
in the signed-in client yielded 50 XML files. The game used
`quizzes.jsp?list=category&categoryId=Knowledge&agecat=7`.

Compared public GET responses separately without session cookies, keeping
`Accept-Language: pl` and `agecat=7` constant. Appending `&languageID=9`
produced the same 50 Knowledge entries, including order and metadata.
A control with `languageID=7` also returned the same entries. For
`list=quick` (Buzz's Choice) the lists varied and 13 of 50 IDs overlapped
in the measured pair. Neither mode restricted results to Polish.

Lingua 2.2.0 classified the combined question text of each file locally.
No file was classified as Polish in either pair (112 distinct files).
The Polish quick request included 49 quizzes classified as other languages
and one uncertain result. These are sample estimates. They do not measure
the full catalogue or establish how the server handles authenticated
requests with the added parameter. No query rewrite ships with the game.

A local filter would need a way to handle insufficient matches before
round selection. A filtered list on the server before the 50 returned
items are selected would avoid this limitation.

### Signed-in Quiz World language check (2026-12-27)

Tested BCES00647 1.02 on Windows in the local 08732a7 recompile with
RPCN changes and in RPCS3 0.0.44-20783 (127867be). Used the same RPCN
account, four fresh game launches and isolated copies of the game settings.
The recompile ran offscreen. RPCS3 used a window on a separate inactive
desktop. Audio was muted in both clients.

For each client select POL (index 2) or CZE (index 4) and follow MyBuzz,
By topic, Knowledge, All quizzes, two to four players. Compare only the
request for `list=category&categoryId=Knowledge&agecat=7` and its downloads.
Record the ordered quiz IDs and compare cookie continuity within each run.
Do not publish raw network traces, cookie values, credentials or tickets.

| Client | Game | Initial languageID | Properties and landing languageID | Accept-Language | List IDs matching Polish baseline | XML downloads with same AcctName |
| --- | --- | --- | --- | --- | --- | --- |
| Recompile | POL | 18 | 9 | pl | 50/50 | 50/50 |
| RPCS3 | POL | 18 | 9 | pl | 50/50 | 50/50 |
| Recompile | CZE | 4 | 16 | ko | 50/50 | 50/50 |
| RPCS3 | CZE | 4 | 16 | ko | 50/50 | 50/50 |

Both clients sent the same cookie name, `AcctName`, starting at
`localeData_2009.jsp` after the ticket login. The value stayed constant
through the category and quiz lists and the XML requests in each run.
The login exchange on port 10061 was encrypted. We did not examine its
Set-Cookie response. An account-name cookie alone does not establish
whether the server persists a language preference.

The category list request omitted languageID in every run. A separate
public request without cookies returned the same 50 IDs in the same order.
The unexpected Czech header (`ko` instead of `cs`) also occurs on RPCS3.
These observations concern one category, version, account and time window.
They provide no evidence that the recompile drops cookies or that changing
the game language filters this list.

### Quiz TV 1.20 comparison (2026-12-27)

Tested Polish Special Edition BCES00305 with the official 01.20 patch
in an isolated Windows RPCS3 0.0.44-20783 (127867be) instance, headless
with Null audio/video and volume zero. RPCS3 reported APP_VER 01.20
and requested an RPCN ticket for EP9000-BCES00098_00. During startup
the client contacted ports 10071, 10075 and 10060. The request used
`Accept-Language: pl`. Revival advertised `localeDataURI` (localeData.jsp)
and `ucqStartPageURI` (usercreated/start.jsp) alongside Quiz World links.

The initial comparison used public GETs following the older menu links
from that configuration.
Under `usercreated/`, follow start.jsp, browse.jsp, channel.jsp with
`channel=Knowledge`, then quizlist.jsp with the same channel and a sort.
Keep `agecat=7` constant. Compare no languageID, POL=9 and ESP=7 with
a Polish header, then ESP=7 with a Spanish header.

- Switching languageID changed the subcategory labels even with a fixed
  header. Within each sort (recent, popular, rating), all four variants
  returned identical ordered lists of 50 quiz IDs.
- hopper.jsp returned the same set of 183 IDs in different orders with
  no languageID, 9 and 7. The list and XML lacked a quiz language field.
- A Polish quiz ("Wielki Test Wiedzy o UG") was absent from recent,
  24th in popular and 19th in rating. The first three popular quizzes
  with POL selected had English question text. Quiz World's best list
  contained the Polish quiz. Its filename matched the Quiz TV quizid,
  and all ten question texts matched across the two XML download paths.

A follow-up in the signed-in Polish game confirmed that the same
`AcctName` cookie and `Accept-Language: pl` went to all four menu pages.
Quiz TV sent `languageID=9` on browse, channel and quizlist, including
all three Knowledge sorts. Each signed-in list matched all 50 IDs in
order from fresh public requests with the Polish header and languageID
omitted, 9 or 7. The Polish quiz was then 18th in rating and still 24th
in popular. Only the public requests varied the language parameter.

These results do not justify switching the Quiz World request to the
older route for language filtering. The larger hopper list could supply
candidates for local language detection. Counts and ranks can change.

## Development checks

Run `python tests/test_rpcn.py` for offline protocol fixtures. To exercise
the native adapter too, compile tests/rpcn-bridge-test.cpp with the generated
game's include paths and C++20 flags as a standalone console executable.
Set BUZZ_RPCN_TEST to its absolute path for the same test command. The
integration test uses local sockets, private pipes and a memory fixture.
It checks the guest DNS result, simulated DME datagrams, NP events, ticket transfer, size queries,
field extraction, truncation and the transition to offline after a malformed
reply. No fixture is sent outside the machine.

Protocol references include the [RPCS3 client](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/NP/rpcn_client.cpp),
[command IDs](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/NP/rpcn_types.h),
[account dialog](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/rpcs3qt/rpcn_settings_dialog.cpp)
and [ticket handling](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/NP/np_handler.cpp).
