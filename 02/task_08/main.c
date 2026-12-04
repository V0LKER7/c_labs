#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    STATUS_OK,
    STATUS_NULL_ARGUMENT,
    STATUS_NO_MEMORY,
    STATUS_INVALID_BASE,
    STATUS_INVALID_NUMBER
} status_t;

static int digit_value(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'Z') {
        return c - 'A' + 10;
    }
    return -1;
}

static char digit_char(int value)
{
    return (char)(value < 10 ? '0' + value : 'A' + value - 10);
}

static status_t validate_number(const char *number, int base)
{
    if (number == NULL) {
        return STATUS_NULL_ARGUMENT;
    }
    if (*number == '\0') {
        return STATUS_INVALID_NUMBER;
    }
    for (; *number != '\0'; number++) {
        int digit = digit_value(*number);
        if (digit < 0 || digit >= base) {
            return STATUS_INVALID_NUMBER;
        }
    }
    return STATUS_OK;
}

status_t add_in_columns(const char *left, const char *right, int base, char **result)
{
    if (result == NULL) {
        return STATUS_NULL_ARGUMENT;
    }
    if (base < 2 || base > 36) {
        return STATUS_INVALID_BASE;
    }
    status_t status = validate_number(left, base);
    if (status == STATUS_OK) {
        status = validate_number(right, base);
    }
    if (status != STATUS_OK) {
        return status;
    }
    size_t left_length = strlen(left);
    size_t right_length = strlen(right);
    size_t max_length = left_length > right_length ? left_length : right_length;
    if (max_length > SIZE_MAX - 2) {
        return STATUS_NO_MEMORY;
    }
    char *digits = malloc(max_length + 2);
    if (digits == NULL) {
        return STATUS_NO_MEMORY;
    }
    size_t start = max_length + 1;
    digits[start] = '\0';
    int carry = 0;
    for (size_t i = 0; i < max_length; i++) {
        int left_digit = left_length > 0 ? digit_value(left[--left_length]) : 0;
        int right_digit = right_length > 0 ? digit_value(right[--right_length]) : 0;
        int sum = left_digit + right_digit + carry;
        digits[--start] = digit_char(sum % base);
        carry = sum / base;
    }
    if (carry != 0) {
        digits[--start] = digit_char(carry);
    }
    while (start < max_length && digits[start] == '0') {
        start++;
    }
    memmove(digits, digits + start, max_length + 2 - start);
    *result = digits;
    return STATUS_OK;
}

static char *copy_string(const char *text)
{
    char *copy = malloc(strlen(text) + 1);
    if (copy != NULL) {
        strcpy(copy, text);
    }
    return copy;
}

/* CLI and variadic callers supply the same sequence of numbers. */
static status_t sum_numbers(char **result, int base, size_t count,
                            char *const *numbers, va_list *args)
{
    if (result == NULL) {
        return STATUS_NULL_ARGUMENT;
    }
    if (base < 2 || base > 36) {
        return STATUS_INVALID_BASE;
    }
    char *total = copy_string("0");
    if (total == NULL) {
        return STATUS_NO_MEMORY;
    }
    status_t status = STATUS_OK;
    for (size_t i = 0; i < count && status == STATUS_OK; i++) {
        const char *number = numbers != NULL ? numbers[i] : va_arg(*args, const char *);
        char *next = NULL;
        status = add_in_columns(total, number, base, &next);
        if (status == STATUS_OK) {
            free(total);
            total = next;
        }
    }
    if (status != STATUS_OK) {
        free(total);
        return status;
    }
    *result = total;
    return STATUS_OK;
}

status_t sum_in_base(char **result, int base, size_t count, ...)
{
    va_list args;
    va_start(args, count);
    status_t status = sum_numbers(result, base, count, NULL, &args);
    va_end(args);
    return status;
}

static const char *status_message(status_t status)
{
    switch (status) {
    case STATUS_NULL_ARGUMENT:
        return "null argument";
    case STATUS_NO_MEMORY:
        return "out of memory";
    case STATUS_INVALID_BASE:
        return "base must be in range 2..36";
    case STATUS_INVALID_NUMBER:
        return "expected a nonempty number with digits in the specified base";
    default:
        return "unknown error";
    }
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "Usage: %s BASE N1 [N2 ...]\n", argc > 0 ? argv[0] : "task");
        return EXIT_FAILURE;
    }
    char *end;
    const char *text = argv[1];
    long base = strtol(text, &end, 10);
    if (text[0] < '0' || text[0] > '9' || *end != '\0' || base < 2 || base > 36) {
        fprintf(stderr, "Error: BASE must be a decimal integer in 2..36\n");
        return EXIT_FAILURE;
    }
    char *result = NULL;
    status_t status = sum_numbers(&result, (int)base, (size_t)(argc - 2), argv + 2, NULL);
    if (status != STATUS_OK) {
        fprintf(stderr, "Error: %s\n", status_message(status));
        return EXIT_FAILURE;
    }
    puts(result);
    free(result);
    return EXIT_SUCCESS;
}
