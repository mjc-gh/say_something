# say_something

`say_something` is a Blood CLI for pushing context on macOS and Linux. The long-term goal is to batch that context, summarize it with a configured cloud provider, and speak it through local TTS when the user is present and it is safe to do so.

## Working on a slice

- Start with [plans/README.md](plans/README.md). Implement one tracer bullet at a time: deliver the smallest end-to-end behavior the slice calls for, with a way to verify it. Leave later slices untouched.
- The first slice is local speech through system TTS (`say` on macOS, `spd-say` on Linux), without an LLM or a daemon. Do not build worker, storage, batching, or model abstractions ahead of the slice that needs them.
- Use the compiler pinned in `package.blood` and the matching [Blood skill](https://github.com/anomalyco/blood/blob/v0.0.28/skills/blood/SKILL.md) (also shipped under the toolchain's `share/skill/`). Use `blood pkg search` and `blood map --sig` before adding helpers; add first-party packages and commit the resulting `package.lock` only when an increment needs them. Keep toolchain upgrades separate from feature work.
- Prefer small Blood services and replaceable effect providers at actual I/O boundaries. Grant only needed host capabilities; introduce native bindings only for a verified gap and isolate them in the adapter. Keep provider TLS on system libcurl; do not use Blood's unaudited TLS or bypass certificate verification.
- Test observable behavior, including failure paths introduced by the slice. Keep automated tests deterministic: they should not speak aloud, require a running worker or local model, access the network, or use real user data. Document any manual platform checks separately.

## Platform and privacy boundaries

- Keep platform-specific commands and OS integration at the boundary. Use the native speech backend and report an unavailable backend instead of silently routing speech through another service. Only claim platform behavior you verified.
- Starting in slice 04, summarization uses the explicitly configured cloud provider and model (OpenRouter or direct Anthropic). Only the worker makes these requests; `push`, queue inspection, history, and TTS do not require network access. Do not add automatic cross-provider fallback. Keep credentials and submitted text out of routine logs and diagnostics; use synthetic test fixtures.
- Later slices will add a persistent per-user worker, with config and durable state in their respective XDG locations and pending work surviving process restarts and reboots. Playback must be gated on safe presence; when presence is uncertain, don't speak automatically. The worker will support batching over 1–15 minutes and eventually account for events that supersede earlier ones. These are constraints on future slices, not requirements for the scaffold or first slice.

## Development commands

Install the pinned compiler and native build prerequisites as described in [README.md](README.md). Once the toolchain and any locked dependencies are present, run from the repository root:

```sh
export BLOOD_OFFLINE=1
blood check
blood lint
blood test
mkdir -p build
blood build -o build/say_something
```

The scaffold prints one status line. Once a slice adds CLI behavior, use its plan for the arguments and manual acceptance checks.
