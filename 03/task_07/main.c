#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char *text; size_t capacity; } Line;
enum { SURNAME = 1, GIVEN = 2, MIDDLE = 4, BIRTH = 8, SEX = 16, INCOME = 32, ALL = 63 };
typedef enum { OK, END, INVALID, IO_ERROR, NO_MEMORY, NOT_FOUND, UNCHANGED } Status;

typedef struct {
    const char *surname, *name, *middle;
    int day, month, year;
    char sex;
    double income;
} Liver;

typedef struct Node {
    Liver liver;
    struct Node *next;
    char names[];
} Node;

typedef enum { ADD, EDIT, REMOVE } Action;

typedef struct Change {
    Node *added, *removed;
    Node **old_link;
    struct Change *next;
} Change;

typedef struct {
    Node *head;
    Change *history;
    size_t count;
} Database;

static Status unsigned_number(const char *text, size_t max, size_t *out)
{
    size_t value = 0;
    if (!*text) return INVALID;
    for (; *text; ++text) {
        size_t digit;
        if (*text < '0' || *text > '9') return INVALID;
        digit = (size_t)(*text - '0');
        if (digit > max || value > (max - digit) / 10) return INVALID;
        value = value * 10 + digit;
    }
    *out = value;
    return OK;
}

/* Parsed names borrow the current input line until copied into a node. */
static Status parse_name(const char *text, int optional, const char **out)
{
    const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    if (optional && strcmp(text, "-") == 0) text = "";
    if ((!optional && !*text) || text[strspn(text, letters)]) return INVALID;
    *out = text;
    return OK;
}

static Status parse_date(const char *const *fields, Liver *out)
{
    const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    size_t day, month, year;
    if (unsigned_number(fields[0], 31, &day) != OK || day == 0 ||
        unsigned_number(fields[1], 12, &month) != OK || month == 0 ||
        unsigned_number(fields[2], 9999, &year) != OK || year == 0) return INVALID;
    if (day > (size_t)(days[month - 1] + (month == 2 && year % 4 == 0 &&
                         (year % 100 != 0 || year % 400 == 0)))) return INVALID;
    out->day = (int)day;
    out->month = (int)month;
    out->year = (int)year;
    return OK;
}

static Status parse_sex(const char *text, char *out)
{
    if ((text[0] != 'M' && text[0] != 'W') || text[1]) return INVALID;
    *out = text[0];
    return OK;
}

static Status parse_income(const char *text, double *out)
{
    char *end;
    double income = strtod(text, &end);
    if (end == text || *end || !isfinite(income) || strpbrk(text, "xX") || income < 0 ||
        (*text == '-' && strspn(text + 1, "0.") != strcspn(text + 1, "eE")))
        return INVALID;
    *out = income > 0.0 ? income : 0.0;
    return OK;
}

static Status split(char *line, const char **fields, size_t capacity, size_t *out)
{
    size_t count = 0;
    while (*line) {
        if (isspace((unsigned char)*line)) {
            ++line;
        } else {
            if (count == capacity) return INVALID;
            fields[count++] = line;
            while (*line && !isspace((unsigned char)*line)) ++line;
            if (*line) *line++ = '\0';
        }
    }
    *out = count;
    return OK;
}

/* A non-null mask enables wildcards for a search, not for stored records. */
static Status parse_fields(char *line, Liver *out, unsigned *mask)
{
    const char *fields[8];
    size_t count;
    Liver liver = {0};
    unsigned use = ALL;
    if (split(line, fields, 8, &count) != OK) return INVALID;
    if (count == 0) return END;
    if (count == 7 && !mask) {
        memmove(fields + 3, fields + 2, 5 * sizeof(*fields));
        fields[2] = "-";
    } else if (count != 8) {
        return INVALID;
    }
    if (mask) {
        if (strcmp(fields[0], "*") == 0) use &= ~SURNAME;
        if (strcmp(fields[1], "*") == 0) use &= ~GIVEN;
        if (strcmp(fields[2], "*") == 0) use &= ~MIDDLE;
        if (strcmp(fields[3], "*") == 0 && strcmp(fields[4], "*") == 0 &&
            strcmp(fields[5], "*") == 0) use &= ~BIRTH;
        if (strcmp(fields[6], "*") == 0) use &= ~SEX;
        if (strcmp(fields[7], "*") == 0) use &= ~INCOME;
    }
    if (((use & SURNAME) && parse_name(fields[0], 0, &liver.surname) != OK) ||
        ((use & GIVEN) && parse_name(fields[1], 0, &liver.name) != OK) ||
        ((use & MIDDLE) && parse_name(fields[2], 1, &liver.middle) != OK) ||
        ((use & BIRTH) && parse_date(fields + 3, &liver) != OK) ||
        ((use & SEX) && parse_sex(fields[6], &liver.sex) != OK) ||
        ((use & INCOME) && parse_income(fields[7], &liver.income) != OK)) return INVALID;
    *out = liver;
    if (mask) *mask = use;
    return OK;
}

