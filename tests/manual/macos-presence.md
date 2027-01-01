# macOS presence observations

These observations are not an automatic-delivery acceptance or a guarantee of
platform behavior. The application must continue to treat unknown presence as
unsafe. The probe in `tools/macos-presence-probe.c` only prints coarse signals;
it does not enable speech or record input.

## 2026-12-31 — lock-key observation

- **Host:** macOS 26.6.2 (25G83), arm64, user graphical session.
- **Method:** User ran the two-second observation-only probe and performed a
  lock/unlock check. This was one run, not a reliability or latency test.
- **Observed:** Samples 0–17 reported `lock_key absent`; samples 18–19 reported
  `lock_key true`; samples 20–25 reported `lock_key absent` again. Session-user
  and console-user matches were `yes`, `on_console` and `login_done` were
  `true`, and idle was `under_2m` throughout. The exact lock and unlock sample
  boundaries were not independently timestamped.
- **Interpretation:** The undocumented `CGSSessionScreenIsLocked` key changed
  during this check. An absent key is not evidence of an unlocked session;
  other session and recent-input signals did not themselves distinguish the
  observed intervals. These observations do not establish a safe presence gate.
- **Not run:** Separate fresh-start-while-locked, idle-threshold, sleep/resume,
  fast-user-switch, remote/headless, notification-loss, and repeated transition
  checks. Local speech completion and in-flight audio cancellation were not
  tested in this run.

## 2027-01-01 — lock/unlock notifications

- **Host:** macOS 26.6.2 (25G83), arm64, user graphical session.
- **Method:** User ran `tools/macos-presence-events.m` and performed one
  lock/unlock sequence.
- **Observed:** `screen_locked_notification` at 13.148 seconds and
  `screen_unlocked_notification` at 19.348 seconds after the probe started.
- **Limitations:** The notification names are undocumented. This single run
  does not establish initial lock state, delivery reliability, event timing
  relative to the actual transition, or behavior across sleep/resume, session
  switches, headless operation, or missed notifications. It is not evidence
  sufficient to enable automatic delivery.

## 2027-01-01 — configured worker remains blocked

- **Host:** macOS 26.6.2 (25G83), arm64, with temporary XDG paths, a synthetic
  receipt, a synthetic OpenRouter model and credential, and a sandbox denying
  network operations.
- **Observed:** The worker remained running; `status` reported one pending ID
  and `presence_unknown,playback_unverified`. Worker and status output did not
  contain the synthetic receipt or credential. The receipt remained pending.
- **Limitations:** This did not submit a provider request or establish provider
  interoperability, speech, presence support, or delivery acknowledgement.
  The sandbox prevented network operations; this check does not itself prove
  that no network operation was attempted.

## 2026-12-31 — isolated blocked-worker check

- **Host:** macOS 26.6.2 (25G83), arm64. Queue and config used isolated temporary
  XDG paths with a synthetic receipt; the user's normal queue was not used.
- **Observed:** The manually started worker stayed running and `status` reported
  `presence_away,playback_unverified`, a recent heartbeat, and the synthetic
  pending ID. Neither worker nor status output contained the receipt text.
- **Singleton:** A discard with a different `HOME`, and another worker with
  different `HOME` and XDG paths, were rejected while the first worker held the
  per-user lock. The receipt remained pending.
- **Limitations:** The worker was stopped after this isolated check. This did
  not exercise a lock/unlock transition, playback, cancellation, provider calls,
  reboot, or delivery acknowledgement. `presence_away` is a negative-only
  classification and does not establish a supported presence gate.
