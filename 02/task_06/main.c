#include <ctype.h>
#include <limits.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define MAX_ROMAN_LENGTH 32

/* C99 has no names for these corresponding integer types. Select the
 * usual ABI typedefs by their limits (int on ILP32, long on LP64). */
#if SIZE_MAX == UINT_MAX
typedef int signed_size_t;
#elif SIZE_MAX == ULONG_MAX
typedef long signed_size_t;
#elif SIZE_MAX == ULLONG_MAX
typedef long long signed_size_t;
#elif SIZE_MAX == USHRT_MAX
typedef short signed_size_t;
#elif SIZE_MAX == UCHAR_MAX
typedef signed char signed_size_t;
#else
#error Unsupported size_t type
#endif

#if PTRDIFF_MAX == INT_MAX
typedef unsigned int unsigned_ptrdiff_t;
#elif PTRDIFF_MAX == LONG_MAX
typedef unsigned long unsigned_ptrdiff_t;
#elif PTRDIFF_MAX == LLONG_MAX
typedef unsigned long long unsigned_ptrdiff_t;
#elif PTRDIFF_MAX == SHRT_MAX
typedef unsigned short unsigned_ptrdiff_t;
#elif PTRDIFF_MAX == SCHAR_MAX
typedef unsigned char unsigned_ptrdiff_t;
#else
#error Unsupported ptrdiff_t type
#endif

typedef enum {
    STATUS_OK,
    STATUS_NULL_ARGUMENT,
    STATUS_INPUT_END,
    STATUS_MATCH_FAILURE,
    STATUS_INVALID_FORMAT,
    STATUS_NO_MEMORY
} status_t;

typedef enum {
    FLAG_NONE,
    FLAG_RO,
    FLAG_ZR,
    FLAG_CV_LOWER,
    FLAG_CV_UPPER
} flag_t;

typedef enum {
    LEN_NONE,
    LEN_HH,
    LEN_H,
    LEN_L,
    LEN_LL,
    LEN_J,
    LEN_Z,
    LEN_T,
    LEN_BIG_L
} length_t;

typedef struct {
    FILE *stream;
    const char *text;
    size_t position;
} source_t;

static int source_peek(source_t *source)
{
    if (source->stream != NULL) {
        int c = fgetc(source->stream);
        if (c != EOF) {
            ungetc(c, source->stream);
        }
        return c;
    }
    unsigned char c = (unsigned char)source->text[source->position];
    return c == '\0' ? EOF : (int)c;
}

static void source_advance(source_t *source)
{
    if (source->stream != NULL) {
        if (fgetc(source->stream) == EOF) {
            return;
        }
    }
    source->position++;
}

static void skip_spaces(source_t *source)
{
    int c = source_peek(source);
    while (c != EOF && isspace(c)) {
        source_advance(source);
        c = source_peek(source);
    }
}

static int roman_value(int c)
{
    switch (c) {
    case 'I':
        return 1;
    case 'V':
        return 5;
    case 'X':
        return 10;
    case 'L':
        return 50;
    case 'C':
        return 100;
    case 'D':
        return 500;
    case 'M':
        return 1000;
    default:
        return 0;
    }
}

static status_t scan_roman(source_t *source, int *value)
{
    char symbols[MAX_ROMAN_LENGTH];
    size_t count = 0;
    skip_spaces(source);
    int c = source_peek(source);
    if (c == EOF) {
        return STATUS_INPUT_END;
    }
    while (c != EOF && roman_value(c) > 0 && count < MAX_ROMAN_LENGTH) {
        symbols[count++] = (char)c;
        source_advance(source);
        c = source_peek(source);
    }
    if (count == 0) {
        return STATUS_MATCH_FAILURE;
    }
    int total = 0;
    int previous = 0;
    for (size_t i = count; i > 0; i--) {
        int current = roman_value(symbols[i - 1]);
        total += current < previous ? -current : current;
        previous = current;
    }
    *value = total;
    return STATUS_OK;
}

static status_t scan_zeckendorf(source_t *source, unsigned int *value)
{
    unsigned int previous = 1;
    unsigned int current = 1;
    unsigned int total = 0;
    int previous_one = 0;
    skip_spaces(source);
    for (size_t index = 0; ; index++) {
        int c = source_peek(source);
        if (c == EOF) {
            return index == 0 ? STATUS_INPUT_END : STATUS_MATCH_FAILURE;
        }
        if (c != '0' && c != '1') {
            return STATUS_MATCH_FAILURE;
        }
        if (c == '1' && previous_one) {
            source_advance(source);
            *value = total;
            return STATUS_OK;
        }
        if (current == 0 || (c == '1' && current > UINT_MAX - total)) {
            return STATUS_MATCH_FAILURE;
        }
        source_advance(source);
        if (c == '1') {
            /* 01 is the zero code only at the end of a run of bits. */
            if (index == 1 && total == 0) {
                int next = source_peek(source);
                if (next != '0' && next != '1') {
                    if (source->stream != NULL && ferror(source->stream)) {
                        return STATUS_INPUT_END;
                    }
                    *value = 0;
                    return STATUS_OK;
                }
            }
            total += current;
        }
        previous_one = c == '1';
        unsigned int following = previous <= UINT_MAX - current ? previous + current : 0;
        previous = current;
        current = following;
    }
}

