#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef enum { OK, INVALID, NO_MEMORY, NOT_FOUND, DUPLICATE, END, IO_ERROR, CLOCK_ERROR } Status;

typedef struct {
    char *data;
    int length;
} String;

/* A destination owns its buffer or is initialized to {0}. */
static Status string_clear(String *s)
{
    if (!s) return INVALID;
    free(s->data);
    *s = (String){0};
    return OK;
}

static Status string_create(const char *text, String *out)
{
    if (!text || !out) return INVALID;
    size_t n = strlen(text);
    if (n > INT_MAX || n == SIZE_MAX) return INVALID;
    char *data = malloc(n + 1);
    if (!data) return NO_MEMORY;
    memcpy(data, text, n + 1);
    string_clear(out);
    *out = (String){data, (int)n};
    return OK;
}

static int string_valid(const String *s)
{
    return s && s->data && s->length >= 0 && strlen(s->data) == (uintmax_t)s->length;
}

static Status string_order(const String *a, const String *b, int *out)
{
    if (!out || !string_valid(a) || !string_valid(b)) return INVALID;
    *out = a->length == b->length ? strcmp(a->data, b->data)
                                 : (a->length > b->length ? 1 : -1);
    return OK;
}

static Status string_equal(const String *a, const String *b, int *out)
{
    if (!out) return INVALID;
    int order;
    Status status = string_order(a, b, &order);
    if (status == OK) *out = order == 0;
    return status;
}

static Status string_copy(const String *src, String *out)
{
    return string_valid(src) ? string_create(src->data, out) : INVALID;
}

static Status string_clone(const String *src, String **out)
{
    if (!out || !string_valid(src)) return INVALID;
    String *copy = malloc(sizeof *copy);
    if (!copy) return NO_MEMORY;
    *copy = (String){0};
    Status status = string_create(src->data, copy);
    if (status == OK) *out = copy;
    else free(copy);
    return status;
}

static Status string_concat(String *a, const String *b)
{
    if (!string_valid(a) || !string_valid(b) || a->length > INT_MAX - b->length)
        return INVALID;
    int n = a->length + b->length;
    if ((uintmax_t)n >= SIZE_MAX) return INVALID;
    char *data = malloc((size_t)n + 1);
    if (!data) return NO_MEMORY;
    memcpy(data, a->data, (size_t)a->length);
    memcpy(data + a->length, b->data, (size_t)b->length + 1);
    string_clear(a);
    *a = (String){data, n};
    return OK;
}

typedef struct {
    String city, street, building, index;
    unsigned house, flat;
} Address;

typedef struct {
    String text;
    time_t value;
} Timestamp;

typedef struct {
    Address recipient;
    double weight;
    String id;
    Timestamp created, deadline;
    int delivered;
} Mail;

typedef struct {
    Address *office;
    Mail *items;
    size_t count, capacity;
} Post;

static void address_clear(Address *a)
{
    string_clear(&a->city);
    string_clear(&a->street);
    string_clear(&a->building);
    string_clear(&a->index);
}

static void mail_clear(Mail *m)
{
    address_clear(&m->recipient);
    string_clear(&m->id);
    string_clear(&m->created.text);
    string_clear(&m->deadline.text);
}

static int digit(int c)
{
    return c >= '0' && c <= '9';
}

static int fixed_digits(const char *s, size_t length)
{
    for (; length && digit(*s); --length, ++s) {}
    return length == 0 && *s == '\0';
}

static Status natural(const char *s, unsigned *out)
{
    unsigned n = 0;
    for (; digit(*s); ++s) {
        unsigned d = (unsigned)(*s - '0');
        if (n > (UINT_MAX - d) / 10) return INVALID;
        n = n * 10 + d;
    }
    if (*s || !n) return INVALID;
    *out = n;
    return OK;
}

/* Token counts are checked by the caller; partial values are owned by out. */
static Status address_parse(const char *const *t, Address *out)
{
    if (!*t[0] || !*t[1] || !fixed_digits(t[5], 6) ||
        natural(t[2], &out->house) != OK || natural(t[4], &out->flat) != OK)
        return INVALID;
    Status s = string_create(t[0], &out->city);
    if (s == OK) s = string_create(t[1], &out->street);
    if (s == OK) s = string_create(strcmp(t[3], "-") == 0 ? "" : t[3], &out->building);
    if (s == OK) s = string_create(t[5], &out->index);
    return s;
}

