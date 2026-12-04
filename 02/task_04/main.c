#include <ctype.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    STATUS_OK,
    STATUS_NULL_ARGUMENT,
    STATUS_NO_MEMORY,
    STATUS_INVALID_INPUT,
    STATUS_OVERFLOW,
    STATUS_READ_ERROR
} status_t;

typedef struct {
    char *name;
    unsigned long long size;
    unsigned long long importance;
} file_info_t;

typedef struct {
    file_info_t *files;
    size_t count;
    unsigned long long total_size;
    unsigned long long total_importance;
} backup_result_t;

void free_result(backup_result_t *result)
{
    if (result == NULL) {
        return;
    }
    free(result->files);
    result->files = NULL;
    result->count = 0;
    result->total_size = 0;
    result->total_importance = 0;
}

static status_t build_result(const file_info_t *files, size_t count, size_t capacity,
                             const unsigned char *take, unsigned long long importance,
                             backup_result_t *result)
{
    size_t width = capacity + 1;
    size_t w = capacity;
    size_t picked = 0;
    for (size_t i = count; i > 0; i--) {
        if (take[(i - 1) * width + w]) {
            w -= (size_t)files[i - 1].size;
            picked++;
        }
    }
    if (picked == 0) {
        return STATUS_OK;
    }
    file_info_t *selected = malloc(picked * sizeof *selected);
    if (selected == NULL) {
        return STATUS_NO_MEMORY;
    }
    result->files = selected;
    result->count = picked;
    result->total_size = capacity - w;
    result->total_importance = importance;
    w = capacity;
    for (size_t i = count; i > 0; i--) {
        if (take[(i - 1) * width + w]) {
            selected[--picked] = files[i - 1];
            w -= (size_t)files[i - 1].size;
        }
    }
    return STATUS_OK;
}

static status_t fill_table(const file_info_t *files, size_t count, size_t capacity,
                           unsigned long long *best, unsigned char *take)
{
    size_t width = capacity + 1;
    for (size_t i = 0; i < count; i++) {
        if (files[i].size > capacity) {
            continue;
        }
        size_t size = (size_t)files[i].size;
        for (size_t w = capacity; w >= size; w--) {
            if (files[i].importance > ULLONG_MAX - best[w - size]) {
                return STATUS_OVERFLOW;
            }
            unsigned long long candidate = best[w - size] + files[i].importance;
            if (candidate > best[w]) {
                best[w] = candidate;
                take[i * width + w] = 1;
            }
        }
    }
    return STATUS_OK;
}

static status_t validate_files(const file_info_t *files, size_t count)
{
    if (count == 0) {
        return STATUS_INVALID_INPUT;
    }
    if (count > SIZE_MAX / sizeof *files) {
        return STATUS_NO_MEMORY;
    }
    for (size_t i = 0; i < count; i++) {
        const char *name = files[i].name;
        if (name == NULL || *name == '\0' || files[i].size == 0) {
            return STATUS_INVALID_INPUT;
        }
        for (const char *c = name; *c != '\0'; c++) {
            if (isspace((unsigned char)*c)) {
                return STATUS_INVALID_INPUT;
            }
        }
        for (size_t j = 0; j < i; j++) {
            if (strcmp(files[j].name, name) == 0) {
                return STATUS_INVALID_INPUT;
            }
        }
    }
    return STATUS_OK;
}

status_t select_files(const file_info_t *files, size_t count, unsigned long long capacity,
                      backup_result_t *result)
{
    if (files == NULL || result == NULL) {
        return STATUS_NULL_ARGUMENT;
    }
    *result = (backup_result_t){NULL, 0, 0, 0};
    status_t status = validate_files(files, count);
    if (status != STATUS_OK || capacity == 0) {
        return status;
    }
    if (capacity >= SIZE_MAX) {
        return STATUS_NO_MEMORY;
    }
    size_t cap = (size_t)capacity;
    size_t width = cap + 1;
    if (width > SIZE_MAX / sizeof(unsigned long long) || count > SIZE_MAX / width) {
        return STATUS_NO_MEMORY;
    }
    unsigned long long *best = calloc(width, sizeof *best);
    unsigned char *take = calloc(count * width, sizeof *take);
    if (best == NULL || take == NULL) {
        free(best);
        free(take);
        return STATUS_NO_MEMORY;
    }
    status = fill_table(files, count, cap, best, take);
    if (status == STATUS_OK) {
        status = build_result(files, count, cap, take, best[cap], result);
    }
    free(best);
    free(take);
    return status;
}

