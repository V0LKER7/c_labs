#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum { OK, END, INVALID, MEMORY, IO, OPEN, ROUTE, RANGE, EMPTY } Status;

typedef struct Stop {
    long long arrival, departure;
    long double x, y;
    char marker;
    struct Stop *next;
} Stop;

typedef struct Vehicle {
    Stop *stops;
    struct Vehicle *next;
    char id[];
} Vehicle;

typedef struct {
    char *text;
    size_t capacity;
} Line;

typedef enum {
    MOST_ROUTES, FEWEST_ROUTES, LONGEST_PATH, SHORTEST_PATH, LONGEST_ROUTE,
    SHORTEST_ROUTE, LONGEST_STOP, SHORTEST_STOP, TOTAL_DWELL, QUERY_COUNT
} Query;

typedef struct {
    const Vehicle *vehicle;
    long long count;
    long double distance;
} Winner;

static Status read_line(FILE *stream, Line *line)
{
    size_t len = 0;
    int ch, invalid = 0;
    while ((ch = fgetc(stream)) != EOF && ch != '\n') {
        if (ch == '\0') invalid = 1;
        if (invalid) continue;
        if (len + 1 >= line->capacity) {
            if (line->capacity > SIZE_MAX / 2) return MEMORY;
            size_t capacity = line->capacity ? line->capacity * 2 : 128;
            char *text = realloc(line->text, capacity);
            if (!text) return MEMORY;
            line->text = text;
            line->capacity = capacity;
        }
        line->text[len++] = (char)ch;
    }
    if (ferror(stream)) return IO;
    if (invalid) return INVALID;
    if (ch == EOF && len == 0) return END;
    if (line->text) line->text[len] = '\0';
    return OK;
}

static Status split(char *text, char **fields, size_t count)
{
    const char *space = " \t\r\v\f";
    for (size_t i = 0; i < count; ++i) {
        text += strspn(text, space);
        if (!*text) return INVALID;
        fields[i] = text;
        text += strcspn(text, space);
        if (*text) *text++ = '\0';
    }
    return text[strspn(text, space)] ? INVALID : OK;
}

