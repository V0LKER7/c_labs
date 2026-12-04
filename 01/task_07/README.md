# Задание 7: слияние файлов и преобразование лексем

## Запуск из корня репозитория

Выполните блок целиком в Bash из корня `projects/c_labs` (нужен `cc`). Файлы создаются во временном каталоге, путь к нему выводится при запуске.

```bash
(
  set -e
  build=$(mktemp -d)
  printf 'Каталог сборки: %s\n' "$build"
  cc -std=c99 -Wall -Wextra -pedantic -Werror 01/task_07/main.c -o "$build/task01-07"

  # Обычный пример: лексемы чередуются, выход — a1 X b2 Y (код 0).
  printf 'a1\t b2\n' > "$build/first.txt"
  printf 'X\nY\n' > "$build/second.txt"
  "$build/task01-07" -r "$build/first.txt" "$build/second.txt" "$build/out.txt"
  cat "$build/out.txt"
  printf 'a1 X b2 Y\n' | diff - "$build/out.txt"
  # Первый файл пуст: остаются лексемы второго, X Y (код 0).
  : > "$build/empty.txt"
  "$build/task01-07" -r "$build/empty.txt" "$build/second.txt" "$build/out.txt"
  cat "$build/out.txt"
  printf 'X Y\n' | diff - "$build/out.txt"
  # Нет входного файла: Error: cannot open file (код 1).
  if "$build/task01-07" -a "$build/missing.txt" "$build/out.txt"; then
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

Флаг и пути к файлам:
- `-r file1 file2 out`: лексемы из file1 и file2 чередуются (нечётные позиции из file1, чётные из file2); когда один файл закончился, дописываются остальные лексемы другого
- `-a in out`: в каждой десятой лексеме буквы переводятся в нижний регистр, затем все символы заменяются ASCII-кодами в системе 4; в каждой второй (не десятой) буквы переводятся в нижний регистр; в каждой пятой (не десятой) все символы заменяются ASCII-кодами в системе 8

Лексемы разделены любым количеством пробелов, табуляций, переводов строк; в выходе лексемы разделены одним пробелом.

## Алгоритм

1. Проверяется количество аргументов: 5 для `-r`, 4 для `-a`; выходной путь не должен указывать на тот же файл, что и входные (сравнение через `stat` по `st_dev` и `st_ino`, поэтому `./a.txt` и `a.txt` считаются одним файлом).
2. `read_token` читает лексему в динамически растущий буфер (длина не ограничена).
3. `-r`: в цикле по очереди читается лексема из каждого открытого файла; закончившийся файл помечается закрытым, второй продолжает работать.
4. `-a`: для лексемы с номером i порядок проверок: `i % 10 == 0`, затем `i % 2 == 0`, затем `i % 5 == 0`; `transform_token` пишет результат в рабочий буфер размером `4 * длина + 1` (код символа в системе 4 занимает до 4 цифр).
5. Запись лексем и пробелов-разделителей вынесена в `write_token`.

## Сборка из каталога задачи

```
gcc -std=c99 -Wall -Wextra -pedantic -o task07 main.c
```

## Примеры из каталога задачи

Для примеров создайте `f1.txt` с `a1  b2<TAB>c3<LF>d4 e5`, `f2.txt` с `X Y Z W` и `text.txt` с `one TWO THREE FOUR Five SIX seven EIGHT nine TEN eleven`. `<TAB>` и `<LF>` обозначают табуляцию и перевод строки.

```
$ ./task07 -r f1.txt f2.txt out.txt
[out.txt]
a1 X b2 Y c3 Z d4 W e5
```

```
$ ./task07 /a text.txt out.txt
[out.txt]
one two THREE four 106151166145 six seven eight nine 131012111232 eleven
```

```
$ ./task07 -r f1.txt f2.txt
stderr: Error: wrong number of arguments for this flag
```

```
$ ./task07 -a text.txt
stderr: Error: wrong number of arguments for this flag
```

```
$ ./task07 -a text.txt ./text.txt
stderr: Error: output path must differ from input paths
```

```
$ ./task07 -x a b
stderr: Error: unknown flag
```

```
$ ./task07 -a missing.txt out.txt
stderr: Error: cannot open file
```

```
$ ./task07 -a text.txt text.txt
stderr: Error: output path must differ from input paths
```