static int digit_value(int c, int uppercase)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (!uppercase && c >= 'a' && c <= 'z') {
        return c - 'a' + 10;
    }
    if (uppercase && c >= 'A' && c <= 'Z') {
        return c - 'A' + 10;
    }
    return -1;
}

static status_t scan_in_base(source_t *source, int base, int uppercase, int *value)
{
    unsigned int result = 0;
    int negative = 0;
    int has_digit = 0;
    int overflow = 0;
    if (base < 2 || base > 36) {
        base = 10;
    }
    skip_spaces(source);
    int c = source_peek(source);
    if (c == EOF) {
        return STATUS_INPUT_END;
    }
    if (c == '-' || c == '+') {
        negative = c == '-';
        source_advance(source);
        c = source_peek(source);
    }
    const unsigned int magnitude_min = 0u - (unsigned int)INT_MIN;
    unsigned int limit = negative ? magnitude_min : (unsigned int)INT_MAX;
    int digit;
    while ((digit = digit_value(c, uppercase)) >= 0 && digit < base) {
        if (result > (limit - (unsigned int)digit) / (unsigned int)base) {
            overflow = 1;
        }
        if (!overflow) {
            result = result * (unsigned int)base + (unsigned int)digit;
        }
        has_digit = 1;
        source_advance(source);
        c = source_peek(source);
    }
    if (!has_digit || overflow) {
        return STATUS_MATCH_FAILURE;
    }
    *value = negative ? (result == magnitude_min ? INT_MIN : -(int)result) : (int)result;
    return STATUS_OK;
}

static flag_t detect_flag(const char *p)
{
    if (p[0] == 'R' && p[1] == 'o') {
        return FLAG_RO;
    }
    if (p[0] == 'Z' && p[1] == 'r') {
        return FLAG_ZR;
    }
    if (p[0] == 'C' && p[1] == 'v') {
        return FLAG_CV_LOWER;
    }
    if (p[0] == 'C' && p[1] == 'V') {
        return FLAG_CV_UPPER;
    }
    return FLAG_NONE;
}

static length_t parse_length(const char **cursor)
{
    const char *p = *cursor;
    length_t length;
    switch (*p) {
    case 'h': length = p[1] == 'h' ? LEN_HH : LEN_H; break;
    case 'l': length = p[1] == 'l' ? LEN_LL : LEN_L; break;
    case 'j': length = LEN_J; break;
    case 'z': length = LEN_Z; break;
    case 't': length = LEN_T; break;
    case 'L': length = LEN_BIG_L; break;
    default: return LEN_NONE;
    }
    *cursor += (length == LEN_HH || length == LEN_LL) ? 2 : 1;
    return length;
}

static status_t store_count(size_t count, length_t length, va_list *args)
{
#define STORE(type) do { \
    type *target = va_arg(*args, type *); \
    if (target == NULL) { \
        return STATUS_NULL_ARGUMENT; \
    } \
    *target = (type)count; \
    return STATUS_OK; \
} while (0)

    switch (length) {
    case LEN_NONE: STORE(int);
    case LEN_HH: STORE(signed char);
    case LEN_H: STORE(short);
    case LEN_L: STORE(long);
    case LEN_LL: STORE(long long);
    case LEN_J: STORE(intmax_t);
    case LEN_Z: STORE(signed_size_t);
    case LEN_T: STORE(ptrdiff_t);
    default: return STATUS_INVALID_FORMAT;
    }
#undef STORE
}

static int scan_item(source_t *source, const char *spec, ...)
{
    va_list args;
    va_start(args, spec);
    int result = source->stream != NULL ? vfscanf(source->stream, spec, args)
                                       : vsscanf(source->text + source->position, spec, args);
    va_end(args);
    return result;
}

static int valid_conversion(char conversion, length_t length)
{
    switch (conversion) {
    case 'd': case 'i': case 'u': case 'o': case 'x': case 'X':
        return length != LEN_BIG_L;
    case 'c': case 's': case '[':
        return length == LEN_NONE || length == LEN_L;
    case 'p':
        return length == LEN_NONE;
    case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A':
        return length == LEN_NONE || length == LEN_L || length == LEN_BIG_L;
    default:
        return 0;
    }
}

