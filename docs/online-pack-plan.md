# Online pack play • proposed design

The [v3 prototype](rpcn.md) supports two consenting recompiled clients.
The release checks below still apply to other configurations.

## Player contract

Standard matchmaking sends no pack probes. Shared packs means at least one mutually usable pack. Choose a pack means that exact edition. Never start a different mode silently. Keep the existing public matchmaking pool visible to players as public. Do not promise private rooms or matching by pack.

Use localized titles and descriptions from installed resources. Never show slots, UUIDs, hashes or protocol messages. Keep each side's local player count and character choices through a retry when the lobby permits it.

## Rollout gates

1. **Protect the start.** Instrument the host and guest paths before ready, countdown, forced expiry and round choice. Verify a supported way to withhold readiness or leave cleanly on both sides, including a stock host. Do not pause a local clock or block the game thread. If the countdown cannot be held, reserve a measured safety margin to exit via the normal leave path. Disable custom matchmaking on profiles where safe exit cannot be verified.
2. **Avoid unsolicited notifications.** The previous direct RPCN message could trigger a generic RPCS3 overlay even before game filtering. Investigate existing lobby capability metadata with the Revival maintainer. Require a verified, backwards-compatible opt-in signal from both endpoints before direct probes in public rooms. If unavailable, keep automatic public probes out of the release. Use an explicitly paired test session or a separate opt-in rendezvous service. No automatic retries to unknown accounts.
3. **Carry state in both directions.** Replace the success-only pipe reply with versioned events containing a local attempt ID, roster generation, state, reason and agreed slots when applicable. Use one TLS reader, dispatch RPCN replies by request ID and handle incoming offers while hashing. Keep tickets responsive. Cancel on leave, changed roster, mode, language or inventory, and discard late messages. Keep negotiated state scoped to a single match.
4. **Compare choices.** Validate two distinct authenticated clients, protocol, game compatibility and language. With consent, exchange scoped pack identities. Compare UUID, archive SHA-256, runtime slot and usable round resources. Distinguish differing choices from missing content using a targeted availability check. A timeout only means no confirmation. Never send archives, local paths or account secrets. Do not trust remote display strings. Derive local titles from known IDs. Cap sizes and requests. More than 16 eligible packs needs paging or a visible limit.
5. **Resolve in the lobby.** Display a localized nonblocking status alongside the real countdown. Keep standard players on the original path. Show the common count or agreed title. On disagreement offer a common selection, an explicit switch to standard or leave. A missing pack cannot be inferred from silence. If the other client cannot participate, offer leave or local consent to a stock session when safe. Never imply that a stock player approved a custom plan.
6. **Commit once.** The host proposes a canonical plan including roster, mode, language, slots, versions and round order. Each client validates and acknowledges the same plan digest. Require both approvals for a changed mode or reduced selection. Start only after confirmation and the native readiness checks. Revalidate before round one. A failed round lookup must abort cleanly instead of invoking stock selection. Freeze the plan across rounds. On disconnect or changed files stop custom play and report why.
7. **Release checks.** Exercise both host directions on separate machines and accounts, including RPCS3 with notifications enabled. Check silent standard play, no probe to unknown clients, matching selected and shared packs, disjoint choices, different hashes or slots, disabled packs, no packs, language mismatch, delayed or dropped acknowledgements, third client, leave/rejoin, late join, timeout, rematch and a full five-round game. Verify localized text at small resolutions, all supported profiles and desktop platforms. Document unavailable coverage and keep Android out until RPCN is available there.

## Visibility

The original prototype used [RPCN SendMessage](https://github.com/RipleyTom/rpcn/blob/master/src/server/client/cmd_misc.rs) for custom metadata. [RPCS3 queues a message overlay before checking the game's handler](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/NP/np_handler.cpp#L1326-L1355). [The client also processes message data in its log path](https://github.com/RPCS3/rpcs3/blob/master/rpcs3/Emu/NP/rpcn_client.cpp#L3043-L3069). This is separate from Revival's normal lobby and gameplay traffic. Server retention was not verified.

## Prototype observations for gates 1 and 2

* A public lobby starts the native timer independently of the Lua host
  message used by the friend path. A Windows EU 1.02 Polish diagnostic
  build refreshed ContestantSelection.StartCountdown on both verified
  clients for 75 seconds. The host still reported an unlocked lobby at
  69 seconds, then locked at 135 seconds. Both reached round one with
  the agreed pack. This refreshes the full 60 seconds. It does not
  preserve the original remaining duration or stop the service timer.
* The experimental launcher now uses [Matching2 room operations](https://github.com/RipleyTom/rpcn/blob/master/src/server/client/cmd_room.rs)
  for discovery and unicast. It never uses direct account messages for
  discovery or offers. A verified endpoint implies protocol participation,
  not proof of a particular executable. No reply is inconclusive.
* In the negative live test the other account was connected to RPCN but
  did not join Matching2. It received zero frames during either role of
  discovery. Both sessions answered a network-time request afterwards.
  RPCS3's UI was not exercised. This does not test a different user
  explicitly joining the temporary room.
* Two muted Windows clients on separate accounts selected different titles
  and tested a missing title. The latter agreed on Hollywood QA in slots
  103 and 107. Both played the same first question, video and narration
  event. A subsequent five-round test on Windows with the same slots
  reached the rematch menu on both clients after a guest win. All 30
  question texts matched and each mixer started all 30 voice clips.
  Six starts were in Bet It. Its stake prompt shares the question tab,
  so withdrawing that prompt must preserve the prepared narration.
* In the failing guest-win case the host entered round selection while
  the guest waited for the rematch name. RoundEnd now treats a completed
  FinalCountdown as terminal for an agreed pair. The retest logged
  `finish/paired` on the host and `finish/native` on the guest.
  Winner selection and score calculation stay with the game.
* The known missing last picture in the old Hollywood QA archive
  (question 10300024) appeared as a blank on both sides. See [the
  archive notes](rpcn.md). Separate PCs, mixed stock hosts, audible
  playback quality, playing the rematch and friend lobbies remain unverified.
