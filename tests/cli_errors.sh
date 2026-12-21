#!/usr/bin/env bash
# Typical mistakes on the command line must fail with a helpful message: tests/cli_errors.sh <path to fex>
set -u

fex=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
dir=$(mktemp -d)
cd "$dir" || exit 1
failed=0

# expect <part of the message> <arguments...>
expect() {
    local message=$1
    shift
    local output
    if output=$("$fex" "$@" </dev/null 2>&1); then
        echo "FAIL: 'fex $*' succeeded"
        failed=1
    elif [[ "$output" != *"$message"* ]]; then
        echo "FAIL: 'fex $*' printed: $output"
        failed=1
    fi
}

# succeed <arguments...>
succeed() {
    if ! "$fex" "$@" </dev/null >/dev/null 2>&1; then
        echo "FAIL: 'fex $*' failed"
        failed=1
    fi
}

expect "did you mean -o gpu.png?" 'x^2' -b cpu gpu.png
expect "no output file given" 'x^2'
expect "no equation given" -o a.png
expect "-o needs a value" 'x^2' -o
expect "-o needs a value, but is followed by '-b'" 'x^2' -o -b cpu
expect "-s needs a positive number in px, not 'big'" 'x^2' -s big -o a.png
expect "-s needs a positive number in px, not '-5'" 'x^2' -s -5 -o a.png
expect "--pad needs a number in px, not 'wide'" 'x^2' --pad wide -o a.png
expect "--sizes needs positive numbers" 'x^2' --sizes 32,big -o a.png
expect "--fg needs a color like #RRGGBB" 'x^2' --fg red -o a.png
expect "unknown backend 'gpu', use vulkan, cpu or svg" 'x^2' -b gpu -o a.png
expect "did you mean --output?" 'x^2' --out a.png
expect "did you mean --transparent?" 'x^2' --transparant -o a.png
expect "did you mean --dark?" 'x^2' -dark -o a.png
expect "goes after '--'" '-b^2' -o a.png
expect "only .png and .svg" 'x^2' -o a.jpg
expect "does not write 'a.png'" 'x^2' -b svg -o a.png
expect "does not write 'a.svg'" 'x^2' -b cpu -o a.svg
expect "cannot write 'missing/a.png'" 'x^2' -b cpu -o missing/a.png
expect "needs the option -l" '\frac{a}{b}' -o a.png
expect "    ^" 'x + (' -o a.png
if [ -n "$(ls)" ]; then
    echo "FAIL: files were written: $(ls)"
    failed=1
fi

succeed -b cpu -o a.png -- '-x^2'
succeed x + 1 -y -b cpu -o a.png
succeed 'x^2' -b cpu --pad 0 --sizes 32,64 -o a.png
succeed 'x^2' -o a.svg

rm -r "$dir"
[ "$failed" = 0 ] && echo "command line errors: passed"
exit "$failed"