static int scan_target(source_t *source, const char *spec, char conversion,
                       length_t length, intmax_t *consumed, va_list *args)
{
#define SCAN(type) scan_item(source, spec, va_arg(*args, type *), consumed)
    switch (conversion) {
    case 'd': case 'i':
        switch (length) {
        case LEN_HH: return SCAN(signed char);
        case LEN_H: return SCAN(short);
        case LEN_L: return SCAN(long);
        case LEN_LL: return SCAN(long long);
        case LEN_J: return SCAN(intmax_t);
        case LEN_Z: return SCAN(signed_size_t);
        case LEN_T: return SCAN(ptrdiff_t);
        default: return SCAN(int);
        }
    case 'u': case 'o': case 'x': case 'X':
        switch (length) {
        case LEN_HH: return SCAN(unsigned char);
        case LEN_H: return SCAN(unsigned short);
        case LEN_L: return SCAN(unsigned long);
        case LEN_LL: return SCAN(unsigned long long);
        case LEN_J: return SCAN(uintmax_t);
        case LEN_Z: return SCAN(size_t);
        case LEN_T: return SCAN(unsigned_ptrdiff_t);
        default: return SCAN(unsigned int);
        }
    case 'c': case 's': case '[':
        return length == LEN_L ? SCAN(wchar_t) : SCAN(char);
    case 'p':
        return SCAN(void *);
    default: /* Floating-point conversion, checked by valid_conversion. */
        if (length == LEN_BIG_L) {
            return SCAN(long double);
        }
        return length == LEN_L ? SCAN(double) : SCAN(float);
    }
#undef SCAN
}

static status_t scan_standard(source_t *source, const char **cursor, va_list *args, int *assigned)
{
    const char *start = *cursor - 1;
    const char *p = *cursor;
    int suppressed = *p == '*';
    p += suppressed;
    while (*p >= '0' && *p <= '9') {
        p++;
    }
    int has_options = p != *cursor;
    length_t length = parse_length(&p);
    char conversion = *p;
    if (conversion == '\0') {
        return STATUS_INVALID_FORMAT;
    }
    p++;
    if (conversion == 'n') {
        *cursor = p;
        return has_options ? STATUS_INVALID_FORMAT : store_count(source->position, length, args);
    }
    if (conversion == '%') {
        if (length != LEN_NONE || has_options) {
            return STATUS_INVALID_FORMAT;
        }
        suppressed = 1;
    } else if (!valid_conversion(conversion, length)) {
        return STATUS_INVALID_FORMAT;
    }
    if (conversion == '[') {
        if (*p == '^') {
            p++;
        }
        if (*p == ']') {
            p++;
        }
        p = strchr(p, ']');
        if (p == NULL) {
            return STATUS_INVALID_FORMAT;
        }
        p++;
    }
    *cursor = p;

    /* Append an internal count conversion after the original directive. */
    size_t spec_length = (size_t)(p - start);
    char local_spec[64];
    size_t bytes = spec_length + sizeof("%jn");
    char *spec = bytes <= sizeof(local_spec) ? local_spec : malloc(bytes);
    if (spec == NULL) {
        return STATUS_NO_MEMORY;
    }
    memcpy(spec, start, spec_length);
    memcpy(spec + spec_length, "%jn", sizeof("%jn"));
    intmax_t consumed = -1;
    int result = suppressed ? scan_item(source, spec, &consumed)
                            : scan_target(source, spec, conversion, length, &consumed, args);
    if (spec != local_spec) {
        free(spec);
    }
    if (consumed < 0) {
        return result == EOF ? STATUS_INPUT_END : STATUS_MATCH_FAILURE;
    }
    source->position += (size_t)consumed;
    if (!suppressed) {
        (*assigned)++;
    }
    return STATUS_OK;
}

static status_t scan_custom(source_t *source, flag_t flag, va_list *args)
{
    status_t status = STATUS_OK;
    if (flag == FLAG_RO) {
        int *target = va_arg(*args, int *);
        if (target == NULL) {
            return STATUS_NULL_ARGUMENT;
        }
        int value = 0;
        status = scan_roman(source, &value);
        if (status == STATUS_OK) {
            *target = value;
        }
    } else if (flag == FLAG_ZR) {
        unsigned int *target = va_arg(*args, unsigned int *);
        if (target == NULL) {
            return STATUS_NULL_ARGUMENT;
        }
        unsigned int value = 0;
        status = scan_zeckendorf(source, &value);
        if (status == STATUS_OK) {
            *target = value;
        }
    } else {
        int *target = va_arg(*args, int *);
        int base = va_arg(*args, int);
        if (target == NULL) {
            return STATUS_NULL_ARGUMENT;
        }
        int value = 0;
        status = scan_in_base(source, base, flag == FLAG_CV_UPPER, &value);
        if (status == STATUS_OK) {
            *target = value;
        }
    }
    return status;
}

