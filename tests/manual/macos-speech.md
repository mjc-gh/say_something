# macOS native speech observations

These observations test the system `say` command, not the application's worker
or its speech adapter. They do not establish platform support or a cancellation
latency bound.

## 2026-12-31 — direct process termination

- **Host:** macOS 26.6.2 (25G83), arm64, user graphical session.
- **Backend:** `/usr/bin/say -r 100 -f -`, with the system-selected voice; voice
  name and network state were not recorded.
- **Method:** A synthetic multiline utterance was supplied on stdin; after four
  seconds the user sent `SIGTERM` to the `say` process and waited for it.
- **User report:** The first sentence was heard, then speech stopped.
- **Limitations:** One run; exact stop time, time relative to process exit, and
  exit status were not recorded. This did not test normal playback completion,
  app-driven presence detection, cancellation during lock or user switching,
  process-group cleanup, or a bounded reap.

## 2026-12-31 — native adapter probe

- **Host:** macOS 26.6.2 (25G83), arm64, user graphical session.
- **Backend:** The standalone `tools/macos-speech-probe.c` using the native
  adapter to invoke `/usr/bin/say -f -`; system-selected voice. Voice name and
  network state were not recorded.
- **Completion:** The `complete` probe reported child exit with success. The
  user did not explicitly report whether the complete utterance was heard or
  whether audio ended before process exit.
- **Cancellation:** The `cancel` probe reported that cancellation returned in
  19 ms and that the child was reaped. The user reported the second utterance
  was cut off.
- **Limitations:** One run per mode. Audible stop was not timestamped relative
  to the cancellation return. This does not test the Blood FFI success path,
  a lock or user switch during playback, presence detection, or application
  queue acknowledgement; it establishes no general latency guarantee.
