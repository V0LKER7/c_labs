#!/bin/bash
set -eu

task_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
build="$task_dir/.build"
program="$build/task"
examples="$task_dir/examples"

mkdir -p "$build"
"${CC:-cc}" -std=c99 -Wall -Wextra -pedantic "$task_dir/main.c" -o "$program" -lm

if [ "$#" -eq 1 ]; then
    if [ "$1" = --build-only ]; then
        exit 0
    fi
    if [ "$1" = --interactive ]; then
        exec "$program" "$examples/stop-start.txt" "$examples/stop-finish.txt"
    fi
fi

if [ "$#" -gt 0 ]; then
    exec "$program" "$@"
fi

exec "$program" "$examples/stop-start.txt" "$examples/stop-finish.txt" < "$examples/transport-queries.txt"