static status_t read_line(FILE *stream, char **line, size_t *capacity)
{
    size_t length = 0;
    int c;
    while ((c = fgetc(stream)) != EOF && c != '\n') {
        if (c == '\0') {
            return STATUS_INVALID_INPUT;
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
    if (ferror(stream)) {
        return STATUS_READ_ERROR;
    }
    if (c == EOF && length == 0) {
        return STATUS_INVALID_INPUT;
    }
    (*line)[length] = '\0';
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

static status_t parse_ull(const char *text, unsigned long long *value)
{
    unsigned long long result = 0;
    if (*text == '\0') {
        return STATUS_INVALID_INPUT;
    }
    for (; *text != '\0'; text++) {
        if (!isdigit((unsigned char)*text)) {
            return STATUS_INVALID_INPUT;
        }
        unsigned long long digit = (unsigned long long)(*text - '0');
        if (result > (ULLONG_MAX - digit) / 10) {
            return STATUS_INVALID_INPUT;
        }
        result = result * 10 + digit;
    }
    *value = result;
    return STATUS_OK;
}

void free_files(file_info_t *files, size_t count)
{
    if (files == NULL) {
        return;
    }
    for (size_t i = 0; i < count; i++) {
        free(files[i].name);
    }
    free(files);
}

static status_t parse_file_info(char *line, file_info_t *info)
{
    const char *name = next_field(&line);
    const char *size = next_field(&line);
    const char *importance = next_field(&line);
    if (*name == '\0' || *next_field(&line) != '\0' ||
        parse_ull(size, &info->size) != STATUS_OK || info->size == 0 ||
        parse_ull(importance, &info->importance) != STATUS_OK) {
        return STATUS_INVALID_INPUT;
    }
    size_t length = strlen(name) + 1;
    info->name = malloc(length);
    if (info->name == NULL) {
        return STATUS_NO_MEMORY;
    }
    memcpy(info->name, name, length);
    return STATUS_OK;
}

static status_t read_trailing_space(FILE *stream)
{
    int c;
    while ((c = fgetc(stream)) != EOF) {
        if (!isspace(c)) {
            return STATUS_INVALID_INPUT;
        }
    }
    return ferror(stream) ? STATUS_READ_ERROR : STATUS_OK;
}

status_t read_input(FILE *stream, file_info_t **files, size_t *count, unsigned long long *capacity)
{
    if (stream == NULL || files == NULL || count == NULL || capacity == NULL) {
        return STATUS_NULL_ARGUMENT;
    }
    size_t line_capacity = 128;
    char *line = malloc(line_capacity);
    if (line == NULL) {
        return STATUS_NO_MEMORY;
    }
    status_t status = read_line(stream, &line, &line_capacity);
    unsigned long long declared_count = 0;
    unsigned long long declared_capacity = 0;
    if (status == STATUS_OK) {
        char *rest = line;
        const char *n = next_field(&rest);
        const char *cap = next_field(&rest);
        if (*next_field(&rest) != '\0' || parse_ull(n, &declared_count) != STATUS_OK ||
            parse_ull(cap, &declared_capacity) != STATUS_OK || declared_count == 0) {
            status = STATUS_INVALID_INPUT;
        } else if (declared_count > SIZE_MAX / sizeof(file_info_t)) {
            status = STATUS_NO_MEMORY;
        }
    }
    if (status != STATUS_OK) {
        free(line);
        return status;
    }
    size_t n = (size_t)declared_count;
    file_info_t *array = malloc(n * sizeof *array);
    if (array == NULL) {
        free(line);
        return STATUS_NO_MEMORY;
    }
    size_t size = 0;
    while (size < n && status == STATUS_OK) {
        status = read_line(stream, &line, &line_capacity);
        if (status == STATUS_OK) {
            status = parse_file_info(line, &array[size]);
        }
        if (status == STATUS_OK) {
            size++;
        }
    }
    if (status == STATUS_OK) {
        status = read_trailing_space(stream);
    }
    free(line);
    if (status != STATUS_OK) {
        free_files(array, size);
        return status;
    }
    *files = array;
    *count = size;
    *capacity = declared_capacity;
    return STATUS_OK;
}

static void print_result(const backup_result_t *result)
{
    printf("TOTAL_SIZE %llu\n", result->total_size);
    printf("TOTAL_IMPORTANCE %llu\n", result->total_importance);
    printf("FILES %zu\n", result->count);
    for (size_t i = 0; i < result->count; i++) {
        printf("%s\n", result->files[i].name);
    }
}

static const char *status_message(status_t status)
{
    switch (status) {
    case STATUS_NULL_ARGUMENT:
        return "null argument";
    case STATUS_NO_MEMORY:
        return "out of memory";
    case STATUS_INVALID_INPUT:
        return "invalid input data";
    case STATUS_OVERFLOW:
        return "total importance overflow";
    case STATUS_READ_ERROR:
        return "input read error";
    default:
        return "unknown error";
    }
}

int main(void)
{
    file_info_t *files = NULL;
    size_t count = 0;
    unsigned long long capacity = 0;
    backup_result_t result = {NULL, 0, 0, 0};
    status_t status = read_input(stdin, &files, &count, &capacity);
    if (status == STATUS_OK) {
        status = select_files(files, count, capacity, &result);
    }
    if (status != STATUS_OK) {
        fprintf(stderr, "Error: %s\n", status_message(status));
    } else {
        print_result(&result);
    }
    free_result(&result);
    free_files(files, count);
    return status == STATUS_OK ? 0 : 1;
}
