#include <limits.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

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
#define UNSIGNED_PTRDIFF_MAX UINT_MAX
#elif PTRDIFF_MAX == LONG_MAX
typedef unsigned long unsigned_ptrdiff_t;
#define UNSIGNED_PTRDIFF_MAX ULONG_MAX
#elif PTRDIFF_MAX == LLONG_MAX
typedef unsigned long long unsigned_ptrdiff_t;
#define UNSIGNED_PTRDIFF_MAX ULLONG_MAX
#elif PTRDIFF_MAX == SHRT_MAX
typedef unsigned short unsigned_ptrdiff_t;
#define UNSIGNED_PTRDIFF_MAX USHRT_MAX
#elif PTRDIFF_MAX == SCHAR_MAX
typedef unsigned char unsigned_ptrdiff_t;
#define UNSIGNED_PTRDIFF_MAX UCHAR_MAX
#else
#error Unsupported ptrdiff_t type
#endif


typedef enum {
    STATUS_OK,
    STATUS_NULL_ARGUMENT,
    STATUS_NO_MEMORY,
    STATUS_INVALID_FORMAT,
    STATUS_INVALID_VALUE
} status_t;

typedef enum {
    FLAG_NONE,
    FLAG_RO,
    FLAG_ZR,
    FLAG_CV_LOWER,
    FLAG_CV_UPPER,
    FLAG_TO_LOWER,
    FLAG_TO_UPPER,
    FLAG_MI,
    FLAG_MU,
    FLAG_MD,
    FLAG_MF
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
    char *data;
    size_t length;
    size_t capacity;
} text_buffer_t;

static status_t buffer_reserve(text_buffer_t *buffer, size_t extra)
{
    if (extra > SIZE_MAX - buffer->length - 1) {
        return STATUS_NO_MEMORY;
    }
    size_t needed = buffer->length + extra + 1;
    if (needed <= buffer->capacity) {
        return STATUS_OK;
    }
    size_t new_capacity = buffer->capacity == 0 ? 64 : buffer->capacity;
    while (new_capacity < needed) {
        new_capacity = new_capacity > SIZE_MAX / 2 ? needed : new_capacity * 2;
    }
    char *tmp = realloc(buffer->data, new_capacity);
    if (tmp == NULL) {
        return STATUS_NO_MEMORY;
    }
    buffer->data = tmp;
    buffer->capacity = new_capacity;
    return STATUS_OK;
}

static status_t buffer_append(text_buffer_t *buffer, const char *text, size_t length)
{
    status_t status = buffer_reserve(buffer, length);
    if (status != STATUS_OK) {
        return status;
    }
    memcpy(buffer->data + buffer->length, text, length);
    buffer->length += length;
    buffer->data[buffer->length] = '\0';
    return STATUS_OK;
}

static status_t buffer_append_char(text_buffer_t *buffer, char c)
{
    return buffer_append(buffer, &c, 1);
}

static status_t append_formatted(text_buffer_t *buffer, const char *spec, ...)
{
    va_list args;
    va_list copy;
    va_start(args, spec);
    va_copy(copy, args);
    int needed = vsnprintf(NULL, 0, spec, copy);
    va_end(copy);
    status_t status = STATUS_INVALID_FORMAT;
    if (needed >= 0) {
        status = buffer_reserve(buffer, (size_t)needed);
    }
    if (needed >= 0 && status == STATUS_OK) {
        int written = vsnprintf(buffer->data + buffer->length, (size_t)needed + 1, spec, args);
        if (written == needed) {
            buffer->length += (size_t)written;
        } else {
            status = STATUS_INVALID_FORMAT;
        }
    }
    va_end(args);
    return status;
}