static int decimal_field(const char *text, size_t n)
{
    int value = 0;
    for (size_t i = 0; i < n; ++i) {
        if (!digit(text[i])) return -1;
        value = value * 10 + text[i] - '0';
    }
    return value;
}

static Status timestamp_parse(const char *date, const char *clock, Timestamp *out)
{
    if (strlen(date) != 10 || strlen(clock) != 8 || date[2] != ':' ||
        date[5] != ':' || clock[2] != ':' || clock[5] != ':') return INVALID;
    int d = decimal_field(date, 2), m = decimal_field(date + 3, 2);
    int y = decimal_field(date + 6, 4), h = decimal_field(clock, 2);
    int min = decimal_field(clock + 3, 2), sec = decimal_field(clock + 6, 2);
    if (d < 1 || d > 31 || m < 1 || m > 12 || y < 1 || h < 0 || h > 23 ||
        min < 0 || min > 59 || sec < 0 || sec > 59) return INVALID;
    struct tm input = {0};
    input.tm_mday = d; input.tm_mon = m - 1; input.tm_year = y - 1900;
    input.tm_hour = h; input.tm_min = min; input.tm_sec = sec; input.tm_isdst = -1;
    time_t value = mktime(&input);
    struct tm *actual = localtime(&value);
    if (!actual || actual->tm_mday != d || actual->tm_mon != m - 1 ||
        actual->tm_year != y - 1900 || actual->tm_hour != h ||
        actual->tm_min != min || actual->tm_sec != sec) return INVALID;
    char text[20];
    memcpy(text, date, 10);
    text[10] = ' ';
    memcpy(text + 11, clock, 9);
    Status s = string_create(text, &out->text);
    if (s == OK) out->value = value;
    return s;
}

static Status weight_parse(const char *text, double *out)
{
    if (text[strspn(text, "+-.0123456789eE")]) return INVALID;
    /* A negative mantissa must not pass because strtod underflowed to -0. */
    if (*text == '-' && digit(text[1 + strspn(text + 1, "0.")])) return INVALID;
    char *end;
    double weight = strtod(text, &end);
    if (text == end || *end || !isfinite(weight)) return INVALID;
    *out = weight;
    return OK;
}

static Status mail_parse(const char *const *t, Mail *out)
{
    if (!fixed_digits(t[7], 14)) return INVALID;
    Status s = weight_parse(t[6], &out->weight);
    if (s == OK) s = address_parse(t, &out->recipient);
    if (s == OK) s = string_create(t[7], &out->id);
    if (s == OK) s = timestamp_parse(t[8], t[9], &out->created);
    if (s == OK) s = timestamp_parse(t[10], t[11], &out->deadline);
    if (s == OK && out->deadline.value < out->created.value) s = INVALID;
    return s;
}

static Status post_find(const Post *p, const char *id, size_t *out)
{
    if (!p || !id || !out || !fixed_digits(id, 14)) return INVALID;
    for (size_t i = 0; i < p->count; ++i) {
        if (strcmp(p->items[i].id.data, id) == 0) {
            *out = i;
            return OK;
        }
    }
    return NOT_FOUND;
}

static int mail_order(const Mail *a, const Mail *b)
{
    int key = strcmp(a->recipient.index.data, b->recipient.index.data);
    return key ? key : strcmp(a->id.data, b->id.data);
}

/* Move ownership into the sorted array only on success. */
static Status post_add(Post *p, Mail *m)
{
    if (!m) return INVALID;
    size_t at;
    Status found = post_find(p, m->id.data, &at);
    if (found == OK) return DUPLICATE;
    if (found != NOT_FOUND) return found;
    if (p->count == p->capacity) {
        size_t limit = SIZE_MAX / sizeof *p->items;
        if (p->capacity == limit) return NO_MEMORY;
        size_t cap = p->capacity == 0 ? 1 :
                     (p->capacity > limit / 2 ? limit : p->capacity * 2);
        Mail *items = realloc(p->items, cap * sizeof *items);
        if (!items) return NO_MEMORY;
        p->items = items;
        p->capacity = cap;
    }
    for (at = p->count; at && mail_order(m, &p->items[at - 1]) < 0; --at)
        p->items[at] = p->items[at - 1];
    p->items[at] = *m;
    ++p->count;
    *m = (Mail){0};
    return OK;
}

