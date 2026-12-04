#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* A minute m is stored at Fenwick index m + 1. */
enum { MINUTES = 24 * 60, TOP_STEP = 1024 };
typedef enum { OK, INVALID, OUT_OF_RANGE, NO_MEMORY, IO_ERROR } Status;

typedef struct {
    uintmax_t id;
    unsigned start, finish;
} Talk;

static Status parse_time(const char *text, unsigned *out)
{
    if (!text || !out)
        return INVALID;
    for (unsigned i = 0; i < 5; ++i) {
        if (i == 2 ? text[i] != ':' : !isdigit((unsigned char)text[i]))
            return INVALID;
    }
    unsigned hour = (unsigned)(text[0] - '0') * 10 + (unsigned)(text[1] - '0');
    unsigned minute = (unsigned)(text[3] - '0') * 10 + (unsigned)(text[4] - '0');
    if (text[5] || hour >= 24 || minute >= 60)
        return INVALID;
    *out = hour * 60 + minute;
    return OK;
}

static int skip_field_space(FILE *in, int c)
{
    while (c != '\n' && isspace(c))
        c = fgetc(in);
    return c;
}

/* Preserve row boundaries and leave the next field for its reader. */
static Status finish_field(FILE *in, int c, int last)
{
    c = skip_field_space(in, c);
    if (ferror(in))
        return IO_ERROR;
    if (last != (c == '\n' || c == EOF))
        return INVALID;
    if (!last && ungetc(c, in) == EOF)
        return IO_ERROR;
    return OK;
}

static Status read_positive(FILE *in, int last, uintmax_t *out)
{
    if (!in || !out)
        return INVALID;
    int c = skip_field_space(in, fgetc(in));
    if (c == '+')
        c = fgetc(in);

    uintmax_t number = 0;
    int overflow = 0;
    while (c != EOF && !isspace(c)) {
        if (c < '0' || c > '9')
            return INVALID;
        unsigned digit = (unsigned)(c - '0');
        if (!overflow) {
            if (number > (UINTMAX_MAX - digit) / 10)
                overflow = 1;
            else
                number = number * 10 + digit;
        }
        c = fgetc(in);
    }
    Status status = finish_field(in, c, last);
    if (status != OK)
        return status;
    if (overflow)
        return OUT_OF_RANGE;
    if (!number)
        return INVALID;
    *out = number;
    return OK;
}

static Status read_time(FILE *in, int last, unsigned *out)
{
    if (!in || !out)
        return INVALID;
    char text[6];
    size_t used = 0;
    int c = skip_field_space(in, fgetc(in));
    while (c != EOF && !isspace(c)) {
        if (!c || used == sizeof(text) - 1)
            return INVALID;
        text[used++] = (char)c;
        c = fgetc(in);
    }
    text[used] = '\0';
    Status status = finish_field(in, c, last);
    return status == OK ? parse_time(text, out) : status;
}

static Status read_talks(FILE *in, Talk *talks, size_t count)
{
    if (!in || !talks || !count)
        return INVALID;
    for (size_t i = 0; i < count; ++i) {
        Status status = read_positive(in, 0, &talks[i].id);
        if (status == OK)
            status = read_time(in, 0, &talks[i].start);
        if (status == OK)
            status = read_time(in, 1, &talks[i].finish);
        if (status != OK)
            return status;
    }
    int c;
    do {
        c = fgetc(in);
    } while (isspace(c));
    return ferror(in) ? IO_ERROR : c == EOF ? OK : INVALID;
}

static int by_id(const void *left, const void *right)
{
    const Talk *a = left, *b = right;
    return (a->id > b->id) - (a->id < b->id);
}

static int by_finish(const void *left, const void *right)
{
    const Talk *a = left, *b = right;
    return (a->finish > b->finish) - (a->finish < b->finish);
}

static void change(size_t *tree, unsigned index, size_t amount, int remove)
{
    for (; index <= MINUTES; index += index & (0u - index)) {
        if (remove)
            tree[index] -= amount;
        else
            tree[index] += amount;
    }
}

static size_t prefix(const size_t *tree, unsigned index)
{
    size_t count = 0;
    for (; index; index &= index - 1)
        count += tree[index];
    return count;
}

/* Find the release of the hall with this one-based rank. */
static unsigned release_at(const size_t *tree, size_t rank)
{
    unsigned index = 0;
    for (unsigned step = TOP_STEP; step; step >>= 1) {
        unsigned next = index + step;
        if (next <= MINUTES && tree[next] < rank) {
            rank -= tree[next];
            index = next;
        }
    }
    return index + 1;
}

static Status max_talks(Talk *talks, size_t count, uintmax_t halls, size_t *out)
{
    if (!talks || !count || !halls || !out || count > SIZE_MAX / sizeof(*talks))
        return INVALID;
    for (size_t i = 0; i < count; ++i) {
        if (!talks[i].id || talks[i].start >= talks[i].finish ||
            talks[i].finish >= MINUTES)
            return INVALID;
    }
    qsort(talks, count, sizeof(*talks), by_id);
    for (size_t i = 1; i < count; ++i)
        if (talks[i - 1].id == talks[i].id)
            return INVALID;
    qsort(talks, count, sizeof(*talks), by_finish);

    size_t tree[MINUTES + 1] = {0};
    change(tree, 1, halls > count ? count : (size_t)halls, 0);
    size_t scheduled = 0;
    for (size_t i = 0; i < count; ++i) {
        size_t rank = prefix(tree, talks[i].start + 1);
        if (rank) {
            change(tree, release_at(tree, rank), 1, 1);
            change(tree, talks[i].finish + 1, 1, 0);
            ++scheduled;
        }
    }
    *out = scheduled;
    return OK;
}

int main(int argc, char *argv[])
{
    (void)argv;
    if (argc != 1) {
        fputs("Usage: task < talks.txt\n", stderr);
        return 1;
    }

    uintmax_t n, halls;
    Talk *talks = NULL;
    size_t result;
    Status status = read_positive(stdin, 0, &n);
    if (status == OK)
        status = read_positive(stdin, 1, &halls);
    if (status == OK) {
        if (n > SIZE_MAX / sizeof(*talks))
            status = OUT_OF_RANGE;
        else {
            talks = malloc((size_t)n * sizeof(*talks));
            if (!talks)
                status = NO_MEMORY;
        }
    }
    if (status == OK)
        status = read_talks(stdin, talks, (size_t)n);
    if (status == OK)
        status = max_talks(talks, (size_t)n, halls, &result);
    free(talks);
    if (status == OK && (printf("%zu\n", result) < 0 || fflush(stdout) == EOF))
        status = IO_ERROR;

    if (status != OK) {
        fputs(status == NO_MEMORY ? "Cannot allocate talks.\n" :
              status == OUT_OF_RANGE ? "Integer or array size out of range.\n" :
              status == IO_ERROR ? "Input/output error.\n" :
              "Invalid schedule input.\n", stderr);
        return 1;
    }
    return 0;
}