static status_t append_roman(text_buffer_t *buffer, int value)
{
    const int values[] = {1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1};
    const char *symbols[] = {"M", "CM", "D", "CD", "C", "XC", "L", "XL", "X", "IX", "V", "IV", "I"};
    if (value < 1 || value > 3999) {
        return STATUS_INVALID_VALUE;
    }
    for (size_t i = 0; i < 13; i++) {
        while (value >= values[i]) {
            status_t status = buffer_append(buffer, symbols[i], strlen(symbols[i]));
            if (status != STATUS_OK) {
                return status;
            }
            value -= values[i];
        }
    }
    return STATUS_OK;
}

static status_t append_zeckendorf(text_buffer_t *buffer, unsigned int value)
{
    if (value == 0) {
        return buffer_append(buffer, "01", 2);
    }
    /* The Fibonacci weights at least double every two steps. */
    unsigned int fib[2 * sizeof(value) * CHAR_BIT] = {1, 2};
    char digits[2 * sizeof(value) * CHAR_BIT] = {0};
    size_t count = value == 1 ? 1 : 2;
    while (count >= 2 && fib[count - 2] <= value - fib[count - 1]) {
        fib[count] = fib[count - 1] + fib[count - 2];
        count++;
    }
    size_t top = count - 1;
    for (size_t i = count; i > 0; i--) {
        if (fib[i - 1] <= value) {
            digits[i - 1] = 1;
            value -= fib[i - 1];
        }
    }
    for (size_t i = 0; i <= top; i++) {
        status_t status = buffer_append_char(buffer, (char)('0' + digits[i]));
        if (status != STATUS_OK) {
            return status;
        }
    }
    return buffer_append_char(buffer, '1');
}

static status_t append_in_base(text_buffer_t *buffer, int value, int base, int uppercase)
{
    char digits[sizeof(unsigned int) * CHAR_BIT];
    size_t count = 0;
    unsigned int magnitude = value < 0 ? 0u - (unsigned int)value : (unsigned int)value;
    if (base < 2 || base > 36) {
        base = 10;
    }
    do {
        unsigned int digit = magnitude % (unsigned int)base;
        digits[count++] = (char)(digit < 10 ? '0' + digit : (uppercase ? 'A' : 'a') + digit - 10);
        magnitude /= (unsigned int)base;
    } while (magnitude != 0);
    if (value < 0) {
        status_t status = buffer_append_char(buffer, '-');
        if (status != STATUS_OK) {
            return status;
        }
    }
    for (size_t i = count; i > 0; i--) {
        status_t status = buffer_append_char(buffer, digits[i - 1]);
        if (status != STATUS_OK) {
            return status;
        }
    }
    return STATUS_OK;
}

static int digit_value(char c, int uppercase)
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

static status_t parse_in_base(const char *text, int base, int uppercase, long long *value)
{
    int negative = 0;
    unsigned long long result = 0;
    if (text == NULL) {
        return STATUS_NULL_ARGUMENT;
    }
    if (base < 2 || base > 36) {
        base = 10;
    }
    if (*text == '-' || *text == '+') {
        negative = *text == '-';
        text++;
    }
    if (*text == '\0') {
        return STATUS_INVALID_VALUE;
    }
    unsigned long long negative_limit = 0ULL - (unsigned long long)LLONG_MIN;
    unsigned long long limit = negative ? negative_limit : (unsigned long long)LLONG_MAX;
    for (; *text != '\0'; text++) {
        int digit = digit_value(*text, uppercase);
        if (digit < 0 || digit >= base) {
            return STATUS_INVALID_VALUE;
        }
        if (result > (limit - (unsigned long long)digit) / (unsigned long long)base) {
            return STATUS_INVALID_VALUE;
        }
        result = result * (unsigned long long)base + (unsigned long long)digit;
    }
    if (negative && result == negative_limit) {
        *value = LLONG_MIN;
    } else {
        *value = negative ? -(long long)result : (long long)result;
    }
    return STATUS_OK;
}

