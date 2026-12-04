# Задание 2. Сортировка сотрудников

## Запуск из корня репозитория

Выполните блоки по порядку в одной сессии Bash из корня репозитория. Бинарный файл и результаты проверок остаются во временном каталоге `$build`; файлы примеров не меняются.

```bash
root=$(pwd -P)
build=$(mktemp -d)
examples="$root/02/task_02/examples"
cc -std=c99 -Wall -Wextra -pedantic -Werror "$root/02/task_02/main.c" -o "$build/task"
input="$examples/employees.txt"
"$build/task" "$input" -a "$build/ascending.txt"
cat "$build/ascending.txt"
```

Демо: код 0; в выходном файле первая запись — `5 Zed Young 100`, последняя — `2 Anna Brown 2000`.

Флаг `/d` меняет порядок всех ключей: при равных зарплатах и фамилиях идут `John`, `Bob`, `Alice` (код 0). Имя с цифрой отклоняется (код 1); выходной файл для этого ввода не создаётся. Для своего файла укажите отдельный выходной путь, не ссылку на входной файл.

```bash
"$build/task" "$input" /d "$build/descending.txt"
printf '%s\n' '2 Anna Brown 2000' '1 John Smith 1500.5' '3 Bob Smith 1500.5' \
  '4 Alice Smith 1500.5' '5 Zed Young 100' | diff -u - "$build/descending.txt"

printf '%s\n' '1 J0hn Smith 100' > "$build/invalid.txt"
status=0
"$build/task" "$build/invalid.txt" -a "$build/rejected.txt" 2> "$build/error.txt" || status=$?
test "$status" -eq 1
test ! -e "$build/rejected.txt"
grep -Fx 'Error: invalid data in input file' "$build/error.txt"
```

Короткий вариант для штатного демо: `./02/task_02/run.sh` (собирает в `.build` внутри каталога задания).

## Быстрый запуск из каталога задания на macOS

Команда: `./run.sh`.

Скрипт собирает `main.c` в `.build/task` и запускает пример. Если компилятор ещё не установлен, один раз выполните `xcode-select --install` и дождитесь установки Command Line Tools. Homebrew не нужен.

Читает `examples/employees.txt`, сортирует по возрастанию и показывает содержимое `.build/employees-sorted.txt`. Для своего файла: `./run.sh employees.txt -d sorted.txt`. Указывайте отдельный выходной файл.

Если после распаковки снят флаг исполнения, используйте `bash run.sh`. Только сборка: `./run.sh --build-only`.

## Условие

Аргументы: входной файл, флаг (-a, -d, /a, /d), выходной файл. В каждой строке файла: id (целое неотрицательное), имя и фамилия (непустые, только латиница), зарплата (неотрицательное вещественное). Записи читаются в динамический массив структур Employee и выводятся отсортированными (по возрастанию или убыванию) по зарплате, затем фамилии, имени, id. Сортировка только через qsort.

## Алгоритм

- Буфер строки, имена и массив записей выделяются динамически. Пустые строки пропускаются. Каждая запись должна иметь ровно четыре поля; повторяющиеся `id` допустимы.
- `id` проверяется на диапазон `unsigned int`, имена — на буквы `A–Z` и `a–z`, зарплата — на корректное конечное неотрицательное значение `double`. Ошибки чтения отличимы от EOF.
- `qsort` сравнивает зарплаты с явным `epsilon = 0`: только точно равные значения `double` сравниваются по фамилии, имени и `id`. Попарная близость с ненулевым допуском не транзитивна и для сортировки непригодна. Для убывания меняется порядок всех ключей.
- Зарплата выводится через `%g` с точностью `DECIMAL_DIG`, чтобы сохранить значение `double` при повторном чтении; округления до копеек нет. Написание числа может отличаться от исходного.
- Входной и выходной пути не должны обозначать один файл. Программа отклоняет одинаковые строки путей, но не распознаёт симлинки, жёсткие ссылки и другие алиасы пути.

Сборка из каталога задания: `cc -std=c99 -Wall -Wextra -pedantic -Werror -o main main.c`

## Тесты

Файл in.txt:

```
1 John Smith 1500.5
2 Anna Brown 2000
3 Bob Smith 1500.5
4 Alice Smith 1500.5
5 Zed Young 100
```

`./main in.txt -a out.txt`:

```
5 Zed Young 100
4 Alice Smith 1500.5
3 Bob Smith 1500.5
1 John Smith 1500.5
2 Anna Brown 2000
```

`./main in.txt /d out.txt`:

```
2 Anna Brown 2000
1 John Smith 1500.5
3 Bob Smith 1500.5
4 Alice Smith 1500.5
5 Zed Young 100
```

Ошибки (код возврата 1):
| Случай | Сообщение |
|---|---|
| зарплата -5 в файле | Error: invalid data in input file |
| имя J0hn | Error: invalid data in input file |
| флаг -x | Error: invalid flag |
| нет входного файла | Error: cannot open input file |
| переданы одинаковые строки путей | Error: input and output files must differ |