static Status post_remove(Post *p, size_t at)
{
    if (!p || at >= p->count) return INVALID;
    mail_clear(&p->items[at]);
    --p->count;
    memmove(p->items + at, p->items + at + 1, (p->count - at) * sizeof *p->items);
    p->items[p->count] = (Mail){0};
    return OK;
}

static Status post_mark_delivered(Post *p, size_t at)
{
    if (!p || at >= p->count) return INVALID;
    p->items[at].delivered = 1;
    return OK;
}

static int overdue(const Mail *m, time_t now)
{
    return !m->delivered && now > m->deadline.value;
}

static int by_creation(const void *a, const void *b)
{
    const Mail *left = *(const Mail *const *)a, *right = *(const Mail *const *)b;
    time_t first = left->created.value, second = right->created.value;
    return first < second ? -1 : first > second ? 1 : mail_order(left, right);
}

static Status report(const Post *p, int delivered, time_t now, const Mail ***out, size_t *count)
{
    if (!p || !out || !count) return INVALID;
    const Mail **items = NULL;
    if (p->count) {
        if (p->count > SIZE_MAX / sizeof *items) return NO_MEMORY;
        items = malloc(p->count * sizeof *items);
        if (!items) return NO_MEMORY;
    }
    size_t n = 0;
    for (size_t i = 0; i < p->count; ++i) {
        const Mail *m = &p->items[i];
        if (delivered ? m->delivered : overdue(m, now)) items[n++] = m;
    }
    if (n > 1) qsort(items, n, sizeof *items, by_creation);
    *out = items;
    *count = n;
    return OK;
}

/* Console I/O. One malformed line cannot consume the next command. */
static Status read_line(char *line, size_t size)
{
    if (fflush(stdout) == EOF) return IO_ERROR;
    size_t n = 0;
    int c, invalid = 0;
    while ((c = getchar()) != '\n' && c != EOF) {
        if (c == 0 || n == size - 1) invalid = 1;
        else line[n++] = (char)c;
    }
    if (c == EOF && ferror(stdin)) return IO_ERROR;
    if (invalid) return INVALID;
    if (c == EOF && !n) return END;
    line[n] = '\0';
    return OK;
}

static size_t tokenize(char *line, const char **tokens, size_t limit)
{
    size_t n = 0;
    while (*line) {
        while (isspace((unsigned char)*line)) ++line;
        if (!*line) break;
        if (n == limit) return limit + 1;
        tokens[n++] = line;
        while (*line && !isspace((unsigned char)*line)) ++line;
        if (*line) *line++ = '\0';
    }
    return n;
}

static void print_mail(const Mail *m, time_t now)
{
    const Address *a = &m->recipient;
    printf("%s %s %s %s %u %s %u %.17g | %s | %s | %s\n",
           m->id.data, a->index.data, a->city.data, a->street.data, a->house,
           a->building.length ? a->building.data : "-", a->flat, m->weight,
           m->created.text.data, m->deadline.text.data,
           m->delivered ? "delivered" : overdue(m, now) ? "overdue" : "pending");
}

static Status execute(Post *p, const char *const *t, size_t n)
{
    const char *cmd = t[0];
    if (strcmp(cmd, "add") == 0 && n == 13) {
        Mail m = {0};
        Status s = mail_parse(t + 1, &m);
        if (s == OK) s = post_add(p, &m);
        mail_clear(&m);
        if (s == OK) puts("Added");
        return s;
    }
    int find = strcmp(cmd, "find") == 0;
    int remove = strcmp(cmd, "remove") == 0;
    int mark = strcmp(cmd, "mark-delivered") == 0;
    if (n == 2 && (find || remove || mark)) {
        size_t at;
        Status s = post_find(p, t[1], &at);
        if (s != OK) return s;
        if (remove) {
            s = post_remove(p, at);
            if (s == OK) puts("Removed");
        } else if (mark) {
            s = post_mark_delivered(p, at);
            if (s == OK) puts("Marked delivered");
        } else {
            time_t now = time(NULL);
            if (now == (time_t)-1) return CLOCK_ERROR;
            print_mail(&p->items[at], now);
        }
        return s;
    }
    int list = strcmp(cmd, "list") == 0;
    int delivered = strcmp(cmd, "delivered") == 0;
    if (n != 1 || (!list && !delivered && strcmp(cmd, "overdue") != 0)) return INVALID;
    time_t now = time(NULL);
    if (now == (time_t)-1) return CLOCK_ERROR;
    if (list) {
        puts("LIST");
        for (size_t i = 0; i < p->count; ++i) print_mail(&p->items[i], now);
    } else {
        const Mail **items;
        size_t count;
        Status s = report(p, delivered, now, &items, &count);
        if (s != OK) return s;
        puts(delivered ? "DELIVERED" : "OVERDUE");
        for (size_t i = 0; i < count; ++i) print_mail(items[i], now);
        free(items);
    }
    return OK;
}