static status_t append_decimal_from_base(text_buffer_t *buffer, const char *text, int base, int uppercase)
{
    long long value = 0;
    status_t status = parse_in_base(text, base, uppercase, &value);
    if (status != STATUS_OK) {
        return status;
    }
    return append_formatted(buffer, "%lld", value);
}

static status_t append_dump(text_buffer_t *buffer, const void *memory, size_t size)
{
    const unsigned char *bytes = memory;
    for (size_t i = 0; i < size; i++) {
        if (i > 0) {
            status_t status = buffer_append_char(buffer, ' ');
            if (status != STATUS_OK) {
                return status;
            }
        }
        for (int bit = CHAR_BIT - 1; bit >= 0; bit--) {
            status_t status = buffer_append_char(buffer, (char)('0' + ((bytes[i] >> bit) & 1)));
            if (status != STATUS_OK) {
                return status;
            }
        }
    }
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
    if (p[0] == 't' && p[1] == 'o') {
        return FLAG_TO_LOWER;
    }
    if (p[0] == 'T' && p[1] == 'O') {
        return FLAG_TO_UPPER;
    }
    if (p[0] == 'm' && p[1] == 'i') {
        return FLAG_MI;
    }
    if (p[0] == 'm' && p[1] == 'u') {
        return FLAG_MU;
    }
    if (p[0] == 'm' && p[1] == 'd') {
        return FLAG_MD;
    }
    if (p[0] == 'm' && p[1] == 'f') {
        return FLAG_MF;
    }
    return FLAG_NONE;
}

