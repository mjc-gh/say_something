# say_something

A Blood CLI for batching updates into short, locally spoken briefings when the desktop user is present. The current checkout is a development scaffold, not yet a speech or queue implementation. Start with the [tracer-bullet roadmap](plans/README.md).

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
./build/say_something
```

The binary prints a scaffold status line without speaking or starting a worker. As later slices add locked packages, fetch them during setup, then run the checks above offline. See [AGENTS.md](AGENTS.md) for implementation and handoff rules.
