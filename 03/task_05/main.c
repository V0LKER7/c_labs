#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { EXAMS = 5 };
typedef enum { OK, END, INVALID, MEMORY, IO, ALIAS, RANGE } Status;
typedef enum { ID, SURNAME, NAME, GROUP, ABOVE } Field;

typedef struct {
    uintmax_t id;
    const char *name, *surname, *group;
    unsigned char *grades;
    char *record;
} Student;

typedef struct {
    Field field;
    uintmax_t number;
    const char *text;
} Query;

static Status grow(void *data, size_t size, size_t cap, void **out,
                   size_t *new_cap)
{
    if (!size || !out || !new_cap) return INVALID;
    size_t max = SIZE_MAX / size;
    if (cap >= max) return MEMORY;
    size_t next = cap > max / 2 ? max : cap ? 2 * cap : (max < 32 ? max : 32);
    void *ptr = realloc(data, next * size);
    if (!ptr) return MEMORY;
    *out = ptr;
    *new_cap = next;
    return OK;
}

static Status read_line(FILE *file, char **out)
{
    if (!file || !out) return INVALID;
    char *line = NULL;
    size_t len = 0, cap = 0;
    Status status = OK;
    int c;
    do {
        c = fgetc(file);
        if (c == EOF && ferror(file)) status = IO;
        else if (c == EOF && !len && status == OK) status = END;
        else if (c == 0) status = INVALID;
        if (status == OK && len == cap) {
            void *ptr;
            status = grow(line, sizeof *line, cap, &ptr, &cap);
            if (status == OK) line = ptr;
        }
        if (status == OK) line[len++] = c == '\n' || c == EOF ? '\0' : (char)c;
    } while (c != '\n' && c != EOF && (status == OK || status == INVALID));
    if (status == OK) *out = line;
    else free(line);
    return status;
}

/* Split in place; quoted group names can contain whitespace. */
static Status token(char **cursor, int allow_quotes, char **out)
{
    if (!cursor || !*cursor || !out) return INVALID;
    char *p = *cursor;
    while (isspace((unsigned char)*p)) ++p;
    if (!*p) return END;
    char *start = p;
    if (allow_quotes && *p == '"') {
        start = ++p;
        while (*p && *p != '"') ++p;
        if (p == start || *p != '"' || (p[1] && !isspace((unsigned char)p[1])))
            return INVALID;
        *p++ = '\0';
    } else {
        while (*p && !isspace((unsigned char)*p)) ++p;
        if (*p) *p++ = '\0';
    }
    *cursor = p;
    *out = start;
    return OK;
}

static Status decimal(const char *text, uintmax_t max, uintmax_t *out)
{
    if (!text || !*text || !out) return INVALID;
    uintmax_t value = 0;
    for (; *text; ++text) {
        if (*text < '0' || *text > '9') return INVALID;
        unsigned digit = (unsigned)(*text - '0');
        if (value > max / 10 || (value == max / 10 && digit > max % 10))
            return INVALID;
        value = value * 10 + digit;
    }
    *out = value;
    return OK;
}

static Status latin_name(const char *text)
{
    if (!text || !*text) return INVALID;
    for (; *text; ++text)
        if (!strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz", *text))
            return INVALID;
    return OK;
}

static Status parse_student(char *line, Student *out)
{
    if (!line || !out) return INVALID;
    char *id, *name, *surname, *group, *part;
    Status status = token(&line, 0, &id);
    if (status != OK) return status;
    uintmax_t number, grade;
    unsigned char scores[EXAMS];
    if (decimal(id, UINTMAX_MAX, &number) != OK ||
        token(&line, 0, &name) != OK || latin_name(name) != OK ||
        token(&line, 0, &surname) != OK || latin_name(surname) != OK ||
        token(&line, 1, &group) != OK) return INVALID;
    for (size_t i = 0; i < EXAMS; ++i) {
        if (token(&line, 0, &part) != OK || decimal(part, UCHAR_MAX, &grade) != OK)
            return INVALID;
        scores[i] = (unsigned char)grade;
    }
    if (token(&line, 0, &part) != END) return INVALID;
    unsigned char *grades = malloc(sizeof scores);
    if (!grades) return MEMORY;
    memcpy(grades, scores, sizeof scores);
    *out = (Student){ number, name, surname, group, grades, NULL };
    return OK;
}

static void release(Student *items, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        free(items[i].grades);
        free(items[i].record);
    }
    free(items);
}

