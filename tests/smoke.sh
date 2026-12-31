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

tmp=$(mktemp -d "${TMPDIR:-/tmp}/say-something-smoke.XXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
mkdir "$tmp/bin" "$tmp/empty"
case "$(uname -s)" in
    Darwin) backend=say; arg1=-f; arg2=- ;;
    Linux) backend=spd-say; arg1=-w; arg2=-e ;;
    *) echo "smoke: unsupported test host" >&2; exit 2 ;;
esac

cat >"$tmp/bin/$backend" <<'FAKE'
#!/bin/sh
printf '%s\n' "$@" > "$SAY_ARGS"
cat > "$SAY_TEXT"
printf x >> "$SAY_CALLS"
exit "${SAY_EXIT:-0}"
FAKE
chmod +x "$tmp/bin/$backend"
export PATH="$tmp/bin:$PATH"
export SAY_ARGS="$tmp/args" SAY_TEXT="$tmp/text" SAY_CALLS="$tmp/calls"

assert_quiet() {
    [ ! -s "$tmp/stdout" ] || { echo "smoke: success was not quiet" >&2; exit 1; }
}
assert_text() {
    printf '%s' "$1" > "$tmp/expected-text"
    cmp "$tmp/expected-text" "$SAY_TEXT"
}
assert_args() {
    printf '%s\n' "$arg1" "$arg2" > "$tmp/expected-args"
    cmp "$tmp/expected-args" "$SAY_ARGS"
}
expect_failure() {
    if "$@" >"$tmp/stdout" 2>"$tmp/stderr"; then
        echo "smoke: expected command failure" >&2
        exit 1
    fi
    [ -s "$tmp/stderr" ] || { echo "smoke: missing actionable error" >&2; exit 1; }
    [ ! -s "$tmp/stdout" ] || { echo "smoke: failure wrote to stdout" >&2; exit 1; }
}

# A quoted argument is transmitted only on the child's stdin, never parsed as an option.
: > "$SAY_CALLS"
"$binary" push 'punctuation:!? and a "quote"' >"$tmp/stdout" 2>"$tmp/stderr"
assert_quiet
assert_args
assert_text 'punctuation:!? and a "quote"'

# End-of-options permits leading dashes as content.
"$binary" push -- '-literal text' >"$tmp/stdout" 2>"$tmp/stderr"
assert_quiet
assert_text '-literal text'

# Stdin accepts the exact documented byte limit and remains bounded on overflow.
awk 'BEGIN { for (i = 0; i < 16384; i++) printf "x" }' |
    "$binary" push --stdin >"$tmp/stdout" 2>"$tmp/stderr"
assert_quiet
[ "$(wc -c < "$SAY_TEXT" | tr -d ' ')" -eq 16384 ]
awk 'BEGIN { for (i = 0; i < 16385; i++) printf "x" }' > "$tmp/oversize"
expect_failure sh -c 'cat "$2" | "$1" push --stdin' sh "$binary" "$tmp/oversize"
case "$(cat "$tmp/stderr")" in *16384-byte*) ;; *) echo "smoke: oversized input diagnostic missing cap" >&2; exit 1 ;; esac

# Empty, whitespace-only, invalid UTF-8 and conflicting sources never reach speech.
before=$(wc -c < "$SAY_CALLS" | tr -d ' ')
expect_failure "$binary" push ''
expect_failure "$binary" push '   '
expect_failure "$binary" push --stdin --not-a-source
printf '\377' > "$tmp/invalid-utf8"
expect_failure sh -c 'cat "$2" | "$1" push --stdin' sh "$binary" "$tmp/invalid-utf8"
[ "$(wc -c < "$SAY_CALLS" | tr -d ' ')" -eq "$before" ]

# Backend status is reported without echoing submitted text.
if SAY_EXIT=7 "$binary" push 'private synthetic failure' >"$tmp/stdout" 2>"$tmp/stderr"; then
    echo "smoke: nonzero speaker unexpectedly succeeded" >&2
    exit 1
fi
if grep -q 'private synthetic failure' "$tmp/stderr"; then
    echo "smoke: diagnostic disclosed submitted text" >&2
    exit 1
fi

# A missing executable is actionable and remains content-free.
if PATH="$tmp/empty" "$binary" push 'secret text' >"$tmp/stdout" 2>"$tmp/stderr"; then
    echo "smoke: missing backend unexpectedly succeeded" >&2
    exit 1
fi
grep -q 'speech backend could not start' "$tmp/stderr"
if grep -q 'secret text' "$tmp/stderr"; then
    echo "smoke: launch diagnostic disclosed submitted text" >&2
    exit 1
fi

echo "fake-speaker smoke: passed ($backend; no audio)"