static status_t append_custom(text_buffer_t *buffer, flag_t flag, va_list *args)
{
    switch (flag) {
    case FLAG_RO:
        return append_roman(buffer, va_arg(*args, int));
    case FLAG_ZR:
        return append_zeckendorf(buffer, va_arg(*args, unsigned int));
    case FLAG_CV_LOWER:
    case FLAG_CV_UPPER: {
        int value = va_arg(*args, int);
        int base = va_arg(*args, int);
        return append_in_base(buffer, value, base, flag == FLAG_CV_UPPER);
    }
    case FLAG_TO_LOWER:
    case FLAG_TO_UPPER: {
        const char *text = va_arg(*args, void *);
        int base = va_arg(*args, int);
        return append_decimal_from_base(buffer, text, base, flag == FLAG_TO_UPPER);
    }
    case FLAG_MI: {
        int value = va_arg(*args, int);
        return append_dump(buffer, &value, sizeof(value));
    }
    case FLAG_MU: {
        unsigned int value = va_arg(*args, unsigned int);
        return append_dump(buffer, &value, sizeof(value));
    }
    case FLAG_MD: {
        double value = va_arg(*args, double);
        return append_dump(buffer, &value, sizeof(value));
    }
    case FLAG_MF: {
        float value = (float)va_arg(*args, double);
        return append_dump(buffer, &value, sizeof(value));
    }
    default:
        return STATUS_INVALID_FORMAT;
    }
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

static status_t append_standard_value(text_buffer_t *buffer, const char *spec,
                                      char conversion, length_t length, int stars,
                                      int width, int precision, va_list *args)
{
    /* Forward the real star arguments to libc, including negative values. */
#define FORMAT(value) (stars == 3 ? append_formatted(buffer, spec, width, precision, (value)) \
                     : stars == 2 ? append_formatted(buffer, spec, precision, (value)) \
                     : stars == 1 ? append_formatted(buffer, spec, width, (value)) \
                                  : append_formatted(buffer, spec, (value)))

    switch (conversion) {
    case 'd':
    case 'i':
        switch (length) {
        case LEN_NONE: case LEN_HH: case LEN_H: return FORMAT(va_arg(*args, int));
        case LEN_L: return FORMAT(va_arg(*args, long));
        case LEN_LL: return FORMAT(va_arg(*args, long long));
        case LEN_J: return FORMAT(va_arg(*args, intmax_t));
        case LEN_Z:
#if SIZE_MAX <= INT_MAX
            return FORMAT(va_arg(*args, int));
#else
            return FORMAT(va_arg(*args, signed_size_t));
#endif
        case LEN_T:
#if PTRDIFF_MAX < INT_MAX
            return FORMAT(va_arg(*args, int));
#else
            return FORMAT(va_arg(*args, ptrdiff_t));
#endif
        default: break;
        }
        break;
    case 'u':
    case 'o':
    case 'x':
    case 'X':
        switch (length) {
        case LEN_HH:
#if UCHAR_MAX <= INT_MAX
            return FORMAT(va_arg(*args, int));
#else
            return FORMAT(va_arg(*args, unsigned int));
#endif
        case LEN_H:
#if USHRT_MAX <= INT_MAX
            return FORMAT(va_arg(*args, int));
#else
            return FORMAT(va_arg(*args, unsigned int));
#endif
        case LEN_NONE: return FORMAT(va_arg(*args, unsigned int));
        case LEN_L: return FORMAT(va_arg(*args, unsigned long));
        case LEN_LL: return FORMAT(va_arg(*args, unsigned long long));
        case LEN_J: return FORMAT(va_arg(*args, uintmax_t));
        case LEN_Z:
#if SIZE_MAX <= INT_MAX
            return FORMAT(va_arg(*args, int));
#else
            return FORMAT(va_arg(*args, size_t));
#endif
        case LEN_T:
#if UNSIGNED_PTRDIFF_MAX <= INT_MAX
            return FORMAT(va_arg(*args, int));
#else
            return FORMAT(va_arg(*args, unsigned_ptrdiff_t));
#endif
        default: break;
        }
        break;
    case 'c':
        if (length == LEN_NONE) {
            return FORMAT(va_arg(*args, int));
        }
        if (length == LEN_L) {
#if WINT_MAX < INT_MAX
            return FORMAT(va_arg(*args, int));
#else
            return FORMAT(va_arg(*args, wint_t));
#endif
        }
        break;
    case 's':
        if (length == LEN_NONE) {
            return FORMAT((const char *)va_arg(*args, void *));
        }
        if (length == LEN_L) {
            return FORMAT(va_arg(*args, wchar_t *));
        }
        break;
    case 'p':
        if (length == LEN_NONE) {
            return FORMAT(va_arg(*args, void *));
        }
        break;
    case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A':
        if (length == LEN_BIG_L) {
            return FORMAT(va_arg(*args, long double));
        }
        if (length == LEN_NONE || length == LEN_L) {
            return FORMAT(va_arg(*args, double));
        }
        break;
    }
#undef FORMAT
    return STATUS_INVALID_FORMAT;
}

static status_t append_standard(text_buffer_t *buffer, const char **cursor, va_list *args)
{
    const char *start = *cursor - 1;
    const char *p = *cursor;
    int stars = 0;
    while (*p != '\0' && strchr("-+ #0", *p) != NULL) {
        p++;
    }
    if (*p == '*') {
        stars |= 1;
        p++;
    } else {
        while (*p >= '0' && *p <= '9') {
            p++;
        }
    }
    if (*p == '.') {
        p++;
        if (*p == '*') {
            stars |= 2;
            p++;
        } else {
            while (*p >= '0' && *p <= '9') {
                p++;
            }
        }
    }
    int has_options = p != *cursor;
    length_t length = parse_length(&p);
    char conversion = *p;
    if (conversion == '\0') {
        return STATUS_INVALID_FORMAT;
    }
    *cursor = ++p;
    if (conversion == 'n') {
        return has_options ? STATUS_INVALID_FORMAT : store_count(buffer->length, length, args);
    }
    if (conversion == '%') {
        return has_options || length != LEN_NONE ? STATUS_INVALID_FORMAT : buffer_append_char(buffer, '%');
    }

    int width = (stars & 1) ? va_arg(*args, int) : 0;
    int precision = (stars & 2) ? va_arg(*args, int) : 0;
    size_t spec_length = (size_t)(p - start);
    char local_spec[64];
    char *spec = spec_length < sizeof(local_spec) ? local_spec : malloc(spec_length + 1);
    if (spec == NULL) {
        return STATUS_NO_MEMORY;
    }
    memcpy(spec, start, spec_length);
    spec[spec_length] = '\0';
    status_t status = append_standard_value(buffer, spec, conversion, length, stars, width, precision, args);
    if (spec != local_spec) {
        free(spec);
    }
    return status;
}