static long birth_key(const Liver *liver)
{
    return liver->year * 10000L + liver->month * 100L + liver->day;
}

static int same_income(double a, double b, double eps)
{
    double delta = a - b;
    return delta >= -eps && delta <= eps;
}

static int matches(const Liver *liver, const Liver *criteria, unsigned mask, double eps)
{
    return (!(mask & SURNAME) || strcmp(liver->surname, criteria->surname) == 0) &&
           (!(mask & GIVEN) || strcmp(liver->name, criteria->name) == 0) &&
           (!(mask & MIDDLE) || strcmp(liver->middle, criteria->middle) == 0) &&
           (!(mask & BIRTH) || birth_key(liver) == birth_key(criteria)) &&
           (!(mask & SEX) || liver->sex == criteria->sex) &&
           (!(mask & INCOME) || same_income(liver->income, criteria->income, eps));
}

static void insert(Node **head, Node *node)
{
    while (*head && birth_key(&(*head)->liver) >= birth_key(&node->liver))
        head = &(*head)->next;
    node->next = *head;
    *head = node;
}

static Status new_node(const Liver *liver, Node **out)
{
    const char *names[] = {liver->surname, liver->name, liver->middle};
    size_t lengths[3], size = sizeof(Node);
    for (size_t i = 0; i < 3; ++i) {
        lengths[i] = strlen(names[i]);
        if (lengths[i] >= SIZE_MAX - size) return NO_MEMORY;
        size += ++lengths[i];
    }
    Node *node = malloc(size);
    if (!node) return NO_MEMORY;
    node->liver = *liver;
    node->next = NULL;
    const char **fields[] = {&node->liver.surname, &node->liver.name, &node->liver.middle};
    char *dest = node->names;
    for (size_t i = 0; i < 3; ++i) {
        memcpy(dest, names[i], lengths[i]);
        *fields[i] = dest;
        dest += lengths[i];
    }
    *out = node;
    return OK;
}

static void clear_list(Node *head)
{
    while (head) {
        Node *next = head->next;
        free(head);
        head = next;
    }
}

static Node **select_link(Node **link, size_t index)
{
    for (; *link && index > 1; --index) link = &(*link)->next;
    return link;
}

static void detach(Node **link, const Node *node)
{
    while (*link != node) link = &(*link)->next;
    *link = node->next;
}

static Status modify(Database *db, Action action, size_t index, const Liver *replacement)
{
    Node **link = NULL;
    Node *old = NULL, *node = NULL;
    if (action != ADD) {
        if (!index) return INVALID;
        link = select_link(&db->head, index);
        old = *link;
        if (!old) return NOT_FOUND;
        if (action == EDIT && matches(&old->liver, replacement, ALL, 0.0)) return UNCHANGED;
    }
    if (db->count == SIZE_MAX) return NO_MEMORY;
    if (action != REMOVE) {
        Status status = new_node(replacement, &node);
        if (status != OK) return status;
    }
    Change *change = malloc(sizeof(*change));
    if (!change) {
        free(node);
        return NO_MEMORY;
    }
    if (old) *link = old->next;
    if (node) {
        if (old && birth_key(&old->liver) == birth_key(&node->liver)) {
            node->next = *link;
            *link = node;
        } else {
            insert(&db->head, node);
        }
    }
    *change = (Change){node, old, link, db->history};
    db->history = change;
    ++db->count;
    return OK;
}

static void clear_history(Database *db)
{
    while (db->history) {
        Change *change = db->history;
        db->history = change->next;
        free(change->removed);
        free(change);
    }
    db->count = 0;
}