static Status timestamp(const char *date, const char *time, long long *result)
{
    const char *parts[] = {date, time};
    const char *patterns[] = {"dd.dd.dddd", "dd:dd:dd"};
    int value[6] = {0};
    int field = 0;
    for (int i = 0; i < 2; ++i, ++field) {
        if (strlen(parts[i]) != strlen(patterns[i])) return INVALID;
        for (size_t j = 0; patterns[i][j]; ++j) {
            char ch = parts[i][j];
            if (patterns[i][j] == 'd') {
                if (ch < '0' || ch > '9') return INVALID;
                value[field] = 10 * value[field] + ch - '0';
            } else {
                if (ch != patterns[i][j]) return INVALID;
                ++field;
            }
        }
    }
    const int days_in_month[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int day = value[0], month = value[1], year = value[2];
    int leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    if (!year || month < 1 || month > 12 || day < 1 ||
        day > days_in_month[month - 1] + (month == 2 && leap) ||
        value[3] > 23 || value[4] > 59 || value[5] > 59) return INVALID;
    long long y = year - 1;
    long long days = 365 * y + y / 4 - y / 100 + y / 400 + day - 1;
    for (int m = 1; m < month; ++m) days += days_in_month[m - 1] + (m == 2 && leap);
    *result = days * 86400 + value[3] * 3600L + value[4] * 60 + value[5];
    return OK;
}

/* Operands are finite nonnegative magnitudes, so their difference fits. */
static int compare_real(long double a, long double b, long double epsilon)
{
    long double delta = a - b;
    if (delta > epsilon) return 1;
    if (delta < -epsilon) return -1;
    return 0;
}

static Status coordinate(const char *text, long double *result)
{
    char *end;
    long double value = strtold(text, &end);
    if (end == text || *end || strpbrk(text, "xXpP")) return INVALID;
    /* An exact representability check, not a comparison of route distances. */
    if (!isfinite(value) || compare_real(fabsl(value), LDBL_MAX / 4, 0) > 0) return RANGE;
    *result = value;
    return OK;
}

static Status parse_stop(char *line, char **id, Stop *stop)
{
    char *part[6];
    if (split(line, part, 6) != OK || part[5][1] || !strchr("SME", part[5][0]) ||
        timestamp(part[1], part[2], &stop->arrival) != OK ||
        timestamp(part[3], part[4], &stop->departure) != OK ||
        stop->departure < stop->arrival) return INVALID;
    *id = part[0];
    stop->marker = part[5][0];
    return OK;
}

static Status add_stop(Vehicle **head, const char *id, const Stop *data)
{
    Vehicle **at = head;
    while (*at && strcmp((*at)->id, id) < 0) at = &(*at)->next;
    if (!*at || strcmp((*at)->id, id)) {
        size_t len = strlen(id);
        if (len >= SIZE_MAX - sizeof(Vehicle)) return MEMORY;
        Vehicle *vehicle = malloc(sizeof(*vehicle) + len + 1);
        if (!vehicle) return MEMORY;
        memcpy(vehicle->id, id, len + 1);
        vehicle->stops = NULL;
        vehicle->next = *at;
        *at = vehicle;
    }
    Stop *stop = malloc(sizeof(*stop));
    if (!stop) return MEMORY;
    *stop = *data;
    stop->next = (*at)->stops;
    (*at)->stops = stop;
    return OK;
}

static Status load_file(const char *path, Vehicle **head, size_t *line_number)
{
    *line_number = 0;
    if (!path || !*path) return INVALID;
    FILE *file = fopen(path, "r");
    if (!file) return OPEN;
    Line line = {NULL, 0};
    Stop stop = {0};
    char *part[2];
    Status status = read_line(file, &line);
    *line_number = 1;
    if (status == END || (status == OK && (!line.text || split(line.text, part, 2) != OK)))
        status = INVALID;
    if (status == OK) status = coordinate(part[0], &stop.x);
    if (status == OK) status = coordinate(part[1], &stop.y);
    while (status == OK) {
        ++*line_number;
        status = read_line(file, &line);
        if (status == END) {
            status = OK;
            break;
        }
        if (status != OK) break;
        if (!line.text || !line.text[strspn(line.text, " \t\r\v\f")]) continue;
        char *id;
        status = parse_stop(line.text, &id, &stop);
        if (status == OK) status = add_stop(head, id, &stop);
    }
    free(line.text);
    if (fclose(file) != 0 && status == OK) status = IO;
    return status;
}

static int compare_stop_time(const Stop *a, const Stop *b)
{
    if (a->arrival != b->arrival) return a->arrival < b->arrival ? -1 : 1;
    return (a->departure > b->departure) - (a->departure < b->departure);
}

static void sort_stops(Stop **head)
{
    Stop *left = *head;
    if (!left || !left->next) return;
    Stop *slow = left, *fast = left->next;
    while (fast && fast->next) {
        slow = slow->next;
        fast = fast->next->next;
    }
    Stop *right = slow->next;
    slow->next = NULL;
    sort_stops(&left);
    sort_stops(&right);
    Stop **tail = head;
    while (left && right) {
        Stop **first = compare_stop_time(left, right) <= 0 ? &left : &right;
        *tail = *first;
        *first = (*first)->next;
        tail = &(*tail)->next;
    }
    *tail = left ? left : right;
}

static Status order_routes(Stop **head)
{
    int open = 0;
    long long departure = 0;
    sort_stops(head);
    for (Stop **link = head; *link;) {
        Stop *first = *link, *after = first;
        Stop *start = NULL, *middle = NULL, *end = NULL;
        if (departure > first->arrival) return ROUTE;
        do {
            Stop **slot = after->marker == 'S' ? &start : after->marker == 'E' ? &end : &middle;
            if (*slot) return ROUTE; /* Repeated markers have no defined relative order. */
            *slot = after;
            after = after->next;
        } while (after && compare_stop_time(first, after) == 0);

        if (first->arrival != first->departure && first->next != after) return ROUTE;
        /* Starting inside a route makes E precede S; M could then belong to either route. */
        if (open && start && end && middle) return ROUTE;
        Stop *order[] = {open ? middle : start, open ? end : middle, open ? start : end};
        for (size_t i = 0; i < sizeof order / sizeof *order; ++i) {
            const Stop *s = order[i];
            if (!s) continue;
            if (open ? s->marker == 'S' : s->marker != 'S') return ROUTE;
            open = s->marker != 'E';
        }
        departure = first->departure;
        for (size_t i = 0; i < sizeof order / sizeof *order; ++i) {
            if (!order[i]) continue;
            *link = order[i];
            link = &order[i]->next;
        }
        *link = after;
    }
    return open ? ROUTE : OK;
}

static void observe_count(Winner *winner, const Vehicle *v, long long value, int maximize)
{
    if (!winner->vehicle || (maximize ? value > winner->count : value < winner->count)) {
        winner->vehicle = v;
        winner->count = value;
    }
}

static void observe_distance(Winner *winner, const Vehicle *v, long double value,
                             int direction, long double epsilon)
{
    if (!winner->vehicle || compare_real(value, winner->distance, epsilon) == direction) {
        winner->vehicle = v;
        winner->distance = value;
    }
}

static Status measure(const Vehicle *v, Winner *w, long double epsilon)
{
    long long routes = 0, dwell = 0;
    long double path = 0, route = 0;
    const Stop *prev = NULL;
    for (const Stop *s = v->stops; s; prev = s, s = s->next) {
        if (s->marker == 'S') {
            route = 0;
        } else {
            long double segment = hypotl(s->x - prev->x, s->y - prev->y);
            if (!isfinite(segment) || compare_real(segment, LDBL_MAX - route, 0) >= 0)
                return RANGE;
            route += segment;
            if (s->marker == 'E') {
                if (compare_real(route, LDBL_MAX - path, 0) >= 0) return RANGE;
                ++routes;
                path += route;
                observe_distance(&w[LONGEST_ROUTE], v, route, 1, epsilon);
                observe_distance(&w[SHORTEST_ROUTE], v, route, -1, epsilon);
            }
        }
        long long stop = s->departure - s->arrival;
        dwell += stop;
        observe_count(&w[LONGEST_STOP], v, stop, 1);
        observe_count(&w[SHORTEST_STOP], v, stop, 0);
    }

    observe_count(&w[MOST_ROUTES], v, routes, 1);
    observe_count(&w[FEWEST_ROUTES], v, routes, 0);
    observe_distance(&w[LONGEST_PATH], v, path, 1, epsilon);
    observe_distance(&w[SHORTEST_PATH], v, path, -1, epsilon);
    observe_count(&w[TOTAL_DWELL], v, dwell, 1);
    return OK;
}

static void clear(Vehicle *head)
{
    while (head) {
        Vehicle *next_vehicle = head->next;
        Stop *s = head->stops;
        while (s) {
            Stop *next = s->next;
            free(s);
            s = next;
        }
        free(head);
        head = next_vehicle;
    }
}

static Status dialog(const Winner *w)
{
    const char *labels[] = {"Most routes", "Fewest routes", "Longest path", "Shortest path",
                            "Longest route", "Shortest route", "Longest stop", "Shortest stop",
                            "Most total dwell"};
    for (size_t i = 0; i < QUERY_COUNT; ++i)
        if (printf("%zu %s\n", i + 1, labels[i]) < 0) return IO;
    if (puts("0 Quit") == EOF || fflush(stdout) == EOF) return IO;
    Line line = {NULL, 0};
    Status status;
    while ((status = read_line(stdin, &line)) == OK || status == INVALID) {
        if (status == OK && (!line.text || !line.text[strspn(line.text, " \t\r\v\f")])) continue;
        char *part[1];
        if (status == INVALID || split(line.text, part, 1) != OK ||
            part[0][1] || part[0][0] < '0' || part[0][0] > '9') {
            if (puts("Invalid command") == EOF || fflush(stdout) == EOF) {
                status = IO;
                break;
            }
            continue;
        }
        if (part[0][0] == '0') break;
        size_t i = (size_t)(part[0][0] - '1');
        int written = i >= LONGEST_PATH && i <= SHORTEST_ROUTE
            ? printf("%s: %s %.15Lg\n", labels[i], w[i].vehicle->id, w[i].distance)
            : printf("%s: %s %lld\n", labels[i], w[i].vehicle->id, w[i].count);
        if (written < 0 || fflush(stdout) == EOF) {
            status = IO;
            break;
        }
    }
    free(line.text);
    return status == END ? OK : status;
}

static void report_error(Status status)
{
    const char *messages[] = {"", "", "invalid input", "out of memory", "I/O error",
                              "cannot open file", "invalid route or conflicting timestamps",
                              "coordinate or distance out of range", "no stop records"};
    fprintf(stderr, "%s\n", messages[status]);
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fputs("Usage: task stop-file [stop-file ...]\n", stderr);
        return EXIT_FAILURE;
    }
    const long double epsilon = 1e-9L;
    Vehicle *head = NULL;
    Winner winners[QUERY_COUNT] = {{0}};
    Status status = OK;
    for (int i = 1; i < argc && status == OK; ++i) {
        size_t line;
        status = load_file(argv[i], &head, &line);
        if (status != OK) {
            fprintf(stderr, "%s", argv[i]);
            if (line) fprintf(stderr, ":%zu", line);
            fputs(": ", stderr);
        }
    }
    if (status == OK && !head) status = EMPTY;
    for (Vehicle *v = head; v && status == OK; v = v->next) {
        status = order_routes(&v->stops);
        if (status == OK) status = measure(v, winners, epsilon);
        if (status != OK) fprintf(stderr, "%s: ", v->id);
    }
    if (status == OK) status = dialog(winners);
    if (status != OK) report_error(status);
    clear(head);
    return status == OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
