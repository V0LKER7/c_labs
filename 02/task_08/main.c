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

static int valid_base(long base)
{
    return base >= 2 && base <= 36;
}

static int digit_value(char digit)
{
    if (digit >= '0' && digit <= '9')
        return digit - '0';
    if (digit >= 'A' && digit <= 'Z')
        return digit - 'A' + 10;
    if (digit >= 'a' && digit <= 'z')
        return digit - 'a' + 10;
    return -1;
}

static char digit_char(int value)
{
    const char digits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    return digits[value];
}

static status_t validate_number(const char *number, int base)
{
    if (!number)
        return STATUS_NULL_ARGUMENT;
    if (number[0] == '\0')
        return STATUS_INVALID_NUMBER;

    for (size_t i = 0; number[i] != '\0'; ++i) {
        int digit = digit_value(number[i]);
        if (digit < 0 || digit >= base)
            return STATUS_INVALID_NUMBER;
    }
    return STATUS_OK;
}

static void reverse_digits(char *digits, size_t length)
{
    for (size_t left = 0; left < length / 2; ++left) {
        size_t right = length - 1 - left;
        char saved = digits[left];
        digits[left] = digits[right];
        digits[right] = saved;
    }
}

status_t add_in_columns(const char *left, const char *right, int base, char **result)
{
    if (!result)
        return STATUS_NULL_ARGUMENT;
    if (!valid_base(base))
        return STATUS_INVALID_BASE;

    status_t status = validate_number(left, base);
    if (status != STATUS_OK)
        return status;
    status = validate_number(right, base);
    if (status != STATUS_OK)
        return status;

    size_t left_remaining = strlen(left);
    size_t right_remaining = strlen(right);
    size_t max_digits = left_remaining > right_remaining ? left_remaining : right_remaining;
    if (max_digits > SIZE_MAX - 2)
        return STATUS_NO_MEMORY;
    char *sum = malloc(max_digits + 2);
    if (!sum)
        return STATUS_NO_MEMORY;

    size_t sum_length = 0;
    int carry = 0;
    while (left_remaining > 0 || right_remaining > 0) {
        int column_sum = carry;
        if (left_remaining > 0) {
            --left_remaining;
            column_sum += digit_value(left[left_remaining]);
        }
        if (right_remaining > 0) {
            --right_remaining;
            column_sum += digit_value(right[right_remaining]);
        }
        sum[sum_length] = digit_char(column_sum % base);
        ++sum_length;
        carry = column_sum / base;
    }
    if (carry != 0) {
        sum[sum_length] = digit_char(carry);
        ++sum_length;
    }
    while (sum_length > 1 && sum[sum_length - 1] == '0')
        --sum_length;
    reverse_digits(sum, sum_length);
    sum[sum_length] = '\0';

    *result = sum;
    return STATUS_OK;
}

static char *new_zero(void)
{
    char *zero = malloc(sizeof "0");
    if (zero) {
        zero[0] = '0';
        zero[1] = '\0';
    }
    return zero;
}

static status_t add_to_total(char **total, const char *number, int base)
{
    char *next_total = NULL;
    status_t status = add_in_columns(*total, number, base, &next_total);
    if (status == STATUS_OK) {
        free(*total);
        *total = next_total;
    }
    return status;
}

status_t sum_in_base(char **result, int base, size_t count, ...)
{
    if (!result)
        return STATUS_NULL_ARGUMENT;
    if (!valid_base(base))
        return STATUS_INVALID_BASE;

    char *total = new_zero();
    if (!total)
        return STATUS_NO_MEMORY;

    va_list numbers;
    va_start(numbers, count);
    status_t status = STATUS_OK;
    for (size_t i = 0; i < count; ++i) {
        const char *number = va_arg(numbers, const char *);
        status = add_to_total(&total, number, base);
        if (status != STATUS_OK)
            break;
    }
    va_end(numbers);

    if (status != STATUS_OK) {
        free(total);
        return status;
    }
    *result = total;
    return STATUS_OK;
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

    const char *base_text = argv[1];
    char *end;
    long base = strtol(base_text, &end, 10);
    if (base_text[0] < '0' || base_text[0] > '9' || *end != '\0' || !valid_base(base)) {
        fputs("Error: BASE must be a decimal integer in 2..36\n", stderr);
        return EXIT_FAILURE;
    }

    char *total = new_zero();
    if (!total) {
        fprintf(stderr, "Error: %s\n", status_message(STATUS_NO_MEMORY));
        return EXIT_FAILURE;
    }
    for (int i = 2; i < argc; ++i) {
        status_t status = add_to_total(&total, argv[i], (int)base);
        if (status != STATUS_OK) {
            fprintf(stderr, "Error: %s\n", status_message(status));
            free(total);
            return EXIT_FAILURE;
        }
    }

    puts(total);
    free(total);
    return EXIT_SUCCESS;
}