static const char *message(Status s)
{
    switch (s) {
        case INVALID: return "Invalid input";
        case NO_MEMORY: return "Out of memory";
        case NOT_FOUND: return "Not found";
        case DUPLICATE: return "Duplicate ID";
        case IO_ERROR: return "I/O error";
        case CLOCK_ERROR: return "System clock unavailable";
        default: return "Unexpected status";
    }
}

static Status interactive(void)
{
    char line[4096];
    const char *tokens[13];
    Address office = {0};
    Post post = {&office, NULL, 0, 0};
    puts("Post address: city street house building flat index");
    Status s = read_line(line, sizeof line);
    if (s == OK) s = tokenize(line, tokens, 13) == 6 ? address_parse(tokens, post.office) : INVALID;
    if (s == OK) {
        puts("Commands: add city street house building flat index weight id created-date created-time deadline-date deadline-time");
        puts("          find ID | remove ID | mark-delivered ID | list | delivered | overdue | quit");
        puts("Deadline is the delivery due time; mark-delivered does not record an actual delivery time.");
        do {
            s = read_line(line, sizeof line);
            if (s == OK) {
                size_t n = tokenize(line, tokens, 13);
                if (n == 1 && strcmp(tokens[0], "quit") == 0) s = END;
                else if (n) s = execute(&post, tokens, n);
            }
            if (s == INVALID || s == NOT_FOUND || s == DUPLICATE) {
                puts(message(s));
                s = OK;
            }
        } while (s == OK);
    }
    for (size_t i = 0; i < post.count; ++i) mail_clear(&post.items[i]);
    free(post.items);
    address_clear(post.office);
    return s == END ? OK : s;
}

static Status demo(void)
{
    String a = {0}, b = {0}, dest = {0}, *clone = NULL;
    int order, lexical, equal;
    Status s = string_create("ab", &a);
    if (s == OK) s = string_create("ccc", &b);
    if (s == OK) s = string_create("z", &dest);
    if (s == OK) s = string_order(&dest, &a, &order);
    if (s == OK) s = string_create("ac", &dest);
    if (s == OK) s = string_order(&a, &dest, &lexical);
    if (s == OK) s = string_copy(&a, &dest);
    if (s == OK) s = string_clone(&dest, &clone);
    if (s == OK) s = string_equal(&a, clone, &equal);
    if (s == OK) s = string_concat(&a, &b);
    if (s == OK) {
        printf("create: %s (%d)\norder by length: z < ab: %d\nlexical tie-break: ab < ac: %d\n"
               "copy: %s\nclone: %s\nequal before concat: %d\nconcat: %s\n",
               clone->data, clone->length, order < 0, lexical < 0,
               dest.data, clone->data, equal, a.data);
    }
    string_clear(clone);
    free(clone);
    string_clear(&dest);
    string_clear(&b);
    string_clear(&a);
    return s;
}

int main(int argc, char **argv)
{
    Status s;
    if (argc == 1) s = interactive();
    else if (argc == 2 && strcmp(argv[1], "--demo") == 0) s = demo();
    else {
        fprintf(stderr, "Usage: %s [--demo]\n", argv[0]);
        return 1;
    }
    if (fflush(stdout) == EOF || ferror(stdout)) s = IO_ERROR;
    if (s != OK) fprintf(stderr, "%s\n", message(s));
    return s == OK ? 0 : 1;
}
