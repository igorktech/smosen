#!/bin/sh
set -eu
cli=$1
wav_test=$2
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' 0 HUP INT TERM
"$cli" "A cup of tea." > "$tmp/audio.wav" 2> "$tmp/phones"
"$cli" --raw "A cup of tea." > "$tmp/audio.raw" 2> "$tmp/phones"
"$wav_test" "$tmp/audio.wav" "$tmp/audio.raw"
"$cli" --pitch 210 --speed 110 --mouth 105 --throat 95 "A cup of tea." > "$tmp/audio.wav" 2> "$tmp/phones"
"$cli" --raw --pitch 210 --speed 110 --mouth 105 --throat 95 "A cup of tea." > "$tmp/audio.raw" 2> "$tmp/phones"
"$wav_test" "$tmp/audio.wav" "$tmp/audio.raw"
"$cli" -- "" > "$tmp/empty.wav" 2> "$tmp/phones"
"$cli" --raw -- "" > "$tmp/empty.raw" 2> "$tmp/phones"
"$wav_test" "$tmp/empty.wav" "$tmp/empty.raw"
expect_invalid() {
    if "$cli" "$@" > "$tmp/out" 2> "$tmp/error"; then
        echo "unexpected CLI success: $*" >&2
        exit 1
    else
        test "$?" -eq 2
    fi
    test ! -s "$tmp/out"
    test -s "$tmp/error"
}
expect_invalid --pitch 99
expect_invalid --pitch invalid
expect_invalid --speed 151
expect_invalid --mouth 84
expect_invalid --throat 116
expect_invalid --unknown 1
"$cli" --help > "$tmp/out" 2> "$tmp/help"
test ! -s "$tmp/out"
test -s "$tmp/help"
"$cli" --version > "$tmp/version" 2> "$tmp/error"
grep -Eq '^Smosen [0-9]+\.[0-9]+\.[0-9]+$' "$tmp/version"
test ! -s "$tmp/error"
echo 'CLI defaults, controls, raw/WAV output and invalid options passed'
