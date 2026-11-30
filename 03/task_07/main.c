#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { NAME_SIZE = 64, LINE_SIZE = 512 };
enum { SURNAME = 1, GIVEN = 2, MIDDLE = 4, BIRTH = 8, SEX = 16, INCOME = 32, ALL = 63 };
typedef enum { OK, END, INVALID, IO_ERROR, NO_MEMORY, NOT_FOUND, UNCHANGED } Status;

typedef struct {
    char surname[NAME_SIZE], name[NAME_SIZE], middle[NAME_SIZE];
    int day, month, year;
    char sex;
    double income;
} Liver;

typedef struct Node {
    Liver liver;
    struct Node *next;
} Node;

typedef enum { ADD, EDIT, REMOVE } Action;

typedef struct Change {
    Action action;
    Node *node, *previous;
    Liver old;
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

static Status parse_name(const char *text, int optional, char out[NAME_SIZE])
{
    const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    size_t n = strlen(text);
    if (optional && strcmp(text, "-") == 0) {
        *out = '\0';
        return OK;
    }
    if (!n || n >= NAME_SIZE || strspn(text, letters) != n) return INVALID;
    memcpy(out, text, n + 1);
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
    *out = fabs(income);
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
    if (((use & SURNAME) && parse_name(fields[0], 0, liver.surname) != OK) ||
        ((use & GIVEN) && parse_name(fields[1], 0, liver.name) != OK) ||
        ((use & MIDDLE) && parse_name(fields[2], 1, liver.middle) != OK) ||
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

static int matches(const Liver *liver, const Liver *criteria, unsigned mask, double eps)
{
    return (!(mask & SURNAME) || strcmp(liver->surname, criteria->surname) == 0) &&
           (!(mask & GIVEN) || strcmp(liver->name, criteria->name) == 0) &&
           (!(mask & MIDDLE) || strcmp(liver->middle, criteria->middle) == 0) &&
           (!(mask & BIRTH) || birth_key(liver) == birth_key(criteria)) &&
           (!(mask & SEX) || liver->sex == criteria->sex) &&
           (!(mask & INCOME) || fabs(liver->income - criteria->income) <= eps);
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
    Node *node = malloc(sizeof(*node));
    if (!node) return NO_MEMORY;
    node->liver = *liver;
    node->next = NULL;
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

static Status select_node(Node *head, size_t index, Node **out, Node **previous)
{
    Node *prev = NULL;
    for (; head && index > 1; --index) {
        prev = head;
        head = head->next;
    }
    if (!head) return NOT_FOUND;
    *out = head;
    *previous = prev;
    return OK;
}

static void detach(Node **head, const Node *node)
{
    while (*head != node) head = &(*head)->next;
    *head = node->next;
}

static Status modify(Database *db, Action action, size_t index, const Liver *replacement)
{
    Node *node, *prev = NULL;
    Change *change;
    Status status;
    if (db->count == (size_t)-1) return NO_MEMORY;
    if (action == ADD) {
        status = new_node(replacement, &node);
    } else {
        if (index == 0) return INVALID;
        status = select_node(db->head, index, &node, &prev);
        if (status == OK && action == EDIT && matches(&node->liver, replacement, ALL, 0.0))
            return UNCHANGED;
    }
    if (status != OK) return status;
    change = malloc(sizeof(*change));
    if (!change) {
        if (action == ADD) free(node);
        return NO_MEMORY;
    }
    *change = (Change){action, node, prev, node->liver, db->history};
    if (action == ADD) {
        insert(&db->head, node);
    } else if (action == REMOVE) {
        *(prev ? &prev->next : &db->head) = node->next;
    } else if (birth_key(&node->liver) != birth_key(replacement)) {
        *(prev ? &prev->next : &db->head) = node->next;
        node->liver = *replacement;
        insert(&db->head, node);
    } else {
        node->liver = *replacement;
    }
    db->history = change;
    ++db->count;
    return OK;
}

static void clear_history(Database *db)
{
    while (db->history) {
        Change *change = db->history;
        db->history = change->next;
        if (change->action == REMOVE) free(change->node);
        free(change);
    }
    db->count = 0;
}

static void undo(Database *db, size_t *out)
{
    size_t remaining = db->count / 2;
    *out = remaining;
    while (remaining > 0) {
        Change *change = db->history;
        Node *node = change->node;
        db->history = change->next;
        if (change->action != REMOVE) detach(&db->head, node);
        if (change->action == ADD) {
            free(node);
        } else {
            /* LIFO restores the old predecessor, including the order of equal dates. */
            Node **link = change->previous ? &change->previous->next : &db->head;
            node->liver = change->old;
            node->next = *link;
            *link = node;
        }
        free(change);
        --remaining;
    }
    clear_history(db);
}

static Status read_line(FILE *stream, char out[LINE_SIZE])
{
    size_t n = 0;
    int c, invalid = 0;
    while ((c = fgetc(stream)) != EOF && c != '\n') {
        if (c == 0 || n == LINE_SIZE - 1) invalid = 1;
        else out[n++] = (char)c;
    }
    if (ferror(stream)) return IO_ERROR;
    if (invalid) return INVALID;
    if (c == EOF && n == 0) return END;
    if (n && out[n - 1] == '\r') --n;
    out[n] = '\0';
    return OK;
}

static Status load(const char *path, Node **out, size_t *error_line)
{
    FILE *file = fopen(path, "r");
    Node *head = NULL;
    char line[LINE_SIZE];
    size_t line_number = 0;
    Status status;
    if (!file) return IO_ERROR;
    while ((status = read_line(file, line)) != END) {
        Liver liver;
        Node *node;
        ++line_number;
        if (status != OK) break;
        status = parse_fields(line, &liver, NULL);
        if (status == END) continue;
        if (status != OK) break;
        status = new_node(&liver, &node);
        if (status != OK) break;
        insert(&head, node);
    }
    if (status == END) status = OK;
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

static Status prompt(const char *message, char line[LINE_SIZE])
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

static Status ask_fields(const char *message, Liver *liver, unsigned *mask)
{
    char line[LINE_SIZE];
    Status status = prompt(message, line);
    if (status != OK) return status;
    status = parse_fields(line, liver, mask);
    return status == END ? INVALID : status;
}

static Status search(const Node *cursor, double eps)
{
    Liver criteria;
    unsigned mask;
    size_t index = 1;
    int found = 0;
    Status status = ask_fields("surname name middle day month year sex income (* skips a field):",
                               &criteria, &mask);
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

static Status ask_modify(Database *db, Action action)
{
    char line[LINE_SIZE];
    Liver liver;
    size_t index = 0;
    Status status;
    if (action != ADD) {
        status = prompt("Resident number:", line);
        if (status != OK) return status;
        if (unsigned_number(line, (size_t)-1, &index) != OK || index == 0) return INVALID;
    }
    if (action != REMOVE) {
        status = ask_fields("surname name middle day month year sex income:", &liver, NULL);
        if (status != OK) return status;
    }
    return modify(db, action, index, action == REMOVE ? NULL : &liver);
}

static Status ask_file(Database *db, int importing, size_t *error_line)
{
    char line[LINE_SIZE];
    Node *head;
    Status status = prompt(importing ? "Input path:" : "Output path:", line);
    if (status != OK) return status;
    if (!*line) return INVALID;
    if (!importing) return save(line, db->head);
    status = load(line, &head, error_line);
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

static Status menu(Database *db, double eps)
{
    char line[LINE_SIZE];
    for (;;) {
        size_t command, number = 0;
        Status status = prompt("0 quit | 1 list | 2 search | 3 add | 4 edit | 5 delete | 6 export | 7 undo | 8 load", line);
        if (status == END) return OK;
        if (status == IO_ERROR) return status;
        if (status == OK) status = unsigned_number(line, 8, &command);
        if (status == OK) {
            switch (command) {
                case 0: return OK;
                case 1: status = write_list(stdout, db->head, 1); break;
                case 2: status = search(db->head, eps); break;
                case 3: status = ask_modify(db, ADD); break;
                case 4: status = ask_modify(db, EDIT); break;
                case 5: status = ask_modify(db, REMOVE); break;
                case 6: status = ask_file(db, 0, &number); break;
                case 7:
                    undo(db, &number);
                    if (printf("Undone: %zu\n", number) < 0) return IO_ERROR;
                    number = 0;
                    break;
                case 8: status = ask_file(db, 1, &number); break;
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
    status = menu(&db, eps);
    clear_history(&db);
    clear_list(db.head);
    return status == OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
