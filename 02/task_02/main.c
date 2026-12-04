#include <ctype.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    STATUS_OK,
    STATUS_NULL_POINTER,
    STATUS_NO_MEMORY,
    STATUS_INVALID_FLAG,
    STATUS_INVALID_DATA,
    STATUS_FILE_ERROR
} Status;

typedef struct {
    unsigned int id;
    char *name;
    char *surname;
    double salary;
} Employee;

static bool is_latin_word(const char *text)
{
    if (text[0] == '\0') {
        return false;
    }
    for (const char *symbol = text; *symbol != '\0'; symbol++) {
        bool is_lower = *symbol >= 'a' && *symbol <= 'z';
        bool is_upper = *symbol >= 'A' && *symbol <= 'Z';
        if (!is_lower && !is_upper) {
            return false;
        }
    }
    return true;
}

static Status parse_unsigned(const char *text, unsigned int *value)
{
    if (text[0] == '\0') {
        return STATUS_INVALID_DATA;
    }
    unsigned int number = 0;
    for (const char *symbol = text; *symbol != '\0'; symbol++) {
        if (!isdigit((unsigned char)*symbol)) {
            return STATUS_INVALID_DATA;
        }
        unsigned int digit = (unsigned int)(*symbol - '0');
        if (number > (UINT_MAX - digit) / 10) {
            return STATUS_INVALID_DATA;
        }
        number = number * 10 + digit;
    }
    *value = number;
    return STATUS_OK;
}

static Status read_line(FILE *input, char **line, size_t *capacity, bool *has_line)
{
    size_t length = 0;
    int c;
    while ((c = fgetc(input)) != EOF && c != '\n') {
        if (c == '\0') {
            return STATUS_INVALID_DATA;
        }
        if (length == *capacity - 1) {
            size_t next = *capacity > SIZE_MAX / 2 ? SIZE_MAX : *capacity * 2;
            if (next == *capacity) {
                return STATUS_NO_MEMORY;
            }
            char *grown = realloc(*line, next);
            if (grown == NULL) {
                return STATUS_NO_MEMORY;
            }
            *line = grown;
            *capacity = next;
        }
        (*line)[length++] = (char)c;
    }
    if (ferror(input)) {
        return STATUS_FILE_ERROR;
    }
    (*line)[length] = '\0';
    *has_line = c != EOF || length != 0;
    return STATUS_OK;
}

static char *next_field(char **rest)
{
    char *start = *rest;
    while (isspace((unsigned char)*start)) {
        start++;
    }
    char *end = start;
    while (*end != '\0' && !isspace((unsigned char)*end)) {
        end++;
    }
    if (*end != '\0') {
        *end++ = '\0';
    }
    *rest = end;
    return start;
}

static char *copy_word(const char *word)
{
    size_t length = strlen(word) + 1;
    char *copy = malloc(length);
    if (copy != NULL) {
        memcpy(copy, word, length);
    }
    return copy;
}

/* A parsed negative token is allowed only if its significand is exactly zero. */
static bool is_negative_salary(const char *text)
{
    if (*text != '-') {
        return false;
    }
    ++text;
    bool hex = text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
    if (hex) {
        text += 2;
    }
    char next = text[strspn(text, "0.")];
    return strchr(hex ? "pP" : "eE", next) == NULL;
}

static Status parse_employee(char *line, Employee *employee)
{
    char *id = next_field(&line);
    char *name = next_field(&line);
    char *surname = next_field(&line);
    char *salary = next_field(&line);
    if (*next_field(&line) != '\0' || parse_unsigned(id, &employee->id) != STATUS_OK ||
        !is_latin_word(name) || !is_latin_word(surname)) {
        return STATUS_INVALID_DATA;
    }
    char *end;
    employee->salary = strtod(salary, &end);
    if (end == salary || *end != '\0' || !isfinite(employee->salary) ||
        is_negative_salary(salary)) {
        return STATUS_INVALID_DATA;
    }
    employee->name = copy_word(name);
    employee->surname = copy_word(surname);
    if (employee->name == NULL || employee->surname == NULL) {
        free(employee->name);
        free(employee->surname);
        return STATUS_NO_MEMORY;
    }
    return STATUS_OK;
}

void free_employees(Employee *employees, size_t count)
{
    if (employees == NULL) {
        return;
    }
    for (size_t i = 0; i < count; i++) {
        free(employees[i].name);
        free(employees[i].surname);
    }
    free(employees);
}

