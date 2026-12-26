#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef enum {
    STATUS_OK,
    STATUS_NULL_ARGUMENT,
    STATUS_NO_MEMORY,
    STATUS_INVALID_ARGUMENT,
    STATUS_NOT_POSITIVE_DEFINITE
} status_t;

typedef struct {
    double *coords;
} vector_t;

typedef status_t (*norm_fn_t)(const double *coords, size_t dimension, const void *params, double *result);

typedef struct {
    double max_norm;
    vector_t *vectors;
    size_t count;
} norm_result_t;

typedef struct {
    double p;
    double eps;
} p_norm_params_t;

typedef struct {
    const double *matrix;
    double eps;
} matrix_norm_params_t;

status_t norm_inf(const double *coords, size_t dimension, const void *params, double *result)
{
    (void)params;
    if (coords == NULL || result == NULL) {
        return STATUS_NULL_ARGUMENT;
    }
    if (dimension == 0) {
        return STATUS_INVALID_ARGUMENT;
    }
    double max_value = 0.0;
    for (size_t i = 0; i < dimension; i++) {
        if (!isfinite(coords[i])) {
            return STATUS_INVALID_ARGUMENT;
        }
        double value = fabs(coords[i]);
        if (value > max_value) {
            max_value = value;
        }
    }
    *result = max_value;
    return STATUS_OK;
}

status_t norm_p(const double *coords, size_t dimension, const void *params, double *result)
{
    if (coords == NULL || params == NULL || result == NULL) {
        return STATUS_NULL_ARGUMENT;
    }
    const p_norm_params_t *settings = params;
    if (!isfinite(settings->p) || settings->p < 1.0 ||
        !isfinite(settings->eps) || settings->eps < 0.0) {
        return STATUS_INVALID_ARGUMENT;
    }
    double scale;
    status_t status = norm_inf(coords, dimension, NULL, &scale);
    if (status != STATUS_OK) {
        return status;
    }
    double length = 0.0;
    if (scale > 0.0) {
        double sum = 0.0;
        for (size_t i = 0; i < dimension; i++) {
            sum += pow(fabs(coords[i]) / scale, settings->p);
        }
        length = scale * pow(sum, 1.0 / settings->p);
        if (!isfinite(length)) {
            return STATUS_INVALID_ARGUMENT;
        }
    }
    *result = length;
    return STATUS_OK;
}

/* A = L L^T. Check all pivots, not just the form along the given vector. */
static status_t cholesky(const double *matrix, size_t n, double eps, long double *lower)
{
    for (size_t i = 0; i < n; i++) {
        for (size_t j = 0; j <= i; j++) {
            long double entry = matrix[i * n + j];
            long double mirror = matrix[j * n + i];
            if (!isfinite(entry) || !isfinite(mirror)) {
                return STATUS_INVALID_ARGUMENT;
            }
            if (fabsl(entry - mirror) > eps) {
                return STATUS_NOT_POSITIVE_DEFINITE;
            }
            if (entry != mirror) {
                entry = entry / 2 + mirror / 2;
            }
            long double diagonal = entry;
            for (size_t k = 0; k < j; k++) {
                entry -= lower[i * n + k] * lower[j * n + k];
            }
            if (!isfinite(entry)) {
                return STATUS_INVALID_ARGUMENT;
            }
            if (i == j) {
                /* Cancellation can leave a small positive residue for a zero pivot. */
                long double roundoff = j == 0 ? 0.0L :
                    fabsl(diagonal) * (4.0L * j * LDBL_EPSILON);
                if (entry <= roundoff) {
                    return STATUS_NOT_POSITIVE_DEFINITE;
                }
                lower[i * n + j] = sqrtl(entry);
            } else {
                lower[i * n + j] = entry / lower[j * n + j];
            }
        }
    }
    return STATUS_OK;
}

