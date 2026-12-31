# 01 — Speak one message locally

**Goal:** Prove the shortest path from CLI input to audible output without an LLM, queue, or daemon.

## Build

1. Add `say_something push "your build passed"` and explicit stdin input via `say_something push --stdin`. Start with Blood's `std.cli` and stdio/env effects; verify the pinned APIs preserve raw operands where UTF-8 validation is required. Use one documented byte cap for both forms; bound the stdin read to that cap plus one byte so oversized input fails without reading the rest. Reject empty/whitespace-only input, conflicting input sources, and invalid UTF-8. Define an end-of-options form such as `push -- "-literal text"` and test it end to end. Later slices may change the cap only while preserving the delivery contract in slice 02.
2. Use `say` on macOS and `spd-say` on Linux with a locally configured Speech Dispatcher backend. Start the command directly, never via a shell. Prefer stdin for speech text where the backend supports it; verify the command syntax and blocking/playback options on each platform rather than assuming they match. Treat text that looks like an option as text. Propagate launch failures and nonzero status with actionable, content-free diagnostics.
3. Use `std.sys.Process` where the pinned API provides direct invocation, input piping, and status. Keep a narrow fakeable speech boundary and use a fake executable to exercise the native adapter without audio. If the standard process API cannot meet the contract, isolate only the missing operation in a native adapter. Keep CLI success quiet. Add a short `blood run -- push ...` example and Linux setup notes.

This is a development-only path: it intentionally speaks without a presence check. Slice 02 changes `push` to enqueue only; do not install the slice 01 binary as an unattended notification service.

## Acceptance / handoff

- **Automated:** Cover literal punctuation and leading dashes, both input forms, conflicting sources, exact byte boundaries, invalid UTF-8, missing backend, and backend failure. Run the common Blood checks and exercise the built CLI against the fake speaker.
- **Live:** On each available target, disconnect networking, speak the sample once, and verify the command waits for playback to finish. Record the OS, local voice or synthesis module, and backend. A fake executable does not verify sound or playback completion. Once `push` becomes enqueue-only, test native offline TTS directly rather than adding a production presence bypass.
