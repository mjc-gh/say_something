# say_something

A Blood CLI for durable batching of context updates. It accepts updates into a private local queue and provides a manually invoked, fail-closed worker. Automatic delivery remains blocked until exact desktop presence transitions and cancellable local playback are live-verified. The OpenRouter provider component is implemented and tested behind replaceable transport, but is not wired to the worker; this build does not contact a model provider. Start with the [tracer-bullet roadmap](plans/README.md).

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
product state is stored there. The manually invoked `worker` uses the fail-closed presence provider,
reports `presence_unsupported,playback_unverified`, and exits without speech. This safe blocked mode
is intentional: no native presence or playback backend has been live-verified. The production command
does not run the deterministic test driver or attempt playback. A
future-dated receipt's standalone estimate is no more than one full configured window away; a future
worker can recompute that wait after restart.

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

## Spoken history (opt-in, not connected to delivery)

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
0600 database/sidecar protections. The queue adapter exposes one transaction API that, when called
after playback success, stores the exact final TTS text and UTC nanosecond completion time together
with acknowledgement of the exact pending IDs. Automated tests exercise that boundary with a fake
speaker, including failures and rollback. **No production worker calls this API yet:** presence,
playback completion, and cancellation are still unverified, and `worker` remains blocked without
speaking, acknowledging, requesting a provider, or generating history. As a result the current CLI can
inspect and clear history, but this build does not claim actual delivered history. Even after future
integration, it will represent confirmed backend completions: partial speech followed by failure, or a
crash after playback before the atomic commit, may mean the user heard a recap that history misses and
the pending batch can replay.

Run deterministic native CLI contention/reopen smoke checks with `tests/smoke.sh build/say_something`
(the smoke script uses the host `sqlite3` CLI for independent file inspection). It deliberately avoids
invoking `worker` or `discard`, which would touch the real OS-user singleton path. Isolated native
Blood tests invoke the same production lock/discard helpers under a temporary root, verify owner/mode
checks and lock contention, and remove the entire temp tree.
Automated lifecycle tests use synthetic SQLite records, fake clocks, presence probes and an explicit
speaker start/poll/cancel/reap provider; they do not play audio or access the network. The bounded
policy driver snapshots the queue, preserves the oldest-head monotonic deadline, renders deterministic
plaintext up to 1,200 bytes, polls presence during playback, cancels and reaps on away/unknown, then
acknowledges only represented IDs after a completed-and-reaped result. Its test policy uses a 1-second
poll, at most 8 playback polls / 10 seconds, and at most 3 retries with 1/2/4 second backoff. It is
**not wired into production**. A macOS-only `MacSaySpeaker` adapter starts
`/usr/bin/say` directly (no shell, speech text on stdin rather than argv, stdout/stderr suppressed),
polls its `IoChild`, consumes normal exits, and uses Blood's kill-and-reap abort on cancellation.
Native tests exercise the process lifecycle with `/bin/cat`, `/usr/bin/grep`, `/bin/sleep`, and a
missing path; they never invoke `/usr/bin/say`. The fake driver passes a 2-second reap budget, but
Blood's `IoChild.abort` has no caller-settable timeout. Neither abort completion nor process exit
proves that audio already buffered by system services becomes silent.
The package grants `.Process` for this adapter, but the CLI does not provide `MacSaySpeaker`. The
delivery services default to `SystemWorkerPresence.Unknown` and `SystemDeliveryUnavailable`. The
production worker remains one-shot blocked; there is no verified presence adapter, live-tested
audio stop, persisted retry state, or live-supported delivery. None of the fake results establish
those claims or a cancellation-latency guarantee.

## 05c personas without changing facts (not connected to delivery)

Tracer bullet 05c adds the three built-in personas and named custom local prompts. Consolidation and
presentation system-message builders place the selected persona instruction before fixed, higher-
priority application rules; serialized caller batches and existing fact groups stay in separate data
payloads. Presentation accepts only an exact permutation of validated group IDs and one supported
style enum. Code renders the existing claims with fixed status/timeline labels and enforces the speech
budget; unsupported, duplicate, omitted, or unknown group IDs fail closed. The presentation layer
cannot rewrite claims or IDs. Existing 05a reconciliation IDs, coverage, and 05b page boundaries and
freshness logic remain in force.

