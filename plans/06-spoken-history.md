# 06 — Keep a private history of what was spoken

**Goal:** Let the user check what `say_something` said and when, even after restarting. This is a local activity history, not a diagnostic log or an archive of submitted context.

## Build

1. Add opt-in `[history]` config with `enabled = false` by default and a configurable `retention_days` (default 30). Disabling history stops new recording; existing entries remain readable until they expire or the user clears them. Store history in the private SQLite state database, separate from pending items.
2. Record the exact final text sent to TTS and a wall-clock UTC completion timestamp once the backend reports successful playback. Extend the existing Blood queue adapter with one transaction that inserts the history entry and acknowledges the delivered queue IDs; do not add a separate store or second commit. Do not record source pushes, prompts, drafts, or failed and cancelled attempts. If a backend partially speaks before failing, or the process crashes after playback but before commit, the history can miss that audio and the batch can replay; document that it tracks confirmed deliveries, not what the user necessarily heard.
3. Add `say_something history` to show recent deliveries newest first, with timestamps including an explicit time zone. Default to 20 entries; accept `history --limit N` from 1 to 100 inclusive. `history --clear` deletes stored history without touching queued messages. Escape terminal control characters on display. At read time and during normal worker upkeep, including when recording is disabled, expire entries completed at or before `now_utc - retention_days × 24 hours`; require a positive retention value and reject out-of-range values. Keep message bodies out of `status` and routine logs. Document that clearing history is not secure erasure of backups or disk remnants.
4. Upgrade existing state in place without dropping, reordering, or consuming pending entries. Use a fixture produced with the previous schema to verify that a fresh process opens and upgrades it and that the worker can still deliver the original pending IDs.

## Acceptance / handoff

- **Automated:** Deliver a briefing through a fake speaker with history enabled and reopen the database. Check the stored text and completion timestamp against the exact TTS input, and verify safe terminal output. With history off, no entry is written. Test failed and cancelled playback, atomic rollback on database transaction failure, ordering, limit and retention boundaries, clearing without altering the queue, and the previous-schema fixture.
- **Live:** During an end-to-end run with a configured provider, compare the spoken recap with the history entry and verify that no history appears for batches still waiting on presence or connectivity.