static Status load(FILE *input, Student **out, size_t *count, size_t *line_no)
{
    if (!input || !out || !count || !line_no) return INVALID;
    size_t used = 0, cap = 0;
    Student *items = NULL;
    Status status;
    char *line;
    for (;;) {
        status = read_line(input, &line);
        if (status == END) break;
        ++*line_no;
        if (status != OK) break;
        Student item;
        status = parse_student(line, &item);
        if (status == END) {
            free(line);
            continue;
        }
        if (status == OK && used == cap) {
            void *ptr;
            status = grow(items, sizeof *items, cap, &ptr, &cap);
            if (status == OK) items = ptr;
            else free(item.grades);
        }
        if (status != OK) {
            free(line);
            break;
        }
        item.record = line;
        items[used++] = item;
    }
    if (status != END) {
        release(items, used);
        return status;
    }
    *out = items;
    *count = used;
    return OK;
}

static int by_id(const void *a, const void *b)
{
    const Student *x = a, *y = b;
    return (x->id > y->id) - (x->id < y->id);
}

static const char *text_field(const Student *s, Field field)
{
    switch (field) {
    case SURNAME: return s->surname;
    case NAME: return s->name;
    case GROUP: return s->group;
    default: return NULL;
    }
}

static int by_name(const void *a, const void *b)
{
    return strcmp(text_field(a, NAME), text_field(b, NAME));
}

static int by_surname(const void *a, const void *b)
{
    return strcmp(text_field(a, SURNAME), text_field(b, SURNAME));
}

static int by_group(const void *a, const void *b)
{
    return strcmp(text_field(a, GROUP), text_field(b, GROUP));
}

static Status sort(Student *items, size_t count, Field field)
{
    int (*const compare[])(const void *, const void *) =
        { by_id, by_surname, by_name, by_group };
    if ((!items && count) || field < ID || field > GROUP) return INVALID;
    if (count > 1) qsort(items, count, sizeof *items, compare[field]);
    return OK;
}

static Status total_score(const Student *s, uintmax_t *out)
{
    if (!s || !s->grades || !out) return INVALID;
    uintmax_t sum = 0;
    for (size_t i = 0; i < EXAMS; ++i) sum += s->grades[i];
    *out = sum;
    return OK;
}

static Status cohort_threshold(const Student *items, size_t count, uintmax_t *out)
{
    if ((!items && count) || !out) return INVALID;
    uintmax_t sum = 0;
    for (size_t i = 0; i < count; ++i) {
        uintmax_t score;
        Status status = total_score(&items[i], &score);
        if (status != OK) return status;
        if (score > UINTMAX_MAX - sum) return RANGE;
        sum += score;
    }
    /* The five exams cancel. An integer sum exceeds the mean iff it exceeds its floor. */
    *out = count ? sum / count : 0;
    return OK;
}

static Status next_match(const Student *items, size_t count, const Query *query,
                         size_t *cursor, const Student **out)
{
    if ((!items && count) || !query || !cursor || *cursor > count || !out ||
        query->field < ID || query->field > ABOVE ||
        (query->field != ID && query->field != ABOVE && !query->text)) return INVALID;
    while (*cursor < count) {
        const Student *s = &items[(*cursor)++];
        int match;
        if (query->field == ID) match = s->id == query->number;
        else if (query->field == ABOVE) {
            uintmax_t score;
            Status status = total_score(s, &score);
            if (status != OK) return status;
            match = score > query->number;
        } else match = strcmp(text_field(s, query->field), query->text) == 0;
        if (match) {
            *out = s;
            return OK;
        }
    }
    return END;
}

static Status print_student(FILE *to, const Student *s)
{
    if (!to || !s || !s->grades) return INVALID;
    const unsigned char *g = s->grades;
    return fprintf(to, "%" PRIuMAX " %s %s | %s | %u %u %u %u %u\n",
                   s->id, s->name, s->surname, s->group, (unsigned)g[0],
                   (unsigned)g[1], (unsigned)g[2], (unsigned)g[3],
                   (unsigned)g[4]) < 0 ? IO : OK;
}

static Status show_matches(const Student *items, size_t count, const Query *query,
                           FILE *to, int tracing)
{
    if (!query || !to) return INVALID;
    const Student *s;
    size_t cursor = 0, found = 0;
    Status status;
    while ((status = next_match(items, count, query, &cursor, &s)) == OK) {
        ++found;
        if (!tracing) status = print_student(to, s);
        else if (query->field == ABOVE) {
            if (fprintf(to, "%s %s\n", s->surname, s->name) < 0) status = IO;
        } else {
            uintmax_t score;
            status = total_score(s, &score);
            if (status == OK && fprintf(to, "%s %s | %s | %.2f\n", s->name,
                    s->surname, s->group, (double)score / EXAMS) < 0) status = IO;
        }
        if (status != OK) return status;
    }
    if (status != END) return status;
    if (tracing && fflush(to) == EOF) return IO;
    if (!found && puts("No students found.") == EOF) return IO;
    return OK;
}