Status read_employees(FILE *input, Employee **employees, size_t *count)
{
    if (input == NULL || employees == NULL || count == NULL) {
        return STATUS_NULL_POINTER;
    }
    size_t line_capacity = 128;
    char *line = malloc(line_capacity);
    if (line == NULL) {
        return STATUS_NO_MEMORY;
    }
    Employee *items = NULL;
    size_t size = 0;
    size_t capacity = 0;
    const size_t max_count = SIZE_MAX / sizeof *items;
    Status status = STATUS_OK;
    bool has_line = false;
    while ((status = read_line(input, &line, &line_capacity, &has_line)) == STATUS_OK && has_line) {
        if (line[strspn(line, " \t\r\v\f")] == '\0') {
            continue;
        }
        if (size == capacity) {
            size_t next = capacity == 0 ? 1 : capacity > max_count / 2 ? max_count : capacity * 2;
            if (next == capacity) {
                status = STATUS_NO_MEMORY;
                break;
            }
            Employee *grown = realloc(items, next * sizeof *items);
            if (grown == NULL) {
                status = STATUS_NO_MEMORY;
                break;
            }
            items = grown;
            capacity = next;
        }
        status = parse_employee(line, &items[size]);
        if (status != STATUS_OK) {
            break;
        }
        size++;
    }
    free(line);
    if (status != STATUS_OK) {
        free_employees(items, size);
        return status;
    }
    *employees = items;
    *count = size;
    return STATUS_OK;
}

static int compare_doubles(double left, double right, double epsilon)
{
    if (left < right) {
        return right - left > epsilon ? -1 : 0;
    }
    return left - right > epsilon ? 1 : 0;
}

static int compare_ascending(const void *left_ptr, const void *right_ptr)
{
    const Employee *left = left_ptr;
    const Employee *right = right_ptr;
    /* Only exactly equal salaries may tie in a qsort comparator. */
    int result = compare_doubles(left->salary, right->salary, 0.0);
    if (result != 0) {
        return result;
    }
    result = strcmp(left->surname, right->surname);
    if (result != 0) {
        return result;
    }
    result = strcmp(left->name, right->name);
    if (result != 0) {
        return result;
    }
    if (left->id == right->id) {
        return 0;
    }
    return left->id < right->id ? -1 : 1;
}

static int compare_descending(const void *left, const void *right)
{
    return compare_ascending(right, left);
}

Status write_employees(FILE *output, const Employee *employees, size_t count)
{
    if (output == NULL || (employees == NULL && count > 0)) {
        return STATUS_NULL_POINTER;
    }
    for (size_t i = 0; i < count; i++) {
        if (fprintf(output, "%u %s %s %.*g\n", employees[i].id, employees[i].name,
                    employees[i].surname, DECIMAL_DIG, employees[i].salary) < 0) {
            return STATUS_FILE_ERROR;
        }
    }
    return STATUS_OK;
}

static Status parse_flag(const char *flag, bool *ascending)
{
    if (flag[0] == '\0' || flag[1] == '\0' || flag[2] != '\0') {
        return STATUS_INVALID_FLAG;
    }
    if (flag[0] != '-' && flag[0] != '/') {
        return STATUS_INVALID_FLAG;
    }
    if (flag[1] == 'a') {
        *ascending = true;
        return STATUS_OK;
    }
    if (flag[1] == 'd') {
        *ascending = false;
        return STATUS_OK;
    }
    return STATUS_INVALID_FLAG;
}

static const char *status_message(Status status)
{
    switch (status) {
        case STATUS_NULL_POINTER:
            return "null pointer";
        case STATUS_NO_MEMORY:
            return "out of memory";
        case STATUS_INVALID_FLAG:
            return "invalid flag";
        case STATUS_INVALID_DATA:
            return "invalid data in input file";
        case STATUS_FILE_ERROR:
            return "file error";
        default:
            return "unknown error";
    }
}

int main(int argc, char *argv[])
{
    if (argc != 4) {
        fprintf(stderr, "Usage: %s <input> <-a|-d|/a|/d> <output>\n", argv[0]);
        return 1;
    }
    bool ascending = true;
    Status status = parse_flag(argv[2], &ascending);
    if (status != STATUS_OK) {
        fprintf(stderr, "Error: %s\n", status_message(status));
        return 1;
    }
    if (strcmp(argv[1], argv[3]) == 0) {
        fprintf(stderr, "Error: input and output files must differ\n");
        return 1;
    }
    FILE *input = fopen(argv[1], "r");
    if (input == NULL) {
        fprintf(stderr, "Error: cannot open input file\n");
        return 1;
    }
    Employee *employees = NULL;
    size_t count = 0;
    status = read_employees(input, &employees, &count);
    if (fclose(input) != 0 && status == STATUS_OK) {
        status = STATUS_FILE_ERROR;
    }
    if (status != STATUS_OK) {
        fprintf(stderr, "Error: %s\n", status_message(status));
        free_employees(employees, count);
        return 1;
    }
    if (count > 1) {
        qsort(employees, count, sizeof *employees, ascending ? compare_ascending : compare_descending);
    }
    FILE *output = fopen(argv[3], "w");
    if (output == NULL) {
        fprintf(stderr, "Error: cannot open output file\n");
        free_employees(employees, count);
        return 1;
    }
    status = write_employees(output, employees, count);
    if (fclose(output) != 0 && status == STATUS_OK) {
        status = STATUS_FILE_ERROR;
    }
    free_employees(employees, count);
    if (status != STATUS_OK) {
        fprintf(stderr, "Error: %s\n", status_message(status));
        return 1;
    }
    return 0;
}
