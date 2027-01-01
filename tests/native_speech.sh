#!/bin/sh
set -eu
case "$(uname -s)" in
    Darwin) ;;
    *) echo "native speech process tests: skipped (macOS-only adapter)"; exit 0 ;;
esac

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
tmp=$(mktemp -d "${TMPDIR:-/tmp}/say-something-speech.XXXXXX")
chmod 700 "$tmp"
test_pid=
watchdog_pid=
owner_pid=$$
cleanup() {
    status=$?
    if [ -n "$test_pid" ]; then
        kill -TERM "$test_pid" 2>/dev/null || :
        wait "$test_pid" 2>/dev/null || :
    fi
    if [ -n "$watchdog_pid" ]; then
        kill -TERM "$watchdog_pid" 2>/dev/null || :
        wait "$watchdog_pid" 2>/dev/null || :
    fi
    rm -rf "$tmp"
    exit "$status"
}
trap cleanup EXIT
trap 'exit 130' HUP INT TERM
umask 077

: >"$tmp/capture"
: >"$tmp/argc"
export SAY_TEST_CAPTURE="$tmp/capture" SAY_TEST_ARGC="$tmp/argc"
export SAY_TEST_CHILD_PID_FILE="$tmp/cleanup-child.pid"

"${CC:-clang}" -std=c11 -Wall -Wextra -Werror -DSAY_SOMETHING_SPEECH_TESTING \
    "$root/native/macos_speech.c" "$root/native/macos_speech_test.c" \
    -o "$tmp/macos_speech_test"

run_timed() {
    limit_seconds=$1
    shift
    timeout_marker="$tmp/watchdog-timeout"
    rm -f "$timeout_marker"
    "$@" &
    test_pid=$!
    (
        timer_pid=
        process_field() {
            /bin/ps -o "$2=" -p "$1" 2>/dev/null | tr -d ' '
        }
        owned_live_test() {
            owned_ppid=$(process_field "$test_pid" ppid)
            owned_state=$(process_field "$test_pid" stat)
            [ "$owned_ppid" = "$owner_pid" ] && [ -n "$owned_state" ] || return 1
            case "$owned_state" in Z*) return 1 ;; esac
            return 0
        }
        owned_speech_group() {
            owned_child_pid=$1
            owned_ppid=$(process_field "$owned_child_pid" ppid)
            owned_pgid=$(process_field "$owned_child_pid" pgid)
            owned_state=$(process_field "$owned_child_pid" stat)
            [ "$owned_ppid" = "$test_pid" ] && [ "$owned_pgid" = "$owned_child_pid" ] && [ -n "$owned_state" ] || return 1
            case "$owned_state" in Z*) return 1 ;; esac
            return 0
        }
        cleanup_owned_speech_group() {
            [ -s "$SAY_TEST_CHILD_PID_FILE" ] || return 0
            cleanup_child_pid=$(cat "$SAY_TEST_CHILD_PID_FILE")
            case "$cleanup_child_pid" in ''|*[!0-9]*) return 0 ;; esac
            if owned_speech_group "$cleanup_child_pid"; then
                # The adapter creates exactly this child's fresh process group.
                # Verify direct parent and PGID before any group signal.
                /bin/kill -TERM "-$cleanup_child_pid" 2>/dev/null || :
                cleanup_slice=0
                while [ "$cleanup_slice" -lt 10 ] && owned_speech_group "$cleanup_child_pid"; do
                    sleep 0.1
                    cleanup_slice=$((cleanup_slice + 1))
                done
                if owned_speech_group "$cleanup_child_pid"; then
                    /bin/kill -KILL "-$cleanup_child_pid" 2>/dev/null || :
                fi
            fi
        }
        stop_watchdog() {
            if [ -n "$timer_pid" ]; then
                kill -TERM "$timer_pid" 2>/dev/null || :
                wait "$timer_pid" 2>/dev/null || :
            fi
            exit 0
        }
        trap stop_watchdog HUP INT TERM
        sleep "$limit_seconds" &
        timer_pid=$!
        wait "$timer_pid"
        timer_pid=
        : >"$timeout_marker"
        owned_live_test || exit 0
        /bin/kill -TERM "$test_pid" 2>/dev/null || exit 0
        sleep 5 &
        timer_pid=$!
        wait "$timer_pid" || :
        timer_pid=
        if owned_live_test; then
            cleanup_owned_speech_group
            if owned_live_test; then /bin/kill -KILL "$test_pid" 2>/dev/null || :; fi
        fi
    ) &
    watchdog_pid=$!

    set +e
    wait "$test_pid"
    result=$?
    set -e
    if [ -e "$timeout_marker" ]; then result=124; fi
    rm -f "$timeout_marker"
    test_pid=
    kill -TERM "$watchdog_pid" 2>/dev/null || :
    wait "$watchdog_pid" 2>/dev/null || :
    watchdog_pid=
    return "$result"
}

