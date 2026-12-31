#!/bin/sh
set -eu

binary=${1:-./build/say_something}
case "$binary" in
    /*) ;;
    *) binary="$(pwd)/$binary" ;;
esac
if [ ! -x "$binary" ]; then
    echo "smoke: build executable not found: $binary" >&2
    exit 2
fi
if ! command -v sqlite3 >/dev/null 2>&1; then
    echo "smoke: sqlite3 CLI is required for independent database inspection" >&2
    exit 2
fi

tmp=$(mktemp -d "${TMPDIR:-/tmp}/say-something-smoke.XXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
chmod 700 "$tmp"
mkdir "$tmp/fake-bin" "$tmp/config" "$tmp/home"
export XDG_CONFIG_HOME="$tmp/config" XDG_STATE_HOME="$tmp/state"
export HOME="$tmp/home"
export NEVER_SPEAK="$tmp/spoke"

cat >"$tmp/fake-bin/say" <<'FAKE'
#!/bin/sh
printf x >> "$NEVER_SPEAK"
exit 99
FAKE
cat >"$tmp/fake-bin/spd-say" <<'FAKE'
#!/bin/sh
printf x >> "$NEVER_SPEAK"
exit 99
FAKE
chmod +x "$tmp/fake-bin/say" "$tmp/fake-bin/spd-say"
export PATH="$tmp/fake-bin:$PATH"

assert_quiet() {
    [ ! -s "$tmp/stdout" ] || { echo "smoke: successful CLI path wrote stdout unexpectedly" >&2; exit 1; }
    [ ! -s "$tmp/stderr" ] || { echo "smoke: successful CLI path wrote stderr unexpectedly" >&2; exit 1; }
}
expect_failure() {
    if "$@" >"$tmp/stdout" 2>"$tmp/stderr"; then
        echo "smoke: expected command failure" >&2
        exit 1
    fi
    [ ! -s "$tmp/stdout" ] || { echo "smoke: failure wrote stdout" >&2; exit 1; }
    [ -s "$tmp/stderr" ] || { echo "smoke: failure had no actionable diagnostic" >&2; exit 1; }
}
status_count() {
    "$binary" status >"$tmp/stdout" 2>"$tmp/stderr"
    sed -n 's/^pending: //p' "$tmp/stdout"
}
stat_mode() {
    if mode=$(stat -c '%a' "$1" 2>/dev/null); then
        printf '%s\n' "$mode"
    else
        stat -f '%Lp' "$1"
    fi
}
assert_mode() {
    got=$(stat_mode "$1")
    [ "$got" = "$2" ] || { echo "smoke: $1 mode is $got, expected $2" >&2; exit 1; }
}
assert_existing_sidecars_private() {
    for suffix in -journal -wal -shm; do
        if [ -e "$1$suffix" ]; then assert_mode "$1$suffix" 600; fi
    done
}

# A fresh state directory is private, empty, and inspectable without printing content.
"$binary" status >"$tmp/stdout" 2>"$tmp/stderr"
grep -qx 'pending: 0' "$tmp/stdout"
grep -qx 'estimated_eligibility_seconds: none' "$tmp/stdout"
! grep -q 'private synthetic' "$tmp/stdout" "$tmp/stderr"
assert_mode "$XDG_STATE_HOME/say_something" 700
assert_mode "$XDG_STATE_HOME/say_something/.queue.writer.lock.lock" 600

# Missing config defaults to five minutes; status only estimates and never prints the body.
"$binary" push 'private synthetic default-window' >"$tmp/stdout" 2>"$tmp/stderr"
assert_quiet
"$binary" status >"$tmp/stdout" 2>"$tmp/stderr"
grep -qx 'pending: 1' "$tmp/stdout"
default_seconds=$(sed -n 's/^estimated_eligibility_seconds: //p' "$tmp/stdout")
[ "$default_seconds" -gt 60 ] && [ "$default_seconds" -le 300 ]
! grep -q 'private synthetic default-window' "$tmp/stdout" "$tmp/stderr"

# Configure one minute, then accept repeated keys as independent receipts.
chmod 700 "$XDG_CONFIG_HOME/say_something"
cat >"$XDG_CONFIG_HOME/say_something/config.toml" <<'TOML'
batch_window_minutes = 1
TOML
"$binary" push --source ci --key main-linux 'private synthetic update one' >"$tmp/stdout" 2>"$tmp/stderr"
assert_quiet
printf '%s\n' 'private synthetic update two' | "$binary" push --stdin --source ci --key main-linux >"$tmp/stdout" 2>"$tmp/stderr"
assert_quiet
[ "$(status_count)" -eq 3 ]
grep -Eq '^estimated_eligibility_seconds: ([0-9]|[1-5][0-9]|60)$' "$tmp/stdout"
! grep -q 'private synthetic update' "$tmp/stdout" "$tmp/stderr"

# The byte boundary and explicit end-of-options spelling still work for queued text.
awk 'BEGIN { for (i = 0; i < 16384; i++) printf "x" }' |
    "$binary" push --stdin >"$tmp/stdout" 2>"$tmp/stderr"
assert_quiet
"$binary" push -- '--literal punctuation!? text' >"$tmp/stdout" 2>"$tmp/stderr"
assert_quiet
[ ! -e "$NEVER_SPEAK" ] || { echo "smoke: push/status launched a speech executable" >&2; exit 1; }

db="$XDG_STATE_HOME/say_something/queue.sqlite"
assert_mode "$db" 600
assert_mode "$XDG_STATE_HOME/say_something/.queue.writer.lock.lock" 600
assert_existing_sidecars_private "$db"
[ "$(sqlite3 "$db" 'SELECT count(*) FROM pending')" -eq 5 ]
[ "$(sqlite3 "$db" 'SELECT max(length(CAST(body AS BLOB))) FROM pending')" -eq 16384 ]
[ "$(sqlite3 "$db" 'SELECT count(DISTINCT source || char(0) || item_key) FROM pending')" -eq 1 ]
[ "$(sqlite3 "$db" 'SELECT count(*) FROM pending WHERE typeof(received_ns) != "integer"')" -eq 0 ]
[ "$(sqlite3 "$db" 'SELECT min(receipt_id) FROM pending')" -lt "$(sqlite3 "$db" 'SELECT max(receipt_id) FROM pending')" ]

# Failures never accept the submitted message and never echo it.
before=$(status_count)
expect_failure "$binary" push --source ci 'secret missing key'
! grep -q 'secret missing key' "$tmp/stderr"
expect_failure "$binary" push ''
expect_failure "$binary" push '   '
expect_failure "$binary" push --stdin extra
printf '\377' > "$tmp/invalid-utf8"
expect_failure sh -c 'cat "$2" | "$1" push --stdin' sh "$binary" "$tmp/invalid-utf8"
awk 'BEGIN { for (i = 0; i < 16385; i++) printf "x" }' > "$tmp/oversize"
expect_failure sh -c 'cat "$2" | "$1" push --stdin' sh "$binary" "$tmp/oversize"
grep -q '16384-byte' "$tmp/stderr"
cat >"$XDG_CONFIG_HOME/say_something/config.toml" <<'TOML'
batch_window_minutes = 16
TOML
expect_failure "$binary" push 'invalid config must not enqueue'
! grep -q 'invalid config must not enqueue' "$tmp/stderr"
cat >"$XDG_CONFIG_HOME/say_something/config.toml" <<'TOML'
batch_window_minutes = 1
TOML
[ "$(status_count)" -eq "$before" ]
! grep -q 'secret missing key\|invalid config must not enqueue' "$tmp/stderr"

# Selected personas validate locally; invalid selections fail closed and never enqueue, while a
# bounded multiline prompt remains local and independent of a voice setting.
cat >"$XDG_CONFIG_HOME/say_something/config.toml" <<'TOML'
persona = "not_configured"
TOML
expect_failure "$binary" push 'synthetic update with invalid persona selection'
[ "$(sqlite3 "$XDG_STATE_HOME/say_something/queue.sqlite" 'SELECT count(*) FROM pending')" -eq "$before" ]
! grep -q 'synthetic update with invalid persona selection' "$tmp/stderr"
cat >"$XDG_CONFIG_HOME/say_something/config.toml" <<'TOML'
batch_window_minutes = 1
persona = "mission_control"
voice = "Alex"

[personas.mission_control]
system_prompt = """
Lead with blockers.
Mention recoveries second.
"""
TOML
[ "$(status_count)" -eq "$before" ]

# Cross-process contention and fresh-process reopen all share the private XDG queue.
i=1
while [ "$i" -le 12 ]; do
    ("$binary" push --source concurrent --key "$i" "synthetic concurrent $i" >"$tmp/out.$i" 2>"$tmp/err.$i") &
    i=$((i + 1))
done
wait
i=1
while [ "$i" -le 12 ]; do
    [ ! -s "$tmp/out.$i" ] && [ ! -s "$tmp/err.$i" ] || { echo "smoke: concurrent push $i was not quiet" >&2; exit 1; }
    i=$((i + 1))
done
[ "$(status_count)" -eq 17 ]
! grep -q 'synthetic concurrent' "$tmp/stdout" "$tmp/stderr"
[ "$(sqlite3 "$db" 'SELECT count(*) FROM pending')" -eq 17 ]
[ "$(sqlite3 "$db" 'SELECT count(DISTINCT receipt_id) FROM pending')" -eq 17 ]
assert_mode "$db" 600
assert_mode "$XDG_STATE_HOME/say_something/.queue.writer.lock.lock" 600
assert_existing_sidecars_private "$db"
[ ! -e "$NEVER_SPEAK" ] || { echo "smoke: a push/status path launched a speech executable" >&2; exit 1; }

# An invalid relative XDG state path fails instead of falling back to shared temp.
if XDG_STATE_HOME=relative-state "$binary" status >"$tmp/stdout" 2>"$tmp/stderr"; then
    echo "smoke: relative XDG_STATE_HOME unexpectedly succeeded" >&2
    exit 1
fi
grep -q 'private queue state is unavailable' "$tmp/stderr"

# Existing queue and lock files from the previous 0644 behavior are tightened on status.
legacy_state="$tmp/legacy-state"
XDG_STATE_HOME="$legacy_state" "$binary" push 'synthetic legacy privacy fixture' >"$tmp/stdout" 2>"$tmp/stderr"
legacy_dir="$legacy_state/say_something"
legacy_db="$legacy_dir/queue.sqlite"
legacy_lock="$legacy_dir/.queue.writer.lock.lock"
chmod 644 "$legacy_db" "$legacy_lock"
XDG_STATE_HOME="$legacy_state" "$binary" status >"$tmp/stdout" 2>"$tmp/stderr"
grep -qx 'pending: 1' "$tmp/stdout"
assert_mode "$legacy_db" 600
assert_mode "$legacy_lock" 600
assert_existing_sidecars_private "$legacy_db"

# Home-based fallback is isolated and local when XDG locations are unset.
mkdir "$tmp/fallback-home"
HOME="$tmp/fallback-home" env -u XDG_STATE_HOME -u XDG_CONFIG_HOME "$binary" status >"$tmp/stdout" 2>"$tmp/stderr"
grep -qx 'pending: 0' "$tmp/stdout"
[ -d "$tmp/fallback-home/.local/state/say_something" ]
assert_mode "$tmp/fallback-home/.local/state/say_something" 700
assert_mode "$tmp/fallback-home/.local/state/say_something/.queue.writer.lock.lock" 600

# Worker stays explicitly blocked, uses a private OS-user-scoped singleton lock independent of
# HOME and XDG overrides, and never speaks.
"$binary" worker >"$tmp/stdout" 2>"$tmp/stderr"
grep -qx 'blocked_reason: presence_unsupported,playback_unverified' "$tmp/stdout"
grep -Eq '^blocked_ids: ([0-9]+,)*[0-9]+$' "$tmp/stdout"
! grep -q 'private synthetic\|caller' "$tmp/stdout" "$tmp/stderr"
worker_lock_sentinel="/tmp/.say_something-worker-$(id -u).lock.lock"
assert_mode "$worker_lock_sentinel" 600
[ ! -e "$NEVER_SPEAK" ] || { echo "smoke: blocked worker launched speech" >&2; exit 1; }

# ID listing has no receipt content; a failed multi-ID discard is atomic, then an exact discard works.
first_id=$(sqlite3 "$db" 'SELECT min(receipt_id) FROM pending')
second_id=$(sqlite3 "$db" 'SELECT min(receipt_id) FROM pending WHERE receipt_id > (SELECT min(receipt_id) FROM pending)')
ids=$(sqlite3 "$db" 'SELECT group_concat(receipt_id, ",") FROM (SELECT receipt_id FROM pending ORDER BY receipt_id)')
"$binary" status --ids >"$tmp/stdout" 2>"$tmp/stderr"
grep -qx "pending_ids: $ids" "$tmp/stdout"
! grep -q 'private synthetic\|caller' "$tmp/stdout" "$tmp/stderr"
expect_failure "$binary" discard "$first_id" 999999
[ "$(status_count)" -eq 17 ]
! grep -q 'private synthetic' "$tmp/stderr"
"$binary" discard "$first_id" >"$tmp/stdout" 2>"$tmp/stderr"
assert_quiet
[ "$(status_count)" -eq 16 ]
[ "$(sqlite3 "$db" "SELECT count(*) FROM pending WHERE receipt_id = $second_id")" -eq 1 ]
"$binary" status >"$tmp/stdout" 2>"$tmp/stderr"
grep -qx 'blocked_reason: presence_unsupported,playback_unverified' "$tmp/stdout"
! grep -q 'private synthetic\|caller' "$tmp/stdout" "$tmp/stderr"
[ ! -e "$NEVER_SPEAK" ] || { echo "smoke: status/discard launched speech" >&2; exit 1; }

# Cloud config is not consulted by local producer or inspection paths in this disabled slice.
mkdir -p "$tmp/invalid-model-config" "$tmp/invalid-model-state"
chmod 700 "$tmp/invalid-model-config" "$tmp/invalid-model-state"
cat >"$tmp/invalid-model-config/config.toml" <<'TOML'
[model]
provider = "anthropic"
id = ""
TOML
XDG_CONFIG_HOME="$tmp/invalid-model-config" XDG_STATE_HOME="$tmp/invalid-model-state" \
    "$binary" push 'synthetic local-only update' >"$tmp/stdout" 2>"$tmp/stderr"
assert_quiet
XDG_CONFIG_HOME="$tmp/invalid-model-config" XDG_STATE_HOME="$tmp/invalid-model-state" \
    "$binary" status >"$tmp/stdout" 2>"$tmp/stderr"
grep -qx 'pending: 1' "$tmp/stdout"
! grep -q 'synthetic local-only update' "$tmp/stdout" "$tmp/stderr"

# The previous-schema fixture upgrades in place. Worker upkeep expires old history even with
# recording disabled, preserves pending IDs/order, and the history CLI safely escapes controls.
legacy_history_state="$tmp/legacy-history-state"
mkdir -m 700 -p "$legacy_history_state/say_something"
sqlite3 "$legacy_history_state/say_something/queue.sqlite" < tests/fixtures/06-pending-only-schema.sql
chmod 600 "$legacy_history_state/say_something/queue.sqlite"
cat >"$XDG_CONFIG_HOME/say_something/config.toml" <<'TOML'
batch_window_minutes = 1

[history]
enabled = false
retention_days = 30
TOML
XDG_STATE_HOME="$legacy_history_state" "$binary" history >"$tmp/stdout" 2>"$tmp/stderr"
grep -qx 'history: empty' "$tmp/stdout"
[ "$(sqlite3 "$legacy_history_state/say_something/queue.sqlite" 'SELECT count(*) FROM pending')" -eq 2 ]
[ "$(sqlite3 "$legacy_history_state/say_something/queue.sqlite" 'SELECT count(*) FROM sqlite_master WHERE type = "table" AND name = "spoken_history"')" -eq 1 ]
sqlite3 "$legacy_history_state/say_something/queue.sqlite" \
    "INSERT INTO spoken_history(completed_ns, final_text) VALUES(1, 'expired synthetic'); INSERT INTO spoken_history(completed_ns, final_text) VALUES(2000000000000000000, 'safe' || char(10) || char(27) || '[31m');"
XDG_STATE_HOME="$legacy_history_state" "$binary" worker >"$tmp/stdout" 2>"$tmp/stderr"
grep -qx 'blocked_ids: 41,77' "$tmp/stdout"
[ "$(sqlite3 "$legacy_history_state/say_something/queue.sqlite" 'SELECT count(*) FROM spoken_history WHERE completed_ns = 1')" -eq 0 ]
[ "$(sqlite3 "$legacy_history_state/say_something/queue.sqlite" 'SELECT count(*) FROM pending')" -eq 2 ]
XDG_STATE_HOME="$legacy_history_state" "$binary" history --limit 1 >"$tmp/stdout" 2>"$tmp/stderr"
grep -Fq 'safe\x0A\x1B[31m' "$tmp/stdout"
expect_failure "$binary" history --limit 101
XDG_STATE_HOME="$legacy_history_state" "$binary" history --clear >"$tmp/stdout" 2>"$tmp/stderr"
grep -qx 'history cleared' "$tmp/stdout"
[ "$(sqlite3 "$legacy_history_state/say_something/queue.sqlite" 'SELECT count(*) FROM spoken_history')" -eq 0 ]
XDG_STATE_HOME="$legacy_history_state" "$binary" status --ids >"$tmp/stdout" 2>"$tmp/stderr"
grep -qx 'pending_ids: 41,77' "$tmp/stdout"

echo "history and presence-gated blocked-mode smoke: passed (no audio or network)"