This remains a library-level, deterministic implementation only. Neither the presence-gated worker nor
either provider is connected to persona requests; no network, audio, acknowledgements, or service were
enabled. See [tests/fixtures/05c-evaluation.md](tests/fixtures/05c-evaluation.md) for synthetic
required/forbidden facts and the separate credentialed manual procedure. No live provider/model/persona
evaluation or playback acceptance has been performed.

## OpenRouter component (not connected to delivery)

Tracer bullet 04a adds OpenRouter request/response DTOs and a blocking system-libcurl adapter. It uses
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

When a future worker integration is enabled, its credential source is only the worker environment
variable `OPENROUTER_API_KEY`; credentials are not accepted in config or CLI arguments. **Today, this
component is not called by `worker`, and the config block does not enable requests.** The worker
continues to fail closed with `presence_unsupported,playback_unverified`; it has no real delivery or
acknowledgement path. `push` and `status` remain network-independent.

## Direct Anthropic component (not connected to delivery)

Tracer bullet 04b adds a separate Messages API DTO and provider adapter; it does not reuse the
OpenRouter wire schema. Its explicit config is `[model]` with `provider = "anthropic"` and a
nonempty Claude model `id`. The adapter uses the fixed
`https://api.anthropic.com/v1/messages` endpoint, `x-api-key`, and the `anthropic-version:
2023-06-01` header. Its blocking system-libcurl binding verifies TLS peer and host, disables
redirects and raw traces, uses 10-second connect / 30-second total timeouts, and caps requests at
256 KiB and responses at 64 KiB. Accepted speech is limited to 4 KiB and requires one text block
with `stop_reason = "end_turn"`; max-token completion is rejected. The only credential source is
the worker environment variable `ANTHROPIC_API_KEY`.

The Anthropic provider remains a disabled component: `worker` is intentionally still blocked by
`presence_unsupported,playback_unverified` and does not call either provider. There is no fallback
between providers. Provider tests use a fake transport with synthetic fixtures; they open no
sockets. `push` and `status` do not consult model setup or access the network. Direct Anthropic live
acceptance, audio delivery, presence-gated worker integration, and credential-backed requests have
not been performed.

## 05a structured consolidation core (not connected to delivery)

Tracer bullet 05a adds reusable typed batch, group, status, timeline and receipt-link DTOs in
`briefing.blood`. The request builder serializes a supplied whole backlog with its committed
receipt-ID cutoff, receipt-ordered IDs, UTC Unix-nanosecond timestamps, bodies, and complete optional
source/key pairs. It rejects a batch rather than partially encoding it when the 256 KiB request,
64 KiB response, or 4 KiB utterance budget is exceeded. Output validation requires every input ID
exactly once, rejects unknown, duplicate or conflicting assignments, and permits cross-receipt
grouping and superseded/redundant links only for the same complete source/key pair. A resolved status
also requires an explicit `Ordered` model timeline assessment; ambiguous/delayed/conflicting status
cannot be rendered as resolved. Speech is assembled in code with neutral status labels, with no
free-text tone/persona layer.

The same module offers per-group freshness cursors over post-cutoff arrivals, comparing only complete
source/key pairs, and a two-recomputation bound. These are deterministic policy primitives, not a
worker integration. The module neither calls the disconnected OpenRouter/Anthropic components nor
reads the queue, checks presence, plays audio, or acknowledges receipts. An arrival after the final
freshness check remains pending for the next delivery. Automated tests use synthetic fixtures only.
Required/forbidden evaluation facts, reproducible credentialed evaluation steps, and known limits
are in [tests/fixtures/05a-evaluation.md](tests/fixtures/05a-evaluation.md). No live provider/model
evaluation or audio acceptance has been performed.

Enabling cloud summarization in a future integrated build opts eligible queued updates into transfer:
selected update text, source/key metadata when present, and neutral system instructions leave the
machine. OpenRouter may route requests to upstream providers; this app does not constrain upstream
routing or guarantee provider-side retention. Use `status --ids` followed by `discard ID...` to remove
specific updates before any future integrated cloud submission.