# Whole run: 45-second deadline, TERM for orderly cleanup, then KILL at 50s.
if run_timed 45 "$tmp/macos_speech_test" >"$tmp/normal-output" 2>&1; then
    :
else
    result=$?
    cat "$tmp/normal-output" >&2
    echo "native speech process harness failed" >&2
    exit "$result"
fi
if grep -Fq 'SAY_TEST_CHILD_STDERR_SENTINEL' "$tmp/normal-output"; then
    echo "native speech harness: child stderr escaped the native boundary" >&2
    exit 1
fi
cat "$tmp/normal-output"

# Assertion failure uses the same cleanup path and must leave no child alive.
if run_timed 45 "$tmp/macos_speech_test" --assert-cleanup >/dev/null 2>&1; then
    echo "native speech assertion-cleanup test unexpectedly passed" >&2
    exit 1
else
    result=$?
fi
[ "$result" -eq 1 ] || { echo "native speech assertion-cleanup test failed" >&2; exit 1; }
cleanup_pid=$(cat "$SAY_TEST_CHILD_PID_FILE")
if kill -0 "$cleanup_pid" 2>/dev/null; then
    echo "native speech assertion cleanup left a child alive" >&2
    exit 1
fi

# Exercise the timeout path itself and verify that it cleans its synthetic child.
if run_timed 1 "$tmp/macos_speech_test" --timeout-cleanup >/dev/null 2>&1; then
    echo "native speech watchdog test unexpectedly passed" >&2
    exit 1
else
    result=$?
fi
[ "$result" -eq 124 ] || { echo "native speech watchdog test failed" >&2; exit 1; }
cleanup_pid=$(cat "$SAY_TEST_CHILD_PID_FILE")
if kill -0 "$cleanup_pid" 2>/dev/null; then
    echo "native speech watchdog cleanup left a child alive" >&2
    exit 1
fi

# Force the outer hard-kill fallback. The test parent ignores TERM, so the
# watchdog must verify and terminate only its recorded child process group
# before KILLing the still-owned test PID.
if run_timed 1 "$tmp/macos_speech_test" --ignore-term-cleanup >"$tmp/hard-watchdog-output" 2>&1; then
    echo "native speech hard-watchdog test unexpectedly passed" >&2
    exit 1
else
    result=$?
fi
[ "$result" -eq 124 ] || { cat "$tmp/hard-watchdog-output" >&2; echo "native speech hard-watchdog result was $result, expected 124" >&2; exit 1; }
cleanup_pid=$(cat "$SAY_TEST_CHILD_PID_FILE")
waits=0
while kill -0 "$cleanup_pid" 2>/dev/null && [ "$waits" -lt 30 ]; do
    sleep 0.1
    waits=$((waits + 1))
done
if kill -0 "$cleanup_pid" 2>/dev/null; then
    echo "native speech hard watchdog left its recorded child alive" >&2
    exit 1
fi
echo "macOS native speech process boundary tests passed (hard timeout and cleanup verified)"