static void undo(Database *db, size_t *out)
{
    *out = db->count / 2;
    for (size_t remaining = *out; remaining > 0; --remaining) {
        Change *change = db->history;
        db->history = change->next;
        if (change->added) {
            detach(&db->head, change->added);
            free(change->added);
        }
        if (change->removed) {
            /* LIFO restores the predecessor link and the exact equal-date position. */
            change->removed->next = *change->old_link;
            *change->old_link = change->removed;
        }
        free(change);
    }
    clear_history(db);
}

static Status reserve_line(Line *line, size_t bytes)
{
    if (line->capacity >= bytes) return OK;
    size_t capacity = line->capacity ? line->capacity : 128;
    while (capacity < bytes)
        capacity = capacity > SIZE_MAX / 2 ? SIZE_MAX : 2 * capacity;
    char *text = realloc(line->text, capacity);
    if (!text) return NO_MEMORY;
    line->text = text;
    line->capacity = capacity;
    return OK;
}

static Status read_line(FILE *stream, Line *line)
{
    size_t n = 0;
    int c;
    Status status = OK;
    while ((c = fgetc(stream)) != EOF && c != '\n') {
        if (status != OK) continue;
        if (!c) status = INVALID;
        else if (n > SIZE_MAX - 2) status = NO_MEMORY;
        else if ((status = reserve_line(line, n + 2)) == OK) line->text[n++] = (char)c;
    }
    if (ferror(stream)) return IO_ERROR;
    if (status != OK) return status;
    if (c == EOF && n == 0) return END;
    if (c == '\n' && n && line->text[n - 1] == '\r') --n;
    if (reserve_line(line, n + 1) != OK) return NO_MEMORY;
    line->text[n] = '\0';
    return OK;
}

static Status load(const char *path, Node **out, size_t *error_line)
{
    FILE *file = fopen(path, "r");
    Node *head = NULL;
    Line line = {0};
    size_t line_number = 0;
    Status status;
    if (!file) return IO_ERROR;
    while ((status = read_line(file, &line)) != END) {
        Liver liver;
        Node *node;
        ++line_number;
        if (status != OK) break;
        status = parse_fields(line.text, &liver, NULL);
        if (status == END) continue;
        if (status != OK) break;
        status = new_node(&liver, &node);
        if (status != OK) break;
        insert(&head, node);
    }
    if (status == END) status = OK;
    free(line.text);
    if (fclose(file) != 0 && status == OK) status = IO_ERROR;
    if (status == OK) *out = head;
    else {
        *error_line = line_number;
        clear_list(head);
    }
    return status;
}

static Status write_liver(FILE *stream, const Liver *liver)
{
    return fprintf(stream, "%s %s %s %02d %02d %04d %c %.*g\n",
                   liver->surname, liver->name, *liver->middle ? liver->middle : "-",
                   liver->day, liver->month, liver->year, liver->sex,
                   DECIMAL_DIG, liver->income) < 0 ? IO_ERROR : OK;
}

static Status write_numbered(FILE *stream, const Liver *liver, size_t index)
{
    if (fprintf(stream, "%zu: ", index) < 0) return IO_ERROR;
    return write_liver(stream, liver);
}

static Status write_list(FILE *stream, const Node *head, int numbered)
{
    size_t index = 1;
    for (; head; head = head->next, ++index) {
        Status status = numbered ? write_numbered(stream, &head->liver, index) :
                                   write_liver(stream, &head->liver);
        if (status != OK) return status;
    }
    return OK;
}

static Status save(const char *path, const Node *head)
{
    FILE *file;
    Status status;
    if (!*path) return INVALID;
    file = fopen(path, "w");
    if (!file) return IO_ERROR;
    status = write_list(file, head, 0);
    if (fclose(file) != 0) return IO_ERROR;
    return status;
}

static Status prompt(const char *message, Line *line)
{
    if (puts(message) == EOF || fflush(stdout) == EOF) return IO_ERROR;
    return read_line(stdin, line);
}

static Status next_match(const Node **cursor, size_t *index,
                         const Liver *criteria, unsigned mask, double eps)
{
    while (*cursor && !matches(&(*cursor)->liver, criteria, mask, eps)) {
        *cursor = (*cursor)->next;
        ++*index;
    }
    return *cursor ? OK : END;
}

