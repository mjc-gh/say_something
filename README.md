# say_something

A Blood CLI for durable batching of context updates. This slice accepts updates into a private local queue and reports batch status; it does not speak, run a worker, or contact a model provider. Start with the [tracer-bullet roadmap](plans/README.md).

## Blood development

The project pins [Blood 0.0.28](https://github.com/anomalyco/blood/releases/tag/v0.0.28) in `package.blood`. Blood is pre-alpha; use the pinned version rather than upgrading it as part of a feature. Upstream's prebuilt tools support Apple Silicon macOS 15+ with Xcode Command Line Tools and supported x86-64/arm64 Linux hosts with glibc 2.27+ and Clang 16+. See the [upstream host requirements](https://github.com/anomalyco/blood/tree/v0.0.28#get-started). These are compiler requirements, not claims that automatic speech works on those desktops.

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

It defaults to 5 minutes and accepts only integers from 1 through 15. The configured interval
starts with the oldest pending receipt and later pushes do not reset it. `status` prints only the
pending count and a wall-clock estimate in seconds; it never prints message bodies. A future-dated
receipt is estimated as no more than one full configured window away. A continuously observing
worker will use a monotonic deadline after clamping wall age; status is only an estimate, and a
future worker restart can recompute that wait.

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

Run deterministic native CLI contention/reopen smoke checks with `tests/smoke.sh build/say_something`
(the smoke script uses the host `sqlite3` CLI for independent file inspection).
Automated tests use synthetic content, temporary XDG trees, and fake clocks; they do not play audio
or access the network. Speech delivery, presence checks, workers, acknowledgements, and model
summarization remain later slices.
