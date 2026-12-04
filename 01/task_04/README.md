# Задание 4: обработка текстового файла

## Запуск из корня репозитория

Выполните блок целиком в Bash из корня `projects/c_labs` (нужен `cc`). Файлы создаются во временном каталоге, путь к нему выводится при запуске.

```bash
(
  set -e
  build=$(mktemp -d)
  printf 'Каталог сборки: %s\n' "$build"
  cc -std=c99 -Wall -Wextra -pedantic -Werror 01/task_04/main.c -o "$build/task01-04"

  # Обычный пример: удаляем цифры, результат — одна строка abc XYZ! (код 0).
  printf '%s\n' 'abc123 XYZ!' > "$build/sample.txt"
  "$build/task01-04" -d "$build/sample.txt"
  cat "$build/out_sample.txt"
  printf '%s\n' 'abc XYZ!' | diff - "$build/out_sample.txt"
  # Пустой вход: создаётся пустой файл (код 0).
  : > "$build/empty.txt"
  "$build/task01-04" -d "$build/empty.txt"
  test -f "$build/out_empty.txt" && test ! -s "$build/out_empty.txt" || exit 1
  # Совпадающие пути: Error: input and output paths must differ (код 1).
  if "$build/task01-04" -nd "$build/sample.txt" "$build/./sample.txt"; then
    printf 'Ошибка: ожидался код 1, получен 0\n' >&2
    exit 1
  else
    rc=$?
    printf 'Код выхода: %s\n' "$rc"
    test "$rc" -eq 1
  fi
)
```

## Условие

Флаг и путь к входному файлу. Если после "-" или "/" стоит необязательная "n" (`-nd`, `/ni`, ...), путь к выходному файлу третий аргумент, иначе имя выходного файла это имя входного с префиксом "out_". Флаги:
- `-d` исключить символы арабских цифр
- `-i` для каждой строки записать количество латинских букв
- `-s` для каждой строки записать количество символов, не являющихся латинскими буквами, цифрами и пробелом
- `-a` заменить символы, не являющиеся цифрами, их ASCII-кодом в системе счисления 16

## Алгоритм

1. `parse_flag` определяет действие и наличие "n", затем проверяется количество аргументов (3 без "n", 4 с "n").
2. Без "n" имя выхода строится вставкой "out_" перед именем файла (после последнего "/" или "\\"), поэтому каталог входного файла сохраняется.
3. Файл читается построчно в динамический буфер (строки любой длины), строки обрабатываются чистыми функциями: `remove_digits`, `count_latin_letters`, `count_other_symbols`, `replace_non_digits_with_hex`; запись отдельно.
4. Для `-a` код записывается заглавными hex-цифрами без ведущих нулей, переводы строк сохраняются, цифры остаются как есть.
5. Совпадение входного и выходного файла определяется по устройству и inode (`stat`), поэтому `sample.txt` и `./sample.txt` считаются одним файлом. Ошибки открытия, ошибки записи обрабатываются; файлы закрываются во всех ветках.

## Сборка из каталога задачи

```
gcc -std=c99 -Wall -Wextra -pedantic -o task04 main.c
```

## Примеры из каталога задачи

Для примеров создайте в рабочем каталоге `sample.txt`:

```
abc123 XYZ!
Hello, World 42?

last 7
```

```
$ ./task04 -d sample.txt
[out_sample.txt]
abc XYZ!
Hello, World ?

last 
```

```
$ ./task04 -i sample.txt
[out_sample.txt]
6
10
0
4
```

```
$ ./task04 -s sample.txt
[out_sample.txt]
1
2
0
0
```

```
$ ./task04 /a sample.txt
[out_sample.txt]
6162631232058595A21
48656C6C6F2C20576F726C6420423F

6C617374207
```

```
$ ./task04 -nd sample.txt result.txt
[result.txt]
abc XYZ!
Hello, World ?

last 
```

```
$ ./task04 -d missing.txt
stderr: Error: cannot open input file
```

```
$ ./task04 -nd sample.txt
stderr: Error: wrong number of arguments
```

```
$ ./task04 -x sample.txt
stderr: Error: unknown flag
```

```
$ ./task04 -nd sample.txt sample.txt
stderr: Error: input and output paths must differ
```

```
$ ./task04 -nd sample.txt ./sample.txt
stderr: Error: input and output paths must differ
```