static Status open_trace(FILE *input, const char *path, FILE **out)
{
    if (!input || !path || !*path || !out) return INVALID;
    FILE *trace = fopen(path, "a");
    if (!trace) return IO;
    struct stat source, target;
    Status status = OK;
    /* Compare opened files, not path strings; truncate only this checked descriptor. */
    if (fstat(fileno(input), &source) || fstat(fileno(trace), &target)) status = IO;
    else if (source.st_dev == target.st_dev && source.st_ino == target.st_ino)
        status = ALIAS;
    else if (S_ISREG(target.st_mode) && ftruncate(fileno(trace), 0)) status = IO;
    if (status != OK) fclose(trace);
    else *out = trace;
    return status;
}

static Status field_from(const char *text, Field *out)
{
    if (!text || !out) return INVALID;
    const char *const keys[] = { "id", "surname", "name", "group" };
    for (size_t i = 0; i < sizeof keys / sizeof *keys; ++i)
        if (strcmp(text, keys[i]) == 0) {
            *out = (Field)i;
            return OK;
        }
    return INVALID;
}

static Status help(void)
{
    return puts("find id|surname|name|group VALUE\n"
                "sort id|surname|name|group\n"
                "trace id VALUE\ntrace above\nhelp\nquit") == EOF ? IO : OK;
}

static Status command(char *line, Student *items, size_t count, FILE *trace)
{
    if (!line || (!items && count) || !trace) return INVALID;
    char *verb, *key, *value, *extra;
    Status status = token(&line, 0, &verb);
    if (status == END) return OK;
    if (status != OK) return status;
    if (strcmp(verb, "quit") == 0 || strcmp(verb, "help") == 0) {
        if (token(&line, 0, &extra) != END) return INVALID;
        return strcmp(verb, "quit") == 0 ? END : help();
    }
    if (token(&line, 0, &key) != OK) return INVALID;
    Query query = { ID, 0, NULL };
    int tracing = strcmp(verb, "trace") == 0;
    if (tracing && strcmp(key, "above") == 0) {
        if (token(&line, 0, &extra) != END) return INVALID;
        query.field = ABOVE;
        status = cohort_threshold(items, count, &query.number);
        return status == OK ? show_matches(items, count, &query, trace, 1) : status;
    }
    if (field_from(key, &query.field) != OK) return INVALID;
    if (strcmp(verb, "sort") == 0) {
        if (token(&line, 0, &extra) != END) return INVALID;
        status = sort(items, count, query.field);
        for (size_t i = 0; status == OK && i < count; ++i)
            status = print_student(stdout, &items[i]);
        return status;
    }
    if ((!tracing && strcmp(verb, "find") != 0) || (tracing && query.field != ID) ||
        token(&line, query.field == GROUP, &value) != OK ||
        token(&line, 0, &extra) != END) return INVALID;
    if (query.field == ID) status = decimal(value, UINTMAX_MAX, &query.number);
    else if (query.field != GROUP) status = latin_name(value);
    query.text = value;
    return status == OK ? show_matches(items, count, &query, tracing ? trace : stdout,
                                       tracing) : status;
}

static Status menu(Student *items, size_t count, FILE *trace)
{
    if ((!items && count) || !trace) return INVALID;
    Status status = help();
    while (status == OK) {
        char *line;
        status = read_line(stdin, &line);
        if (status == OK) {
            status = command(line, items, count, trace);
            free(line);
        }
        if (status == INVALID) {
            fputs("Invalid command; type help.\n", stderr);
            status = OK;
        }
        if (fflush(stdout) == EOF) return IO;
    }
    return status == END ? OK : status;
}

int main(int argc, char **argv)
{
    if (argc != 3 || !*argv[1] || !*argv[2]) {
        fprintf(stderr, "Usage: %s <students.txt> <trace.txt>\n", argv[0]);
        return EXIT_FAILURE;
    }
    FILE *input = fopen(argv[1], "r");
    if (!input) {
        fprintf(stderr, "Cannot open input: %s\n", argv[1]);
        return EXIT_FAILURE;
    }
    Student *items = NULL;
    size_t count = 0, line_no = 0;
    FILE *trace = NULL;
    Status status = load(input, &items, &count, &line_no);
    if (status == INVALID) fprintf(stderr, "Invalid student record at line %zu.\n", line_no);
    if (status == OK) status = open_trace(input, argv[2], &trace);
    if (fclose(input) == EOF && status == OK) status = IO;
    if (status == OK) status = menu(items, count, trace);
    if (trace && fclose(trace) == EOF && status == OK) status = IO;
    release(items, count);
    if (status == ALIAS) fputs("Trace file is the input file.\n", stderr);
    else if (status == IO) fputs("Input/output error.\n", stderr);
    else if (status == MEMORY) fputs("Not enough memory.\n", stderr);
    else if (status == RANGE) fputs("Score total is out of range.\n", stderr);
    return status == OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
