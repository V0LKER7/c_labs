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

if [ "$#" -eq 0 ]; then
    fixture="$task_dir/examples/demo-args.txt"
    if ! IFS=$' \t' read -r -a demo_args < "$fixture" || [ -z "${demo_args[0]:-}" ]; then
        printf 'Error: expected a line of arguments in %s\n' "$fixture" >&2
        exit 1
    fi
    set -- "${demo_args[@]}"
fi

exec "$program" "$@"
