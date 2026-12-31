# say_something: Blood tracer-bullet roadmap

**Target experience:** Multiple callers send updates during the day. After a configurable 1–15 minute collection window, and only when the desktop user is present, `say_something` speaks a short, accurate update. If the user was away, it speaks when they return, accounting for newer information that superseded earlier updates. A large backlog is delivered in short pages with a pause between them. The queue survives reboot. An explicitly configured cloud provider summarizes the updates; speech stays on the machine.

## Implementation order

Delegate one numbered increment at a time to `blood-implementer`, in order (including 04a/04b and 05a/05b/05c). State the behavior and scope in the assignment. Each increment ends in an observable native CLI path; keep it working while adding the next. Do not implement later slices in anticipation. The implementer can choose and document reversible defaults such as byte caps, polling intervals, and retry delays where the plans leave them open.

Each handoff reports two gates separately:

- **Implementation:** Use the version pinned in [`package.blood`](../package.blood). After dependency setup, run `blood check`, `blood lint`, `blood test`, and a native `blood build` with `BLOOD_OFFLINE=1` as documented in [AGENTS.md](../AGENTS.md). Smoke-test the built CLI with test doubles or isolated state as appropriate. Report the compiler version, checks, and any blockers. Automated checks must not require audio, a graphical session, network access, credentials, or real user data.
- **Live acceptance:** Record each check as passed, failed, or not run, with the OS, desktop/session, backend, provider/model where relevant, and any limitations. The parent coordinates live checks with someone who has the hardware and credentials. An unavailable live check does not stop the next implementation handoff; it does block the corresponding support claim. A live failure that contradicts a required behavior must be resolved before relying on that behavior. Target macOS first. No Linux desktop is currently available for live verification; keep Linux automatic delivery fail-closed until an exact desktop/session/backend combination is verified. Cross-platform release acceptance stays open until then.

| Slice | Observable result |
| --- | --- |
| [01 — Local speech](01-local-speech.md) | One command speaks one message on macOS or Linux. |
| [02 — Durable batching](02-durable-batching.md) | Multiple independent callers leave a persistent batch that can be inspected without speaking. |
| [03 — Presence-gated delivery](03-presence-gated-delivery.md) | A per-user worker speaks queued updates only when the same desktop user is present. |
| [04 — Cloud summarization](04-cloud-summarization.md) | OpenRouter, then direct Anthropic/Claude, produces spoken summaries through local TTS. |
| [05 — Accurate, configurable briefings](05-accurate-briefings.md) | The worker speaks a factual recap, then handles larger backlogs, then supports a chosen persona. |
| [06 — Spoken history](06-spoken-history.md) | The user can opt in to a private, timestamped history of what the worker spoke. |
| [07 — Daily-use release](07-daily-use-release.md) | The worker starts with the desktop session, resumes after reboot, and has documented platform and connectivity checks. |

## Shared decisions

- **Cloud summaries, local speech and state.** Only the worker contacts the configured provider for summarization. Pushes remain durable when offline, and delivery waits for connectivity and presence. No automatic provider fallback, telemetry, or remote TTS.
- **Fail silent on unknown presence.** Being logged in is not enough: require a local, active, unlocked desktop session with recent input. Missing, stale, or contradictory signals leave updates pending. Automatic delivery also requires verified playback completion and cancellation. Do Not Disturb integration is out of scope for v1; the presence gate does not imply the user wants to be interrupted.
- **Window starts at the oldest pending push.** Later pushes do not reset the timer. When it expires while the user is away, keep collecting; on return, process the eligible backlog. Recheck presence and the batch snapshot before each page. Leave undelivered IDs pending; never acknowledge entries merely because they were included in a prompt.
- **One user, one worker, many producers.** Respect `XDG_CONFIG_HOME` and `XDG_STATE_HOME` on both platforms; default to `~/.config/say_something/` and `~/.local/state/say_something/`. Treat submitted text and generated summaries as private. Keep them out of routine logs.
- **Persona is a user-editable system prompt, not a voice.** Define and select named personas in local config. Their prompts can guide what to emphasize in a summary and how to communicate it; they cannot override factual accuracy or required coverage. The local speech backend controls sound.
- **Blood at the core, native adapters only where needed.** Prefer typed effects with fake providers for OS, time, and transport tests. Check the pinned platform APIs at the start of the slice that needs them; use small reviewed native adapters for missing contracts. Lock package dependencies and grant only the capabilities they need. Don't treat a compiler or library claim as live evidence of durability, cancellation, or desktop support.

**Done means:** While offline and unlocked, push synthetic updates from separate processes, including a failure followed by a matching recovery and an unrelated ongoing issue. Lock before the window expires; nothing speaks. Reboot with the backlog intact. Return to an unlocked, active session while still offline and verify silence, then restore connectivity. Hear one short briefing that reports the recovery correctly, retains the unrelated issue, and uses the configured persona. Run this on macOS and at least one verified Linux desktop/session combination before making a cross-platform release claim.