static status_t format_into(text_buffer_t *buffer, const char *format, va_list *args)
{
    status_t status = buffer_append(buffer, "", 0);
    const char *p = format;
    while (status == STATUS_OK && *p != '\0') {
        if (*p != '%') {
            status = buffer_append_char(buffer, *p++);
            continue;
        }
        p++;
        flag_t flag = detect_flag(p);
        if (flag != FLAG_NONE) {
            status = append_custom(buffer, flag, args);
            p += 2;
        } else {
            status = append_standard(buffer, &p, args);
        }
    }
    return status;
}

int overfprintf(FILE *stream, const char *format, ...)
{
    if (stream == NULL || format == NULL) {
        return -1;
    }
    text_buffer_t buffer = {NULL, 0, 0};
    va_list args;
    va_start(args, format);
    status_t status = format_into(&buffer, format, &args);
    va_end(args);
    int written = -1;
    if (status == STATUS_OK && buffer.length <= (size_t)INT_MAX
        && fwrite(buffer.data, 1, buffer.length, stream) == buffer.length) {
        written = (int)buffer.length;
    }
    free(buffer.data);
    return written;
}

int oversprintf(char *str, const char *format, ...)
{
    if (str == NULL || format == NULL) {
        return -1;
    }
    text_buffer_t buffer = {NULL, 0, 0};
    va_list args;
    va_start(args, format);
    status_t status = format_into(&buffer, format, &args);
    va_end(args);
    int written = -1;
    if (status == STATUS_OK && buffer.length <= (size_t)INT_MAX) {
        memcpy(str, buffer.data, buffer.length + 1);
        written = (int)buffer.length;
    }
    free(buffer.data);
    return written;
}

int main(void)
{
    char text[256];
    int count = 0;

    count = overfprintf(stdout, "Roman: %Ro %Ro %Ro\n", 1994, 4, 3999);
    printf("written: %d\n", count);
    overfprintf(stdout, "Zeckendorf: %Zr %Zr %Zr\n", 9u, 1u, 100u);
    overfprintf(stdout, "Base: %Cv %CV %Cv %Cv %Cv\n", 255, 16, 255, 16, -255, 2, 35, 36, 99, 1);
    overfprintf(stdout, "To decimal: %to %TO %to\n", "ff", 16, "FF", 16, "-101", 2);
    overfprintf(stdout, "Dump int: %mi\n", 5);
    overfprintf(stdout, "Dump uint: %mu\n", 4294967295u);
    overfprintf(stdout, "Dump float: %mf\n", 1.5f);
    overfprintf(stdout, "Dump double: %md\n", 1.5);
    overfprintf(stdout, "Standard: [%5d] [%-6.2f] [%s] [%c] [%x] [%*d] [%ld] [%%]\n",
                42, 3.14159, "text", 'z', 255u, 6, 7, 123456789L);

    count = oversprintf(text, "sprintf: %Ro | %Zr | %Cv | %mi | %d", 14, 12u, 31, 2, -1, 77);
    printf("%s\n", text);
    printf("length: %d\n", count);

    count = oversprintf(text, "bad value: %Ro", 0);
    printf("Ro(0) result: %d\n", count);
    count = oversprintf(text, "bad digit: %to", "xyz", 16);
    printf("to(xyz) result: %d\n", count);
    return 0;
}
