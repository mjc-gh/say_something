# say_something

A Blood CLI for batching updates into short, locally spoken briefings when the desktop user is present. The current development slice offers immediate local speech; durable batching, presence checks, and summarization belong to later slices. Start with the [tracer-bullet roadmap](plans/README.md).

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

From the repository root (no application dependencies to fetch yet):

```sh
export BLOOD_OFFLINE=1
blood check
blood lint
blood test
mkdir -p build
blood build -o build/say_something
./build/say_something push "your build passed"
```

To speak one short message locally during development:

```sh
blood run -- push "your build passed"
printf '%s\n' "a message from standard input" | build/say_something push --stdin
```

Messages are limited to **16,384 UTF-8 bytes** in either input form. This direct `push` path
speaks immediately without presence detection; do not install it as an unattended notification
service.

The macOS adapter invokes the built-in `say` command, which uses the selected system voice. On
Linux, install Speech Dispatcher plus a configured synthesis module and its voice. For
Debian/Ubuntu, the `speech-dispatcher` package and a module such as `espeak-ng` are common
starting points. Make sure `spd-say` can speak from your desktop session. `spd-say` depends on a
running local Speech Dispatcher service and a usable output module. The application does not start
or configure that service for you. Actual audio playback has not yet been live-verified on this
checkout. Linux desktop/session/backend combinations still need live verification; these setup
notes are not a support claim.

See [slice 01](plans/01-local-speech.md) for the deliberately narrow scope, test strategy, and
live acceptance checks. Automated checks use fake executables and never play audio.
