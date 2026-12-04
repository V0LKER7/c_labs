# Задание 8: минимальное основание системы счисления

## Запуск из корня репозитория

Выполните блок целиком в Bash из корня `projects/c_labs` (нужен `cc`). Файлы создаются во временном каталоге, путь к нему выводится при запуске.

```bash
(
  set -e
  build=$(mktemp -d)
  printf 'Каталог сборки: %s\n' "$build"
  cc -std=c99 -Wall -Wextra -pedantic -Werror 01/task_08/main.c -o "$build/task01-08"

  # Обычный пример: 0012 в базе 3 — это 5, Ff в базе 16 — это 255 (код 0).
  printf '0012\tFf\n' > "$build/numbers.txt"
  "$build/task01-08" "$build/numbers.txt" "$build/out.txt"
  cat "$build/out.txt"
  printf '12 3 5\nFF 16 255\n' | diff - "$build/out.txt"
  # Отрицательный ноль нормализуется в 0 с основанием 2 (код 0).
  printf '%s\n' '-000' > "$build/zero.txt"
  "$build/task01-08" "$build/zero.txt" "$build/out.txt"
  cat "$build/out.txt"
  printf '0 2 0\n' | diff - "$build/out.txt"
  # Символ $ недопустим: Bad token: 1$ и сообщение Error (код 1).
  printf '%s\n' '1$' > "$build/bad.txt"
  if "$build/task01-08" "$build/bad.txt" "$build/out.txt"; then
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

В файле числа записаны в разных системах счисления (2..36), основание утеряно. Для каждого числа определить минимальное основание, в котором запись корректна, и построчно вывести: число без ведущих нулей, основание, значение в десятичной системе. Регистр букв не важен.

## Алгоритм

1. Аргументы: входной и выходной файлы. Совпадение файлов определяется по `st_dev` и `st_ino` (`stat`), поэтому `a.txt`, `./a.txt`, симлинки и жёсткие ссылки распознаются как один файл.
2. Лексемы читаются динамическим буфером.
3. `analyze_number`: приводит буквы к верхнему регистру, учитывает необязательный "-", находит максимальную цифру (минимальное основание = max + 1, но не меньше 2), пропускает ведущие нули (число из одних нулей даёт "0"), считает значение в `uint64_t` с проверкой переполнения.
4. Некорректная лексема или переполнение прекращают обработку с сообщением (плохая лексема печатается в stderr).

## Сборка из каталога задачи

```
gcc -std=c99 -Wall -Wextra -pedantic -o task08 main.c
```

## Примеры из каталога задачи

Для примеров создайте `numbers.txt` с `0012 1010<LF>  zz<TAB>Ff 0 000 -1A<LF>7 9 Z` и `bad.txt` с `1$`. `<TAB>` и `<LF>` обозначают табуляцию и перевод строки.

```
$ ./task08 numbers.txt out.txt
[out.txt]
12 3 5
1010 2 10
ZZ 36 1295
FF 16 255
0 2 0
0 2 0
-1A 11 -21
7 8 7
9 10 9
Z 36 35
```

```
$ ./task08 bad.txt out.txt
stderr: Bad token: 1$
stderr: Error: token is not a valid number in any base from 2 to 36
```

```
$ ./task08 missing.txt out.txt
stderr: Error: cannot open file
```

```
$ ./task08 numbers.txt ./numbers.txt
stderr: Error: input and output paths must differ
```

```
$ ./task08 numbers.txt
stderr: Usage: ./task08 <input> <output>
```

