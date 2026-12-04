#!/bin/bash
set -eu

task_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
build="$task_dir/.build"
program="$build/task"

mkdir -p "$build"
"${CC:-cc}" -std=c99 -Wall -Wextra -pedantic "$task_dir/main.c" -o "$program"

if [ "$#" -eq 1 ]; then
    if [ "$1" = --build-only ]; then
        exit 0
    fi
fi

if [ "$#" -gt 0 ]; then
    exec "$program" "$@"
fi

IFS=" " read -r value radix < "$task_dir/examples/conversion-args.txt"
exec "$program" "$value" "$radix"
