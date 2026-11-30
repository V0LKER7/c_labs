#include <stdint.h>
#include <stdio.h>

/* Sign, up to 64 binary digits, and the terminator. */
enum { RESULT_CAPACITY = 66 };
typedef enum { OK, INVALID, OUT_OF_RANGE, IO_ERROR } Status;

static Status parse_decimal(const char *text, int64_t *out)
{
    if (!text || !out)
        return INVALID;

    int negative = *text == '-';
    if (negative || *text == '+')
        ++text;
    if (!*text)
        return INVALID;

    uint64_t magnitude = 0;
    uint64_t limit = negative ? (uint64_t)INT64_MAX + 1 : INT64_MAX;
    for (; *text; ++text) {
        if (*text < '0' || *text > '9')
            return INVALID;
        unsigned digit = (unsigned)(*text - '0');
        if (magnitude > (limit - digit) / 10)
            return OUT_OF_RANGE;
        magnitude = magnitude * 10 + digit;
    }

    if (negative)
        *out = magnitude == limit ? INT64_MIN : -(int64_t)magnitude;
    else
        *out = (int64_t)magnitude;
    return OK;
}

static uint64_t bit_add(uint64_t a, uint64_t b)
{
    while (b) {
        uint64_t carry = (a & b) << 1;
        a ^= b;
        b = carry;
    }
    return a;
}

static Status convert(int64_t number, unsigned r, char *out, size_t capacity)
{
    if (!out || r < 1 || r > 5)
        return INVALID;
    if (capacity < RESULT_CAPACITY)
        return OUT_OF_RANGE;

    const char digits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUV";
    char reversed[RESULT_CAPACITY];
    uint64_t used = 0, written = 0;
    uint64_t value = (uint64_t)number;
    if (number < 0) {
        value = bit_add(~value, 1);
        out[0] = '-';
        written = 1;
    }
    uint64_t mask = bit_add(UINT64_MAX, UINT64_C(1) << r);
    do {
        reversed[used] = digits[value & mask];
        used = bit_add(used, 1);
        value >>= r;
    } while (value);

    while (used) {
        used = bit_add(used, UINT64_MAX);
        out[written] = reversed[used];
        written = bit_add(written, 1);
    }
    out[written] = '\0';
    return OK;
}

int main(int argc, char *argv[])
{
    if (argc != 3) {
        fputs("Usage: task <signed decimal integer> <r: 1..5>\n", stderr);
        return 1;
    }

    int64_t number, r;
    char result[RESULT_CAPACITY];
    Status status = parse_decimal(argv[1], &number);
    if (status == OK)
        status = parse_decimal(argv[2], &r);
    if (status == OK)
        status = r >= 1 && r <= 5 ? convert(number, (unsigned)r, result,
                                            sizeof(result)) : INVALID;
    if (status == OK && (puts(result) == EOF || fflush(stdout) == EOF))
        status = IO_ERROR;

    if (status != OK) {
        fputs(status == IO_ERROR ? "Cannot write result.\n" :
              status == OUT_OF_RANGE ? "Integer out of range.\n" :
              "Expected a decimal integer and r in 1..5.\n", stderr);
        return 1;
    }
    return 0;
}
