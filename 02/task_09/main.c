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

status_t check_finite_representation(double eps, int base, size_t count, int **answers, ...)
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
    va_list args;
    va_start(args, answers);
    for (size_t i = 0; i < count && status == STATUS_OK; i++) {
        double value = va_arg(args, double);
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
    va_end(args);
    if (status != STATUS_OK) {
        free(output);
        return status;
    }
    *answers = output;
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
        return "base must be at least 2";
    case STATUS_INVALID_EPSILON:
        return "epsilon must be in (0; 1)";
    case STATUS_INVALID_NUMBER:
        return "number must be in (0; 1)";
    case STATUS_PRECISION_LOST:
        return "cannot recover a round-trip decimal";
    default:
        return "unknown error";
    }
}

int main(void)
{
    int *answers = NULL;
    const double values[] = {0.5, 0.1, 0.25, 0.333333333333, 0.125, 0.2, 0.375, 0.123456};
    const int bases[] = {2, 3, 10, 12};
    for (size_t b = 0; b < 4; b++) {
        status_t status = check_finite_representation(1e-9, bases[b], 8, &answers, values[0], values[1],
                                                      values[2], values[3], values[4], values[5],
                                                      values[6], values[7]);
        if (status != STATUS_OK) {
            fprintf(stderr, "Error: %s\n", status_message(status));
            return 1;
        }
        printf("base %d:\n", bases[b]);
        for (size_t i = 0; i < 8; i++) {
            printf("  %.12g -> %s\n", values[i], answers[i] ? "finite" : "infinite");
        }
        free(answers);
        answers = NULL;
    }
    printf("invalid number: %s\n",
           status_message(check_finite_representation(1e-9, 10, 1, &answers, 1.5)));
    printf("invalid base: %s\n",
           status_message(check_finite_representation(1e-9, 1, 1, &answers, 0.5)));
    return 0;
}