static status_t prepare_matrix_norm(const matrix_norm_params_t *settings, size_t dimension,
                                    long double **lower)
{
    if (settings == NULL || settings->matrix == NULL) {
        return STATUS_NULL_ARGUMENT;
    }
    if (dimension == 0 || !isfinite(settings->eps) || settings->eps < 0.0) {
        return STATUS_INVALID_ARGUMENT;
    }
    if (dimension > SIZE_MAX / sizeof(long double) / dimension) {
        return STATUS_NO_MEMORY;
    }
    *lower = malloc(dimension * dimension * sizeof(**lower));
    if (*lower == NULL) {
        return STATUS_NO_MEMORY;
    }
    status_t status = cholesky(settings->matrix, dimension, settings->eps, *lower);
    if (status != STATUS_OK) {
        free(*lower);
        *lower = NULL;
    }
    return status;
}

static status_t norm_matrix_prepared(const double *coords, size_t dimension,
                                     const long double *lower, double *result)
{
    double scale;
    status_t status = norm_inf(coords, dimension, NULL, &scale);
    if (status != STATUS_OK) {
        return status;
    }
    long double length = 0.0L;
    if (scale > 0.0) {
        for (size_t j = 0; j < dimension; j++) {
            long double component = 0.0L;
            for (size_t i = j; i < dimension; i++) {
                component += lower[i * dimension + j] * ((long double)coords[i] / scale);
            }
            length = hypotl(length, component);
        }
        length *= scale;
        if (!isfinite(length) || length > DBL_MAX) {
            return STATUS_INVALID_ARGUMENT;
        }
    }
    *result = (double)length;
    return STATUS_OK;
}

status_t norm_matrix(const double *coords, size_t dimension, const void *params, double *result)
{
    if (coords == NULL || params == NULL || result == NULL) {
        return STATUS_NULL_ARGUMENT;
    }
    long double *lower = NULL;
    status_t status = prepare_matrix_norm(params, dimension, &lower);
    if (status == STATUS_OK) {
        status = norm_matrix_prepared(coords, dimension, lower, result);
    }
    free(lower);
    return status;
}

void free_norm_results(norm_result_t *results, size_t count)
{
    if (results == NULL) {
        return;
    }
    for (size_t i = 0; i < count; i++) {
        free(results[i].vectors);
    }
    free(results);
}

static status_t compute_norm_result(const vector_t *vectors, size_t vector_count, size_t dimension,
                                    norm_fn_t function, const void *params, double eps,
                                    double *lengths, norm_result_t *result)
{
    long double *lower = NULL;
    if (function == norm_matrix) {
        status_t status = prepare_matrix_norm(params, dimension, &lower);
        if (status != STATUS_OK) {
            return status;
        }
    }
    double max_length = 0.0;
    for (size_t i = 0; i < vector_count; i++) {
        status_t status = lower != NULL
            ? norm_matrix_prepared(vectors[i].coords, dimension, lower, &lengths[i])
            : function(vectors[i].coords, dimension, params, &lengths[i]);
        if (status != STATUS_OK) {
            free(lower);
            return status;
        }
        if (!isfinite(lengths[i]) || lengths[i] < 0.0) {
            free(lower);
            return STATUS_INVALID_ARGUMENT;
        }
        if (lengths[i] > max_length) {
            max_length = lengths[i];
        }
    }
    free(lower);
    size_t count = 0;
    for (size_t i = 0; i < vector_count; i++) {
        if (max_length - lengths[i] <= eps) {
            count++;
        }
    }
    result->vectors = malloc(count * sizeof(vector_t));
    if (result->vectors == NULL) {
        return STATUS_NO_MEMORY;
    }
    result->max_norm = max_length;
    result->count = 0;
    for (size_t i = 0; i < vector_count; i++) {
        if (max_length - lengths[i] <= eps) {
            result->vectors[result->count++] = vectors[i];
        }
    }
    return STATUS_OK;
}

