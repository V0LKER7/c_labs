#!/usr/bin/env bash
set -eu

usage() {
    printf 'Использование: %s <пакет 01–03> <задача 01–10>\n' "$0" >&2
    exit 2
}

[ "$#" -eq 2 ] || usage
case "$1" in 01|02|03) ;; *) usage ;; esac
case "$2" in 0[1-9]|10) ;; *) usage ;; esac

pack=$1
name=task_$2
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
source="$root/$pack/$name/main.c"
binary="$root/.build/$pack/$name"

# Only these tasks need to link the math library separately.
case "$pack/$2" in
    01/02|01/03|01/05|01/06|02/07|03/06) set -- -lm ;;
    *) set -- ;;
esac

mkdir -p "$root/.build/$pack"
"${CC:-cc}" -std=c99 -Wall -Wextra -pedantic -Werror "$source" -o "$binary" "$@"
printf 'Собрано: ./.build/%s/%s\n' "$pack" "$name"
