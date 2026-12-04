#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    STATUS_OK,
    STATUS_NULL_ARGUMENT,
    STATUS_NO_MEMORY,
    STATUS_INVALID_EPSILON,
    STATUS_INVALID_DEGREE,
    STATUS_INVALID_CENTER,
    STATUS_INVALID_COEFFICIENT,
    STATUS_NONFINITE_RESULT
} status_t;

static int parse_double(const char *text, double *value)
{
    char *end;
    if (text[0] == '\0' || strchr("+-0123456789.", text[0]) == NULL ||
        strpbrk(text, "xX") != NULL) {
        return 0;
    }
    *value = strtod(text, &end);
    if (end == text || *end != '\0' || !isfinite(*value)) {
        return 0;
    }
    if (*value == 0.0) {
        /* Distinguish genuine zero from a nonzero significand rounded to zero. */
        for (; *text != '\0' && *text != 'e' && *text != 'E'; text++) {
            if (*text >= '1' && *text <= '9') {
                return 0;
            }
        }
    }
    return 1;
}

static int matches_degree(const char *text, int expected)
{
    if (*text == '\0') {
        return 0;
    }
    int degree = 0;
    for (; *text >= '0' && *text <= '9'; text++) {
        int digit = *text - '0';
        if (degree > expected / 10 || (degree == expected / 10 && digit > expected % 10)) {
            return 0;
        }
        degree = degree * 10 + digit;
    }
    return *text == '\0' && degree == expected;
}

static status_t shift_coefficients(double eps, double a, double **result, int degree,
                                   char *const *inputs, va_list *args)
{
    if (result == NULL) {
        return STATUS_NULL_ARGUMENT;
    }
    if (!isfinite(eps) || eps < 0.0) {
        return STATUS_INVALID_EPSILON;
    }
    if (degree < 0) {
        return STATUS_INVALID_DEGREE;
    }
    if (!isfinite(a)) {
        return STATUS_INVALID_CENTER;
    }
    if ((uintmax_t)degree >= SIZE_MAX / sizeof(double)) {
        return STATUS_NO_MEMORY;
    }
    size_t size = (size_t)degree + 1;
    double *coefficients = malloc(size * sizeof(*coefficients));
    if (coefficients == NULL) {
        return STATUS_NO_MEMORY;
    }
    for (size_t i = 0; i < size; i++) {
        if (inputs == NULL) {
            coefficients[i] = va_arg(*args, double);
        } else if (!parse_double(inputs[i], &coefficients[i])) {
            free(coefficients);
            return STATUS_INVALID_COEFFICIENT;
        }
        if (!isfinite(coefficients[i])) {
            free(coefficients);
            return STATUS_INVALID_COEFFICIENT;
        }
    }
    for (size_t i = 0; i < size; i++) {
        for (size_t j = size - 1; j > i; j--) {
            coefficients[j - 1] += a * coefficients[j];
        }
        if (!isfinite(coefficients[i])) {
            free(coefficients);
            return STATUS_NONFINITE_RESULT;
        }
        if (fabs(coefficients[i]) < eps) {
            coefficients[i] = 0.0;
        }
    }
    *result = coefficients;
    return STATUS_OK;
}

status_t shift_polynomial(double eps, double a, double **result, int degree, ...)
{
    va_list args;
    va_start(args, degree);
    status_t status = shift_coefficients(eps, a, result, degree, NULL, &args);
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
    case STATUS_INVALID_EPSILON:
        return "epsilon must be finite and nonnegative";
    case STATUS_INVALID_DEGREE:
        return "degree must not be negative";
    case STATUS_INVALID_CENTER:
        return "shift center must be finite";
    case STATUS_INVALID_COEFFICIENT:
        return "coefficients must be finite decimal numbers and must not underflow to zero";
    case STATUS_NONFINITE_RESULT:
        return "shift produced a non-finite coefficient";
    default:
        return "unknown error";
    }
}

int main(int argc, char **argv)
{
    if (argc < 5) {
        fprintf(stderr, "Usage: %s EPS A DEGREE F0 [F1 ... Fn]\n", argc > 0 ? argv[0] : "task");
        return EXIT_FAILURE;
    }
    int degree = argc - 5;
    if (!matches_degree(argv[3], degree)) {
        fprintf(stderr, "Error: DEGREE must be a nonnegative decimal integer matching the coefficient count minus one\n");
        return EXIT_FAILURE;
    }
    double eps, a;
    if (!parse_double(argv[1], &eps) || eps < 0.0) {
        fprintf(stderr, "Error: EPS must be a finite nonnegative decimal and must not underflow to zero\n");
        return EXIT_FAILURE;
    }
    if (!parse_double(argv[2], &a)) {
        fprintf(stderr, "Error: A must be a finite decimal and must not underflow to zero\n");
        return EXIT_FAILURE;
    }
    double *result = NULL;
    status_t status = shift_coefficients(eps, a, &result, degree, argv + 4, NULL);
    if (status != STATUS_OK) {
        fprintf(stderr, "Error: %s\n", status_message(status));
        return EXIT_FAILURE;
    }
    for (int i = 0; i <= degree; i++) {
        printf("%s%.*g", i == 0 ? "" : " ", DECIMAL_DIG, result[i]);
    }
    putchar('\n');
    free(result);
    return EXIT_SUCCESS;
}