status_t find_longest_vectors(size_t dimension, size_t vector_count, size_t norm_count, double eps,
                              norm_result_t **results, ...)
{
    if (results == NULL) {
        return STATUS_NULL_ARGUMENT;
    }
    if (dimension == 0 || vector_count == 0 || norm_count == 0 || !isfinite(eps) || eps < 0.0) {
        return STATUS_INVALID_ARGUMENT;
    }
    if (vector_count > SIZE_MAX / sizeof(vector_t) || vector_count > SIZE_MAX / sizeof(double) ||
        norm_count > SIZE_MAX / sizeof(norm_result_t)) {
        return STATUS_NO_MEMORY;
    }
    vector_t *vectors = malloc(vector_count * sizeof(*vectors));
    double *lengths = malloc(vector_count * sizeof(*lengths));
    norm_result_t *output = calloc(norm_count, sizeof(*output));
    if (vectors == NULL || lengths == NULL || output == NULL) {
        free(vectors);
        free(lengths);
        free(output);
        return STATUS_NO_MEMORY;
    }
    status_t status = STATUS_OK;
    va_list args, check;
    va_start(args, results);
    for (size_t i = 0; i < vector_count; i++) {
        vectors[i] = va_arg(args, vector_t);
        if (vectors[i].coords == NULL) {
            status = STATUS_NULL_ARGUMENT;
        }
    }
    /* Preserve validation before any user callback, without copying arguments into arrays. */
    va_copy(check, args);
    for (size_t i = 0; i < norm_count && status == STATUS_OK; i++) {
        if (va_arg(check, norm_fn_t) == NULL) {
            status = STATUS_NULL_ARGUMENT;
        }
        (void)va_arg(check, const void *);
    }
    va_end(check);
    for (size_t i = 0; i < norm_count && status == STATUS_OK; i++) {
        norm_fn_t function = va_arg(args, norm_fn_t);
        const void *params = va_arg(args, const void *);
        status = compute_norm_result(vectors, vector_count, dimension, function, params, eps,
                                     lengths, &output[i]);
    }
    va_end(args);
    free(lengths);
    free(vectors);
    if (status != STATUS_OK) {
        free_norm_results(output, norm_count);
        return status;
    }
    *results = output;
    return STATUS_OK;
}

static const char *status_message(status_t status)
{
    switch (status) {
    case STATUS_NULL_ARGUMENT:
        return "null argument";
    case STATUS_NO_MEMORY:
        return "out of memory";
    case STATUS_INVALID_ARGUMENT:
        return "invalid argument";
    case STATUS_NOT_POSITIVE_DEFINITE:
        return "matrix is not positive definite";
    default:
        return "unknown error";
    }
}

static void print_results(const char *const *names, const norm_result_t *results, size_t norm_count,
                          size_t dimension)
{
    for (size_t i = 0; i < norm_count; i++) {
        printf("%s: max norm = %.4f, vectors: %zu\n", names[i], results[i].max_norm, results[i].count);
        for (size_t k = 0; k < results[i].count; k++) {
            printf("  (");
            for (size_t j = 0; j < dimension; j++) {
                printf(j == 0 ? "%g" : ", %g", results[i].vectors[k].coords[j]);
            }
            printf(")\n");
        }
    }
}

int main(void)
{
    double a1[] = {1, 2, 2};
    double a2[] = {3, 0, 0};
    double a3[] = {0, 3, 0};
    double a4[] = {-1, 1, 1};
    vector_t v1 = {a1};
    vector_t v2 = {a2};
    vector_t v3 = {a3};
    vector_t v4 = {a4};
    const double matrix[] = {2, 0, 0, 0, 1, 0, 0, 0, 1};
    p_norm_params_t p1 = {1.0, 1e-9};
    p_norm_params_t p2 = {2.0, 1e-9};
    matrix_norm_params_t a_params = {matrix, 1e-9};
    const char *names[] = {"inf-norm", "p=1", "p=2", "A-norm"};
    norm_result_t *results = NULL;

    status_t status = find_longest_vectors(3, 4, 4, 1e-9, &results, v1, v2, v3, v4,
                                           norm_inf, (const void *)NULL, norm_p, (const void *)&p1,
                                           norm_p, (const void *)&p2, norm_matrix, (const void *)&a_params);
    if (status != STATUS_OK) {
        fprintf(stderr, "Error: %s\n", status_message(status));
        return 1;
    }
    print_results(names, results, 4, 3);
    free_norm_results(results, 4);
    results = NULL;

    p_norm_params_t bad = {0.5, 1e-9};
    status = find_longest_vectors(3, 1, 1, 1e-9, &results, v1, norm_p, (const void *)&bad);
    if (status == STATUS_OK) {
        free_norm_results(results, 1);
    }
    printf("p=0.5: %s\n", status_message(status));
    return 0;
}