static status_t scan_literal(source_t *source, char expected)
{
    int c = source_peek(source);
    if (c == EOF) {
        return STATUS_INPUT_END;
    }
    if (c != (unsigned char)expected) {
        return STATUS_MATCH_FAILURE;
    }
    source_advance(source);
    return STATUS_OK;
}

static status_t scan_format(source_t *source, const char *format, va_list *args, int *assigned)
{
    status_t status = STATUS_OK;
    const char *p = format;
    while (status == STATUS_OK && *p != '\0') {
        if (isspace((unsigned char)*p)) {
            skip_spaces(source);
            p++;
        } else if (*p != '%') {
            status = scan_literal(source, *p++);
        } else {
            p++;
            flag_t flag = detect_flag(p);
            if (flag != FLAG_NONE) {
                status = scan_custom(source, flag, args);
                if (status == STATUS_OK) {
                    (*assigned)++;
                }
                p += 2;
            } else {
                status = scan_standard(source, &p, args, assigned);
            }
        }
    }
    return status;
}

static int result_code(status_t status, int assigned)
{
    if (status == STATUS_INVALID_FORMAT || status == STATUS_NO_MEMORY || status == STATUS_NULL_ARGUMENT) {
        return EOF;
    }
    if (status == STATUS_INPUT_END && assigned == 0) {
        return EOF;
    }
    return assigned;
}

int overfscanf(FILE *stream, const char *format, ...)
{
    if (stream == NULL || format == NULL) {
        return EOF;
    }
    source_t source = {stream, NULL, 0};
    int assigned = 0;
    va_list args;
    va_start(args, format);
    status_t status = scan_format(&source, format, &args, &assigned);
    va_end(args);
    return result_code(status, assigned);
}

int oversscanf(const char *str, const char *format, ...)
{
    if (str == NULL || format == NULL) {
        return EOF;
    }
    source_t source = {NULL, str, 0};
    int assigned = 0;
    va_list args;
    va_start(args, format);
    status_t status = scan_format(&source, format, &args, &assigned);
    va_end(args);
    return result_code(status, assigned);
}

int main(void)
{
    int roman = 0;
    unsigned int zeckendorf = 0;
    int lower = 0;
    int upper = 0;
    int plain = 0;
    char word[32] = "";

    int count = oversscanf("MCMXCIV 100011 -ff 7F 42 hello", "%Ro %Zr %Cv %CV %d %31s",
                           &roman, &zeckendorf, &lower, 16, &upper, 16, &plain, word);
    printf("assigned: %d\n", count);
    printf("roman=%d zeckendorf=%u lower=%d upper=%d plain=%d word=%s\n",
           roman, zeckendorf, lower, upper, plain, word);

    int binary = 0;
    int invalid_base = 0;
    count = oversscanf("1011 77", "%Cv %Cv", &binary, 2, &invalid_base, 99);
    printf("assigned: %d binary=%d invalid_base_as_10=%d\n", count, binary, invalid_base);

    int number = 0;
    int skipped_roman = 0;
    count = oversscanf("x=XLII;", "x=%Ro;", &skipped_roman);
    printf("assigned: %d literal_match_roman=%d\n", count, skipped_roman);
    count = oversscanf("abc", "%Ro", &number);
    printf("no roman digits: %d\n", count);
    count = oversscanf("", "%Ro", &number);
    printf("empty input: %d\n", count);

    FILE *file = tmpfile();
    if (file == NULL) {
        fprintf(stderr, "Error: cannot create temporary file\n");
        return 1;
    }
    if (fputs("MMXXVI 1011 zz 3.5 end\n", file) == EOF || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        fprintf(stderr, "Error: cannot prepare temporary file\n");
        return 1;
    }
    unsigned int fib = 0;
    int base36 = 0;
    double real = 0.0;
    char tail[16] = "";
    roman = 0;
    count = overfscanf(file, "%Ro %Zr %Cv %lf %15s", &roman, &fib, &base36, 36, &real, tail);
    printf("file assigned: %d roman=%d zeckendorf=%u base36=%d real=%.1f tail=%s\n",
           count, roman, fib, base36, real, tail);
    int read_error = ferror(file);
    if (fclose(file) == EOF || read_error) {
        fprintf(stderr, "Error: temporary file I/O failed\n");
        return 1;
    }
    return 0;
}
