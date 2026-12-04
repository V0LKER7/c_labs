#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DECIMAL_BUFFER (DECIMAL_DIG + MB_LEN_MAX + sizeof(long) * CHAR_BIT + 4)

typedef enum {
    STATUS_OK,
    STATUS_NULL_ARGUMENT,
    STATUS_NO_MEMORY,
    STATUS_INVALID_BASE,
    STATUS_INVALID_EPSILON,
    STATUS_INVALID_NUMBER,
    STATUS_PRECISION_LOST
} status_t;

/* Move by one decimal at this precision, renormalizing at a power of ten. */
static long adjacent_decimal(char *digits, int count, long power, int direction)
{
    const char limit = direction > 0 ? '9' : '0';
    const char wrapped = direction > 0 ? '0' : '9';
    int i = count - 1;
    for (; i >= 0 && digits[i] == limit; i--) {
        digits[i] = wrapped;
    }
    if (i >= 0) {
        digits[i] = (char)(digits[i] + direction);
        if (digits[0] != '0') {
            return power;
        }
    }
    if (direction > 0) {
        digits[0] = '1';
        return power + 1;
    }
    digits[0] = '9';
    return power - 1;
}

/* Find the fewest significant digits that convert back to value.
   Check the rounded candidate first, then its neighbors: the rounding
   interval can be asymmetric at a floating-point radix boundary. */
static status_t shortest_decimal(double value, char *digits, long *power)
{
    char text[DECIMAL_BUFFER];
    for (int count = 1; count <= DECIMAL_DIG; count++) {
        int length = snprintf(text, sizeof(text), "%.*e", count - 1, value);
        if (length < 0 || (size_t)length >= sizeof(text)) {
            return STATUS_PRECISION_LOST;
        }
        const char *exponent = strrchr(text, 'e');
        if (exponent == NULL) {
            return STATUS_PRECISION_LOST;
        }
        long rounded_power = strtol(exponent + 1, NULL, 10) - (count - 1);
        char rounded[DECIMAL_DIG + 1];
        rounded[0] = text[0];
        /* The fractional digits end immediately before 'e' in any locale. */
        memcpy(rounded + 1, exponent - (count - 1), (size_t)(count - 1));
        rounded[count] = '\0';
        if (strtod(text, NULL) == value) {
            memcpy(digits, rounded, (size_t)count + 1);
            *power = rounded_power;
            return STATUS_OK;
        }
        for (int direction = -1; direction <= 1; direction += 2) {
            memcpy(digits, rounded, (size_t)count + 1);
            long candidate_power = adjacent_decimal(digits, count, rounded_power, direction);
            length = snprintf(text, sizeof(text), "%se%ld", digits, candidate_power);
            if (length < 0 || (size_t)length >= sizeof(text)) {
                return STATUS_PRECISION_LOST;
            }
            if (strtod(text, NULL) == value) {
                *power = candidate_power;
                return STATUS_OK;
            }
        }
    }
    return STATUS_PRECISION_LOST;
}

/* Remove one factor by long division, keeping the significand in decimal. */
static int divide_exactly(char *digits, size_t count, int factor)
{
    if ((digits[count - 1] - '0') % factor != 0) {
        return 0;
    }
    int carry = 0;
    for (size_t i = 0; i < count; i++) {
        int value = carry * 10 + (digits[i] - '0');
        digits[i] = (char)('0' + value / factor);
        carry = value % factor;
    }
    return 1;
}

static int has_finite_representation(char *digits, long power, int base)
{
    /* For digits * 10^power, only the factors 2 and 5 can occur below. */
    size_t count = strlen(digits);
    for (int factor = 2; factor <= 5; factor += 3) {
        if (base % factor != 0) {
            for (long i = power; i < 0; i++) {
                if (!divide_exactly(digits, count, factor)) {
                    return 0;
                }
            }
        }
    }
    return 1;
}

static int parse_base(const char *text, int *base)
{
    int value = 0;
    for (; *text >= '0' && *text <= '9'; text++) {
        int digit = *text - '0';
        if (value > (INT_MAX - digit) / 10) {
            return 0;
        }
        value = value * 10 + digit;
    }
    if (*text != '\0' || value < 2) {
        return 0;
    }
    *base = value;
    return 1;
}

static int parse_fraction(const char *text, double *value)
{
    char *end;
    /* strtod also accepts whitespace and hexadecimal; CLI fractions are decimal. */
    if (text[0] == '\0' || strchr("+-0123456789.", text[0]) == NULL ||
        strpbrk(text, "xX") != NULL) {
        return 0;
    }
    *value = strtod(text, &end);
    return end != text && *end == '\0';
}

static status_t check_fractions(double eps, int base, size_t count, int **answers,
                                char *const *fractions, va_list *args)
{
    if (answers == NULL) {
        return STATUS_NULL_ARGUMENT;
    }
    if (base < 2) {
        return STATUS_INVALID_BASE;
    }
    if (!(eps > 0.0 && eps < 1.0)) {
        return STATUS_INVALID_EPSILON;
    }
    if (count > SIZE_MAX / sizeof(int)) {
        return STATUS_NO_MEMORY;
    }
    int *output = malloc((count == 0 ? 1 : count) * sizeof(*output));
    if (output == NULL) {
        return STATUS_NO_MEMORY;
    }
    status_t status = STATUS_OK;
    for (size_t i = 0; i < count && status == STATUS_OK; i++) {
        double value;
        if (fractions == NULL) {
            value = va_arg(*args, double);
        } else if (!parse_fraction(fractions[i], &value)) {
            status = STATUS_INVALID_NUMBER;
            break;
        }
        if (!(value > 0.0 && value < 1.0)) {
            status = STATUS_INVALID_NUMBER;
        } else {
            char digits[DECIMAL_DIG + 1];
            long power;
            status = shortest_decimal(value, digits, &power);
            if (status == STATUS_OK) {
                output[i] = has_finite_representation(digits, power, base);
            }
        }
    }
    if (status != STATUS_OK) {
        free(output);
        return status;
    }
    *answers = output;
    return STATUS_OK;
}

status_t check_finite_representation(double eps, int base, size_t count, int **answers, ...)
{
    va_list args;
    va_start(args, answers);
    status_t status = check_fractions(eps, base, count, answers, NULL, &args);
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
        return "base must be at least 2";
    case STATUS_INVALID_EPSILON:
        return "epsilon must be in (0; 1)";
    case STATUS_INVALID_NUMBER:
        return "expected a decimal fraction that converts to a double in (0; 1)";
    case STATUS_PRECISION_LOST:
        return "cannot recover a round-trip decimal";
    default:
        return "unknown error";
    }
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "Usage: %s BASE FRACTION [FRACTION ...]\n", argc > 0 ? argv[0] : "task");
        return EXIT_FAILURE;
    }
    int base;
    if (!parse_base(argv[1], &base)) {
        fprintf(stderr, "Error: BASE must be a decimal integer in 2..%d\n", INT_MAX);
        return EXIT_FAILURE;
    }
    int *answers = NULL;
    size_t count = (size_t)(argc - 2);
    status_t status = check_fractions(1e-9, base, count, &answers, argv + 2, NULL);
    if (status != STATUS_OK) {
        fprintf(stderr, "Error: %s\n", status_message(status));
        return EXIT_FAILURE;
    }
    for (size_t i = 0; i < count; i++) {
        puts(answers[i] ? "finite" : "infinite");
    }
    free(answers);
    return EXIT_SUCCESS;
}