static Status ask_fields(const char *message, Line *line, Liver *liver, unsigned *mask)
{
    Status status = prompt(message, line);
    if (status != OK) return status;
    status = parse_fields(line->text, liver, mask);
    return status == END ? INVALID : status;
}

static Status search(const Node *cursor, double eps, Line *line)
{
    Liver criteria;
    unsigned mask;
    size_t index = 1;
    int found = 0;
    Status status = ask_fields("surname name middle day month year sex income (* skips a field):",
                               line, &criteria, &mask);
    if (status != OK) return status;
    while (next_match(&cursor, &index, &criteria, mask, eps) == OK) {
        status = write_numbered(stdout, &cursor->liver, index);
        if (status != OK) return status;
        found = 1;
        cursor = cursor->next;
        ++index;
    }
    if (!found && puts("No matches.") == EOF) return IO_ERROR;
    return OK;
}

static Status ask_modify(Database *db, Action action, Line *line)
{
    Liver liver;
    size_t index = 0;
    Status status;
    if (action != ADD) {
        status = prompt("Resident number:", line);
        if (status != OK) return status;
        if (unsigned_number(line->text, SIZE_MAX, &index) != OK || index == 0) return INVALID;
    }
    if (action != REMOVE) {
        status = ask_fields("surname name middle day month year sex income:", line, &liver, NULL);
        if (status != OK) return status;
    }
    return modify(db, action, index, action == REMOVE ? NULL : &liver);
}

static Status ask_file(Database *db, int importing, size_t *error_line, Line *line)
{
    Node *head;
    Status status = prompt(importing ? "Input path:" : "Output path:", line);
    if (status != OK) return status;
    if (!*line->text) return INVALID;
    if (!importing) return save(line->text, db->head);
    status = load(line->text, &head, error_line);
    if (status == OK) {
        clear_history(db);
        clear_list(db->head);
        db->head = head;
    }
    return status;
}

static const char *message(Status status)
{
    switch (status) {
        case NO_MEMORY: return "out of memory";
        case NOT_FOUND: return "resident number not found";
        case INVALID: return "invalid input";
        default: return "I/O error";
    }
}

static Status menu(Database *db, double eps, Line *line)
{
    for (;;) {
        size_t command, number = 0;
        Status status = prompt("0 quit | 1 list | 2 search | 3 add | 4 edit | 5 delete | 6 export | 7 undo | 8 load", line);
        if (status == END) return OK;
        if (status == IO_ERROR) return status;
        if (status == OK) status = unsigned_number(line->text, 8, &command);
        if (status == OK) {
            switch (command) {
                case 0: return OK;
                case 1: status = write_list(stdout, db->head, 1); break;
                case 2: status = search(db->head, eps, line); break;
                case 3: status = ask_modify(db, ADD, line); break;
                case 4: status = ask_modify(db, EDIT, line); break;
                case 5: status = ask_modify(db, REMOVE, line); break;
                case 6: status = ask_file(db, 0, &number, line); break;
                case 7:
                    undo(db, &number);
                    if (printf("Undone: %zu\n", number) < 0) return IO_ERROR;
                    number = 0;
                    break;
                case 8: status = ask_file(db, 1, &number, line); break;
            }
        }
        if (status == END) return OK;
        if (status == UNCHANGED) {
            if (puts("No changes.") == EOF) return IO_ERROR;
        } else if (status != OK) {
            fprintf(stderr, "Operation failed: %s", message(status));
            if (number) fprintf(stderr, " at line %zu", number);
            fputs(".\n", stderr);

        }
    }
}

int main(int argc, char **argv)
{
    const double eps = 1e-6;
    Database db = {0};
    size_t error_line = 0;
    Status status;
    if (argc != 2 || !*argv[1]) {
        fprintf(stderr, "Usage: %s residents.txt\n", argv[0]);
        return EXIT_FAILURE;
    }
    status = load(argv[1], &db.head, &error_line);
    if (status != OK) {
        fprintf(stderr, "%s: %s", argv[1], message(status));
        if (error_line) fprintf(stderr, " at line %zu", error_line);
        fputs(".\n", stderr);
        return EXIT_FAILURE;
    }
    Line line = {0};
    status = menu(&db, eps, &line);
    free(line.text);
    clear_history(&db);
    clear_list(db.head);
    return status == OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
