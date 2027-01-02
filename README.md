# say_something

A Blood CLI for durable batching of context updates. It accepts updates into a private local queue. The background `worker` remains fail-closed because macOS presence cannot currently prove an unlocked session. On macOS, `deliver` offers a deliberate foreground, one-page path: it requires a terminal confirmation naming the selected provider/model and receipt count, uses the native speaker, and still aborts on definite locked/idle evidence. It treats that explicit action—not the unverified presence probe—as authorization when presence is otherwise unknown. Automatic delivery remains disabled. Start with the [tracer-bullet roadmap](plans/README.md).

## Blood development

The project pins [Blood 0.0.28](https://github.com/anomalyco/blood/releases/tag/v0.0.28) in `package.blood`. Blood is pre-alpha; use the pinned version rather than upgrading it as part of a feature. Upstream's prebuilt tools support Apple Silicon macOS 15+ with Xcode Command Line Tools and supported x86-64/arm64 Linux hosts with glibc 2.27+ and Clang 16+. The native OpenRouter adapter also needs system libcurl headers and library (provided by the macOS SDK or a Linux libcurl development package). See the [upstream host requirements](https://github.com/anomalyco/blood/tree/v0.0.28#get-started). These are compiler requirements, not claims that automatic speech works on those desktops.

If you already have Blood on your `PATH`, run `blood toolchain install 0.0.28`. For a first install, download the versioned upstream installer to a private temporary directory, review it, then run it:

```sh
install_dir=$(mktemp -d "${TMPDIR:-/tmp}/say-something-blood.XXXXXX")
curl -q --proto '=https' -fsSL \
  https://raw.githubusercontent.com/anomalyco/blood/v0.0.28/tools/install/install.sh \
  -o "$install_dir/install.sh"
```

```sh
sh "$install_dir/install.sh" --repo anomalyco/blood --version 0.0.28
export PATH="$HOME/.blood/bin:$PATH"
blood --version
```

From the repository root (the pinned first-party `bsqlite` and `toml` packages are locked):

```sh
export BLOOD_OFFLINE=1
blood check
blood lint
blood test
mkdir -p build
blood build -o build/say_something
./build/say_something push "your build passed"
./build/say_something status
```

`push` stores one update durably and returns quietly; it never launches TTS. For example:

```sh
blood run -- push "your build passed"
printf '%s\n' "a message from standard input" | build/say_something push --stdin
build/say_something push --source ci --key main-linux "the test suite passed"
build/say_something status
```

Messages are limited to **16,384 UTF-8 bytes**. `--source` and `--key` must be supplied together
and are each limited to 128 UTF-8 bytes. The complete queue is bounded to 1,000 receipts and 1 MiB
of body plus metadata; a full queue or failed commit is an error, never a successful drop. The pair
is stored as metadata and does not deduplicate messages. IDs are assigned by the database in the
write transaction, and receipt timestamps are UTC Unix nanoseconds.

The batch window is read from `config.toml` under the user's config directory:

```toml
batch_window_minutes = 5
```

The same local file may select `persona = "neutral"` (the default), `"jarvis"`, or
`"gilded_age_butler"`. A custom persona can be defined with a multiline `system_prompt`:

```toml
persona = "mission_control"

[personas.mission_control]
system_prompt = """
Lead with unresolved blockers that need attention. Then mention meaningful recoveries.
Use short, calm sentences.
"""
```

Persona names are limited to 64 ASCII letters, digits, `_`, or `-`; preset names are reserved. A
custom prompt must be non-empty and at most 4,096 UTF-8 bytes. Config files are bounded to 32 KiB;
an unknown selected name or invalid selected prompt makes config invalid. Persona prompts guide tone
and ordering only: fixed application rules take precedence, caller data remains a separate data
payload, and presentation accepts only validated group ordering/style choices. Rendering uses the
existing fact claims and fixed status labels, validates exact coverage, and does not accept a free-text
rewrite. Voice is not a persona setting and remains a separate local speech-backend concern. `push`
has no persona option and cannot select or modify the configured persona.

It defaults to 5 minutes and accepts only integers from 1 through 15. The configured interval
starts with the oldest pending receipt and later pushes do not reset it. `status` reports the pending
count, a wall-clock estimate, a content-free block reason and affected receipt IDs; it never prints
message bodies. `status --ids` lists pending IDs in receipt order without bodies or caller metadata.
The same config may set `idle_threshold_minutes = 2` (default 2; valid range 1–15). The manually
invoked `worker` stays running and polls once per second. Its macOS session, console-user, login, and
input-idle signals can report only definite negative evidence; missing or contradictory signals
remain unknown. An absent undocumented lock key never proves the screen unlocked; an explicitly
boolean `true` from that field is used only as negative locked evidence. The system presence provider
never reports `Present`. The background `worker` therefore cannot reach either provider, start
`MacSaySpeaker`, or acknowledge work. The separate macOS `deliver` command requires an interactive
terminal and the exact phrase `SEND AND SPEAK`; it presents the selected provider/model, receipt count,
and a warning that all pending text and metadata will be sent and one page spoken immediately,
bypassing the collection window. It sends nothing if standard input or output is not a terminal, the
user declines, the session is definitely away/locked, or the speech backend is unavailable. This
explicit confirmation authorizes the foreground attempt when OS presence is unknown; it does not make
the automatic presence gate reliable.
The oldest receipt keeps its in-memory monotonic deadline across polling ticks; restart recomputes
eligibility from the stored receipt time. When empty, the worker clears its blockage record and sleeps.
Unresolved cleanup-terminal records are the exception: they remain latched and monitored even if the
queue is empty. History upkeep expires at most 256 rows per transaction, even when history recording
is disabled. After a full batch, the worker schedules another bounded pass one second later and keeps
doing so until caught up; once caught up, routine upkeep returns to an hourly cadence. A manual history
read expires all applicable rows in its transaction. Stop
the manually invoked worker with Ctrl-C; the OS releases its singleton lock when the process exits.
`status` reads the private SQLite blockage record, which contains only a bounded reason, heartbeat
timestamp, and up to 16 pending IDs—never bodies or caller metadata. It intersects those IDs with the
current queue. It writes immediately when the reason or affected IDs change, and otherwise refreshes
every two seconds using the monotonic clock. A heartbeat newer than five seconds is reported as
“recent (running not proven)”; an older or future-dated record is explicitly stale, not permission to
deliver. No record means no worker blockage has been published.
`discard ID...` transactionally removes only selected pending receipts; if any ID is missing or
duplicated, it removes none. It takes the same per-effective-UID singleton lock as `worker`; if that
lock is held, discard reports that the worker must be stopped and changes nothing. The worker lock is
under `/tmp/say_something-worker-UID/`, independent of `HOME` and XDG overrides. This is an
app-created per-effective-UID private directory on the shared temporary filesystem (the pinned API
does not expose an OS-created per-UID runtime-directory lookup here). It must be owned by that UID and
exactly mode `0700`; the only file in it is the persistent OS lock sentinel
`/tmp/say_something-worker-UID/.worker.lock.lock`, a regular `0600` file verified for the same owner
before locking. A stale or pre-created path with another owner, unsafe
mode, or symlink fails closed; the app never removes the persistent lock sentinel. No queue or other
product state is stored there. The manually invoked background worker holds the per-UID lock until
stopped, retries status polling without speaking, and never removes pending work. Presence is
only diagnostic: the undocumented lock field is not enough to prove unlock, and no supported
combination has live-verified presence transitions or audio cancellation. The background worker does
not run the deterministic test driver or attempt playback. A
future-dated receipt's standalone estimate is no more than one full configured window away; a future
worker can recompute that wait after restart.

## Immediate manual delivery (macOS, experimental)

With an explicit `[model] provider = "openrouter"` or `"anthropic"` selection and the matching key
available in the current process environment, run `say_something deliver` in an interactive terminal.
The command shows the provider/model and pending receipt count, explains that all current pending text
and metadata will be submitted and one page spoken immediately, and requires the exact response
`SEND AND SPEAK`. It refuses non-terminal stdin/stdout, a declined prompt, definite away/locked or
idle evidence, and an unavailable speaker. It uses the existing bounded reconciliation, freshness,
page, playback, and exact acknowledgement path, but delivers at most one page per invocation; invoke
again to confirm another page. This is an explicit immediate action and bypasses the configured batch
window. Do not put it in a service, script, or login item.

This is a pragmatic foreground path, not a replacement for a verified presence adapter. When OS
presence is unknown, the explicit typed confirmation authorizes the one-page attempt. During playback,
the command still cancels on definite away evidence, but the lock signal is undocumented and may be
missing; do not treat this mode as safe unattended delivery. The background `worker` remains hard-
fail-closed and does not send requests or speak. The integrated `deliver` path has deterministic fake
coverage, but its live provider, audio, cancellation, and acknowledgement behavior is not yet accepted.

`briefing_too_large` is terminal for the affected head: stop the worker, use `discard ID...` on that
receipt, then restart. `retry_exhausted` stops attempts for the current worker process; fix the
underlying setup and restart to retry. `provider_setup_invalid`, `provider_authentication_rejected`,
and `provider_model_rejected` stop provider attempts for the current worker; fix the selected model or
worker credential and restart. `provider_request_too_large` means a bounded chunk or global
reconciliation request could not fit; the affected cutoff remains pending. Explicitly discard only
unhandleable IDs (or reduce the pending set), then restart to recompute. `provider_output_invalid` is published only after bounded
invalid/incomplete-output attempts; restart to retry. `freshness_unstable` means matching updates kept
changing while every remaining candidate page was stale; it lists IDs in stale complete-pair groups
and matching arrivals (up to the existing 16-ID diagnostic cap). Those groups remain pending;
independently validated groups may already have progressed. Stop and restart to recompute from pending
entries. These reasons never print configuration values, credentials,
request text, response text, or provider errors.
`child_unreaped` and `cancel_cleanup_failed` remain latched across worker restarts; verify no child is
left running before `worker --reset-terminal`. That command only clears a terminal diagnostic—it does
not establish presence or enable playback. These terminal paths retain pending IDs and never
acknowledge or discard them automatically.

For a manual macOS investigation, the observation-only probe can be built and run in the
graphical session:

```sh
mkdir -p build
clang -std=c11 -Wall -Wextra -Werror tools/macos-presence-probe.c \
  -framework CoreGraphics -framework SystemConfiguration -framework CoreFoundation \
  -o build/macos-presence-probe
./build/macos-presence-probe
```

It prints only coarse session-user/console-user matches, session flags, an undocumented lock-key
observation, and an input-idle bucket. It does not record keystrokes or enable speech. Lock the
screen, wait several seconds, unlock, and stop the probe with Ctrl-C to compare observations. An
absent lock key does **not** establish that the session is unlocked; these observations alone do
not authorize automatic delivery. The probe stops after two minutes.

To observe lock/unlock and session notifications separately:

```sh
clang -fobjc-arc -Wall -Wextra -Werror tools/macos-presence-events.m \
  -framework Foundation -framework AppKit -o build/macos-presence-events
./build/macos-presence-events
```

It prints fixed event labels and elapsed time, not event contents. The lock/unlock notification
names are undocumented and events may be delayed or missing; neither receiving an unlock event nor
the absence of a lock event by itself proves the user is present. It also stops after two minutes.

State lives in `$XDG_STATE_HOME/say_something/queue.sqlite` (default
`~/.local/state/say_something/queue.sqlite`); configuration lives in
`$XDG_CONFIG_HOME/say_something/config.toml` (default `~/.config/say_something/config.toml`). The
application creates its own directories with mode `0700`; on POSIX it creates/restricts the main
database and persistent writer-lock sentinel to `0600`. Existing database, lock, journal, WAL, and
SHM files are tightened before opening the queue. `bsqlite` derives newly created journal/WAL/SHM
permissions from the `0600` main database, so they remain owner-only too. All files stay inside
that private directory, and the application fails closed if the configured state path or file
permissions cannot be secured.
There is no shared-temporary-directory fallback. Blood 0.0.28's first-party `bsqlite` 0.1.0 is
locked in `package.lock`; writes use `BEGIN IMMEDIATE`, rollback-journal mode, `synchronous=FULL`,
and `fullfsync=ON`. Its writer commit flushes the journal/database and parent directory; an
additional per-queue lock serializes producers and snapshots, waiting at most three seconds before
reporting a content-free failure. Receipt content is bound as SQL parameters.

## Spoken history (opt-in, worker-integrated but production fail-closed)

The local config may contain:

```toml
[history]
enabled = false
retention_days = 30
```

`enabled` defaults to `false`; `retention_days` defaults to 30 and accepts integers from 1 through
36,500. Disabling recording does not hide unexpired prior entries. `say_something history` shows up to
20 recent entries newest first; `history --limit N` accepts 1–100 and `history --clear` clears only
history. Display timestamps are RFC 3339 UTC (`Z`), and terminal control bytes and Unicode line
separators in the stored text are escaped. Reads and normal worker upkeep expire rows completed at or
before `now - retention_days`; the worker does this even when recording is disabled. `history --clear`
is a logical deletion, not secure erasure from backups, filesystem snapshots, flash storage, or other
disk remnants.

The private `spoken_history` SQLite table is separate from `pending` in `queue.sqlite`, under the same
0600 database/sidecar protections. The worker calls one queue-adapter transaction only after playback
has completed and the child has been reaped successfully. It stores the exact final TTS input and UTC
nanosecond completion time together with acknowledgement of exactly the represented pending IDs. A
later-arriving ID is not part of that acknowledgement. Deterministic tests exercise the selected
provider/presentation and fake speaker through this same worker lifecycle, including disabled history,
playback/cancellation failures, and transaction rollback. The background worker remains fail-closed.
The separate foreground `deliver` command can exercise the transaction only after the explicit TTY
confirmation described above; its integrated behavior has fake coverage but no live end-to-end
acceptance yet. Even with a live-validated backend, this records confirmed backend completions rather
than proving what the user heard: partial speech followed by failure, or a crash after playback before
the atomic commit, may mean the user heard a recap that history misses and the pending batch can replay.

Run deterministic native CLI contention/reopen smoke checks with `tests/smoke.sh build/say_something`
(the smoke script uses the host `sqlite3` CLI for independent file inspection). It deliberately avoids
invoking `worker` or `discard`, which would touch the real OS-user singleton path. Isolated native
Blood tests invoke the same production lock/discard helpers under a temporary root, verify owner/mode
checks and lock contention, and remove the entire temp tree.
Automated lifecycle tests use synthetic SQLite records, fake clocks, presence probes and an explicit
speaker start/poll/cancel/reap provider; they do not play audio or access the network. The bounded
policy driver snapshots the queue, preserves the oldest-head monotonic deadline, renders deterministic
plaintext up to 16,710 bytes, polls presence during playback, cancels and reaps on away/unknown, then
acknowledges only represented IDs after a completed-and-reaped result. Its test policy uses a 1-second
poll, at most 1,800 playback polls / 30 minutes, and at most 3 retries with 1/2/4 second backoff. A
finite playback timeout can still be too short for some inputs; those updates remain pending. It is
not used by the fail-closed background worker. The macOS-only `MacSaySpeaker` process boundary uses `posix_spawn`
directly (no shell; argv is only `say -f -`, with no rate override or utterance; stdin is a
nonblocking socketpair; stdout/stderr are suppressed). The child inherits the ordinary system
environment except `OPENROUTER_API_KEY` and `ANTHROPIC_API_KEY`; the parent environment is untouched.
It feeds bounded chunks between worker polls, gives the child a fresh process group, and
terminates/reaps by exact PID with bounded `WNOHANG` polling; it never changes the parent's signal
dispositions. Deterministic native tests cover full-channel backpressure, broken stdin, partial and
early exits, nonzero status, normal completion, cancellation while feeding, exact reaping, credential
filtering with benign environment pass-through, external reaping, injected wait/signal errors,
timeout, stale-token rejection, assertion cleanup, and a 45-second outer watchdog with orderly
cleanup plus a 5-second hard-kill fallback. They use the fixed production argv builder through a
test-only executable constructor and never invoke `/usr/bin/say`. A native Blood test calls the
production FFI with empty and over-budget slices and verifies rejection without writing its output
token.
`posix_spawn` itself is synchronous and is not
claimed to have a strict latency bound. These tests do not establish `/usr/bin/say` playback
completion or prove buffered audio becomes silent. An opt-in manual probe can exercise the native
adapter with synthetic text:

```sh
clang -std=c11 -Wall -Wextra -Werror native/macos_speech.c tools/macos-speech-probe.c \
  -o build/macos-speech-probe
./build/macos-speech-probe complete
./build/macos-speech-probe cancel
```

Both commands speak; the second requests cancellation after four seconds. They do not use the worker
or queue, and the printed process timings do not establish when audible output actually stopped. The
CLI binds this adapter only for the explicit foreground `deliver` command; the background worker
still cannot pass its hard-Unknown presence gate. There is no verified unlock signal, live-tested
audio stop, or accepted end-to-end delivery. The queue contains only the worker's content-free blockage
heartbeat, not retry state or playback history. Terminal failures retain diagnostic reasons and IDs;
they do not authorize replay. None of the fake results establish those claims or a cancellation-
latency guarantee.

## 05c personas without changing facts (worker-integrated, production fail-closed)

Tracer bullet 05c adds the three built-in personas and named custom local prompts. Consolidation and
presentation system-message builders place the selected persona instruction before fixed, higher-
priority application rules; serialized caller batches and existing fact groups stay in separate data
payloads. Presentation accepts only an exact permutation of validated group IDs and one supported
style enum. Code renders the existing claims with fixed status/timeline labels and enforces the speech
budget; unsupported, duplicate, omitted, or unknown group IDs fail closed. The presentation layer
cannot rewrite claims or IDs. Existing 05a reconciliation IDs, coverage, and 05b page boundaries and
freshness logic remain in force.

The selected persona is snapshotted with the selected provider/model when the worker starts and is used
for chunk consolidation, global reconciliation, and presentation requests through both provider paths.
Synthetic tests drive this same worker lifecycle with fake transports, credentials, presence, clock, and
speaker. They verify system/data separation and that presentation can reorder/style existing groups
without rewriting claims or coverage. Production remains fail-closed: these requests are not sent and
pages are not spoken. See [tests/fixtures/05c-evaluation.md](tests/fixtures/05c-evaluation.md) for
synthetic required/forbidden facts and the separate manual evaluation procedure. No live
provider/model/persona evaluation or playback acceptance has been performed.

## Cloud providers (integrated, production-fail-closed)

Tracer bullets 04a and 04b add provider-specific request/response DTOs and blocking system-libcurl
adapters within one worker lifecycle. OpenRouter uses
the fixed HTTPS chat-completions endpoint, requires TLS peer and host verification, disables redirects,
sets 10-second connect / 30-second total timeouts, caps encoded request bodies at 256 KiB, provider
responses at 64 KiB and accepted speech at 4 KiB, and never enables raw curl traces. Request and
response bytes and the selected credential stay in memory. A maximum accepted item (16,384-byte text
plus up to 128 bytes each of source and key metadata) fits the request budget by itself; a larger
complete batch is rejected rather than partly submitted or acknowledged.
Automated provider tests replace the transport and use synthetic data; they open no sockets.

The intended explicit setting is:

```toml
[model]
provider = "openrouter"
id = "openai/your-chosen-model"
```

The local config must explicitly choose `[model] provider = "openrouter"` or `"anthropic"` and a
nonempty `id`. The background worker selects and caches that provider/model when it starts; a config
edit is observed only by a restarted worker. The selected environment variable is the only key read
(`OPENROUTER_API_KEY` or `ANTHROPIC_API_KEY`), and only after either verified automatic presence or
the foreground command's explicit terminal confirmation, plus speaker availability. No credential is
accepted in config or CLI arguments. The current automatic presence provider downgrades every
`Present` result to `Unknown`; therefore the background worker cannot contact either provider or
speak. The explicit `deliver` command is the sole foreground exception. Setup,
authentication, model, request-size, and output failures keep work pending and publish content-free
reasons; transient network/rate failures use bounded retries. `push`, `status`, history, and local
speech remain network-independent. There is no provider/model fallback.

## Direct Anthropic Messages API

Tracer bullet 04b adds a separate Messages API DTO and provider adapter; it does not reuse the
OpenRouter wire schema. Its explicit config is `[model]` with `provider = "anthropic"` and a
nonempty Claude model `id`. The adapter uses the fixed
`https://api.anthropic.com/v1/messages` endpoint, `x-api-key`, and the `anthropic-version:
2023-06-01` header. Its blocking system-libcurl binding verifies TLS peer and host, disables
redirects and raw traces, uses 10-second connect / 30-second total timeouts, and caps requests at
256 KiB and responses at 64 KiB. Accepted speech is limited to 4 KiB and requires one text block
with `stop_reason = "end_turn"`; max-token completion is rejected. The only credential source is
the worker environment variable `ANTHROPIC_API_KEY`.

Anthropic is dispatched only for an explicitly selected Anthropic model and uses its own Messages
request and response schema. The provider shares OpenRouter's frozen queue snapshot, pre-playback
presence and pending-ID rechecks, exact post-completion acknowledgement, retry bounds, and terminal
status policy; it does not reuse the OpenRouter wire DTOs. Provider tests use fake transports and
synthetic fixtures and open no sockets. `push`, `status`, and history do not consult model setup or
access the network. Direct Anthropic live acceptance, audio delivery, live presence-gated delivery,
and credential-backed requests have not been performed.

## 05a structured consolidation in the worker (production fail-closed)

Tracer bullet 05a connects the typed batch, group, status, timeline, receipt-link and freshness DTOs
in `briefing.blood` to the same worker path used by production. A cloud worker takes one complete
receipt-ordered pending snapshot and cutoff (not the legacy 16-row worker window), sends all of it or
blocks the whole snapshot if the request cannot fit. Both provider-specific request schemas ask for
structured JSON; each boundary decodes and validates exact IDs before code renders neutral speech.
Requests carry the cutoff, receipt IDs, UTC Unix-nanosecond timestamps, bodies, and complete optional
source/key pairs in the data message, separate from fixed neutral system rules. The 256 KiB request,
64 KiB response, and 4 KiB speech budgets are enforced without truncation. Validation rejects unknown,
missing, duplicate or conflicting ID assignments and cross-pair grouping; a resolved status requires
an explicit `Ordered` model timeline. These checks do not prove that a model interpreted the reports
truthfully.

The 05a version made one complete request. 05b supersedes that request shape for larger backlogs:
chunk-level outputs are intermediate, multi-chunk results get a second global reconciliation pass,
and only globally validated groups can become pages. Current per-request/per-page gates, group
freshness behavior, page budgets, and exact acknowledgement rules are documented in the 05b section
below. The 05a fixtures remain useful for its factual, timeline, injection, and exact-coverage cases,
but are not a description of the current chunk/page policy. The background worker still binds
`SystemWorkerPresence` (which downgrades `Present` to `Unknown`), so it cannot request a model, play
audio, or acknowledge through the CLI. The manual foreground command uses the same delivery attempt
after explicit confirmation. Synthetic tests inject fake transport/speaker/clock/presence services
into that path; they are not live acceptance.
Fixture requirements and the reproducible offline procedure are in
[tests/fixtures/05a-evaluation.md](tests/fixtures/05a-evaluation.md). No live provider/model evaluation
or audio acceptance has been performed.

Using `deliver` opts the current pending backlog into transfer: selected update text, source/key
metadata when present, and the selected system/persona prompt leave the machine. OpenRouter may route
requests to upstream providers; this app does not constrain upstream routing or guarantee
provider-side retention. Use `status --ids` followed by `discard ID...` to remove specific updates
before confirming a submission. The background worker remains fail-closed and does not send queued data.

## 05b bounded reconciliation and short pages (production fail-closed)

Tracer bullet 05b extends the worker's frozen-cutoff path for larger backlogs. A cutoff is limited to
1,000 pending receipts; requests carry at most eight receipts and 262,144 encoded bytes, with at most
128 chunk requests plus one bounded global reconciliation request. Chunk results preserve exact IDs
and complete `(source, key)` pairs, but are never page candidates on their own. When a cutoff spans
multiple chunks, the worker sends a second-pass envelope containing every cutoff receipt ID, UTC
timestamp, complete optional source/key pair, and all validated chunk facts and exact links. The final
typed result is validated for exact whole-cutoff coverage before any speech page is planned. If the
global request or result exceeds its bound, the affected cutoff remains pending; no early chunk is
spoken or acknowledged. Chunk sizing uses both actual provider request builders at the maximum
accepted model-ID length, including provider schema/system framing and nested JSON escaping. The
previously accepted 16,384-byte worst-escaped body with both maximum metadata fields fits either
provider's 256 KiB cap; corrupted over-limit records are separately rejected before credential access.

The global result is code-rendered into pages of at most six intact fact groups and 1,200 UTF-8 speech
bytes. A group that cannot fit alone is held pending rather than truncated. Each candidate page gets
fresh presence and speaker-availability checks plus a fresh full pending-queue read. After freshness
processing, presence and backend availability are checked once more immediately before starting the
page; either failed check leaves every page ID pending. The freshness
check sees complete-pair arrivals anywhere after the fixed cutoff, including IDs not included in that
page's provider prompt. Stale groups are withheld while independently validated groups can progress.
Only that page's represented IDs and IDs explicitly linked as superseded or redundant can be
acknowledged, and only after playback is reported completed and reaped and the atomic history/ACK
transaction commits. A later push, including one during speech, is outside the cutoff and remains
pending. The worker pauses 1.5 seconds between successful pages without starting a new collection
window; after restart it reconstructs from remaining pending receipts and has no persisted page plan.

All of this is exercised in synthetic Blood tests through the same worker attempt code for the two
provider selections. Fake transports, credentials, clock, presence, and speaker use no network or
audio and do not use the production per-user singleton. The new fixtures and reproducible checks are
in [tests/fixtures/05b-evaluation.md](tests/fixtures/05b-evaluation.md). Schema/coverage validation
checks structure and ID accounting, not whether a model interpreted reports correctly. The background
worker still binds `SystemWorkerPresence` (forcing `Unknown`). The manual foreground `deliver` command
can make real provider requests and speak after TTY confirmation, but its provider compatibility,
audio, page timing, model semantics, and platform behavior are not live-verified.

## Daily-use release readiness (open)

The pinned-toolchain native executable builds and the smoke test now exercises push/status with a
restricted `PATH` that contains no Blood compiler. This verifies only that the built CLI runs without
the development toolchain; it is not a packaged release, login-session test, or startup acceptance.
There is no LaunchAgent or desktop-autostart template yet. Do not register an unattended worker from
this checkout: its production presence binding is hard-Unknown. The foreground `deliver` command is
not intended for unattended use. The recorded macOS lock/unlock notifications and standalone speech
cancellation check are observations, not sufficient presence or playback acceptance. Linux desktop
delivery is also unverified. Startup templates and live release acceptance remain blocked on verified
presence transitions, playback completion/cancellation, and the appropriate platform checks in
[plan 07](plans/07-daily-use-release.md).
