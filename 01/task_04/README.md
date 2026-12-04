# Задание 4: обработка текстового файла

## Запуск из корня репозитория

Выполните команды из корня `projects/c_labs` в Bash (нужен компилятор `cc`; на macOS — Command Line Tools). `build.sh` только компилирует программу; следующие команды запускают её напрямую.

Готовые входные файлы лежат в `01/task_04/examples/`. В примерах флаг с `n` позволяет явно указать путь результата в `.build/01/`.

```bash
./build.sh 01 04

# Обычный пример: удаляем цифры; результат — одна строка abc XYZ! (код 0).
./.build/01/task_04 -nd 01/task_04/examples/text-with-digits.txt .build/01/task_04_no_digits.txt
cat .build/01/task_04_no_digits.txt

# Пустой вход: создаётся пустой файл (код 0).
./.build/01/task_04 -nd 01/task_04/examples/empty.txt .build/01/task_04_empty_result.txt
test -f .build/01/task_04_empty_result.txt
test ! -s .build/01/task_04_empty_result.txt

# Совпадающие пути к уже созданному файлу: Error: input and output paths must differ (код 1).
if ./.build/01/task_04 -nd .build/01/task_04_no_digits.txt .build/01/./task_04_no_digits.txt; then
  printf 'Ошибка: ожидался код 1\n' >&2
  false
else
  test "$?" -eq 1
fi

# Остальные режимы: латинских букв 6, прочих символов 1; ASCII-коды — 6162631232058595A21.
./.build/01/task_04 -ni 01/task_04/examples/text-with-digits.txt .build/01/task_04_letter_counts.txt
./.build/01/task_04 -ns 01/task_04/examples/text-with-digits.txt .build/01/task_04_symbol_counts.txt
./.build/01/task_04 /na 01/task_04/examples/text-with-digits.txt .build/01/task_04_ascii_hex.txt
cat .build/01/task_04_letter_counts.txt .build/01/task_04_symbol_counts.txt .build/01/task_04_ascii_hex.txt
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
