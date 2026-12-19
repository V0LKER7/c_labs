#define _XOPEN_SOURCE 700
#include <ctype.h>
#include <fcntl.h>
#include <locale.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wchar.h>

typedef enum { OK, END, INVALID, NO_MEMORY, IO_ERROR, SAME_FILE } Status;

typedef struct Node {
    const char *label;
    size_t length;
    struct Node *parent, *child, *next;
} Node;

static Status read_line(FILE *file, char **line, size_t *capacity)
{
    size_t length = 0;
    int c;

    while ((c = fgetc(file)) != EOF && c != '\n') {
        if (c == '\0')
            return INVALID;
        if (length + 1 >= *capacity) {
            size_t size = *capacity <= SIZE_MAX / 2 ? 2 * *capacity : SIZE_MAX;
            if (size == 0)
                size = 128;
            if (size <= length + 1)
                return NO_MEMORY;
            char *grown = realloc(*line, size);
            if (!grown)
                return NO_MEMORY;
            *line = grown;
            *capacity = size;
        }
        (*line)[length++] = (char)c;
    }
    if (ferror(file))
        return IO_ERROR;
    if (length == 0)
        return c == EOF ? END : INVALID;
    (*line)[length] = '\0';
    return OK;
}

static const char *skip_space(const char *p)
{
    while (isspace((unsigned char)*p))
        ++p;
    return p;
}

static Status parse_label(const char **cursor, const char **label, size_t *length)
{
    const char *start = skip_space(*cursor);
    const char *p = start;
    while (*p && !isspace((unsigned char)*p) && !iscntrl((unsigned char)*p) &&
           *p != '(' && *p != ')' && *p != ',')
        ++p;
    if (p == start)
        return INVALID;
    *label = start;
    *length = (size_t)(p - start);
    *cursor = skip_space(p);
    return OK;
}

/* Labels borrow the line buffer. The caller owns even a partial tree. */
static Status parse_tree(const char *line, Node **root)
{
    Node *parent = NULL;
    Node **slot = root;
    const char *p = line;

    *root = NULL;
    for (;;) {
        const char *label;
        size_t length;
        Status status = parse_label(&p, &label, &length);
        if (status != OK)
            return status;
        Node *node = malloc(sizeof *node);
        if (!node)
            return NO_MEMORY;
        *node = (Node){label, length, parent, NULL, NULL};
        *slot = node;


        if (*p == '(') {
            parent = node;
            slot = &node->child;
            ++p;
            continue;
        }
        while (parent && *p == ')') {
            node = parent;
            parent = node->parent;
            p = skip_space(p + 1);
        }
        if (!parent)
            return *p == '\0' ? OK : INVALID;
        if (*p != ',')
            return INVALID;
        slot = &node->next;
        ++p;
    }
}

static void free_tree(Node *node)
{
    while (node) {
        if (node->child) {
            Node *child = node->child;
            node->child = child->next;
            node = child;
        } else {
            Node *parent = node->parent;
            free(node);
            node = parent;
        }
    }
}

static Status write_node(FILE *file, const Node *node,
                         const char *continuations, size_t depth)
{
    if (depth) {
        for (size_t i = 0; i < depth - 1; ++i) {
            if (fputs(continuations[i] ? "│   " : "    ", file) == EOF)
                return IO_ERROR;
        }
        if (fputs(node->next ? "├── " : "└── ", file) == EOF)
            return IO_ERROR;
    }
    if (fwrite(node->label, 1, node->length, file) != node->length ||
        fputc('\n', file) == EOF)
        return IO_ERROR;
    return OK;
}

static Status write_compact_tree(FILE *file, const Node *node)
{
    char *continuations = NULL;
    size_t depth = 0, capacity = 0;
    Status status = OK;

    while (node) {
        status = write_node(file, node, continuations, depth);
        if (status != OK)
            break;
        if (node->child) {
            if (depth > capacity) {
                size_t size = capacity == 0 ? 32 :
                              capacity <= SIZE_MAX / 2 ? 2 * capacity : SIZE_MAX;
                char *grown = realloc(continuations, size);
                if (!grown) {
                    status = NO_MEMORY;
                    break;
                }
                continuations = grown;
                capacity = size;
            }
            if (depth)
                continuations[depth - 1] = node->next != NULL;
            node = node->child;
            ++depth;
        } else {
            while (node->parent && !node->next) {
                node = node->parent;
                --depth;
            }
            node = node->next;
        }
    }
    free(continuations);
    return status;
}

enum { DIAGRAM_COLUMNS = 116, DIAGRAM_NODES = 128, DIAGRAM_LEVELS = 20, SIBLING_GAP = 3 };

typedef struct {
    const Node *node;
    int level, child, count;
    int box, padding, span, children_span, center;
} DiagramNode;

static int label_columns(const Node *node)
{
    const char *text = node->label;
    size_t left = node->length;
    mbstate_t state = {0};
    int columns = 0;

    while (left) {
        wchar_t ch;
        size_t used = mbrtowc(&ch, text, left, &state);
        if (used == 0 || used > left)
            return 0;
        int width = wcwidth(ch);
        if (width <= 0 || width > DIAGRAM_COLUMNS - 4 - columns)
            return 0;
        columns += width;
        text += used;
        left -= used;
    }
    return columns;
}

static int layout_diagram(const Node *root, DiagramNode nodes[DIAGRAM_NODES])
{
    int count = 1;
    nodes[0] = (DiagramNode){.node = root};

    for (int i = 0; i < count; ++i) {
        DiagramNode *entry = &nodes[i];
        int width = label_columns(entry->node);
        if (!width)
            return 0;
        entry->padding = 1 + (width % 2 == 0);
        entry->box = width + entry->padding + 3;
        entry->child = count;
        for (const Node *child = entry->node->child; child; child = child->next) {
            if (count == DIAGRAM_NODES || entry->level + 1 == DIAGRAM_LEVELS)
                return 0;
            nodes[count++] = (DiagramNode){.node = child, .level = entry->level + 1};
            ++entry->count;
        }
    }
    for (int i = count - 1; i >= 0; --i) {
        DiagramNode *entry = &nodes[i];
        int group = 0;
        for (int j = 0; j < entry->count; ++j)
            group += nodes[entry->child + j].span + (j ? SIBLING_GAP : 0);
        entry->children_span = group;
        entry->span = group > entry->box ? group : entry->box;
        if (entry->span > DIAGRAM_COLUMNS)
            return 0;
    }
    nodes[0].center = nodes[0].span / 2;
    for (int i = 0; i < count; ++i) {
        const DiagramNode *entry = &nodes[i];
        int start = entry->center - entry->children_span / 2;
        for (int j = 0; j < entry->count; ++j) {
            DiagramNode *child = &nodes[entry->child + j];
            child->center = start + child->span / 2;
            start += child->span + SIBLING_GAP;
        }
    }
    for (int i = count - 1; i >= 0; --i) {
        DiagramNode *entry = &nodes[i];
        if (!entry->count)
            continue;
        int first = nodes[entry->child].center;
        int last = nodes[entry->child + entry->count - 1].center;
        int room = (entry->span - entry->box) / 2;
        int low = entry->center - room, high = entry->center + room;
        int middle = (first + last) / 2;
        entry->center = middle < low ? low : middle > high ? high : middle;
    }
    return count;
}

static int write_repeat(FILE *file, const char *text, int count)
{
    for (int i = 0; i < count; ++i)
        if (fputs(text, file) == EOF)
            return 0;
    return 1;
}

static int write_boxes(FILE *file, const DiagramNode *nodes, int first, int end)
{
    const char *left[] = {"╭", "│", "╰"};
    const char *right[] = {"╮", "│", "╯"};

    for (int row = 0; row < 3; ++row) {
        int column = 0;
        for (int i = first; i < end; ++i) {
            const DiagramNode *entry = &nodes[i];
            const Node *node = entry->node;
            int start = entry->center - entry->box / 2;
            if (!write_repeat(file, " ", start - column) || fputs(left[row], file) == EOF)
                return 0;
            if (row == 1) {
                if (fputc(' ', file) == EOF ||
                    fwrite(node->label, 1, node->length, file) != node->length ||
                    !write_repeat(file, " ", entry->padding))
                    return 0;
            } else if (!write_repeat(file, "─", entry->box - 2)) {
                return 0;
            }
            if (fputs(right[row], file) == EOF)
                return 0;
            column = start + entry->box;
        }
        if (fputc('\n', file) == EOF)
            return 0;
    }
    return 1;
}

static int write_connectors(FILE *file, const DiagramNode *nodes, int first, int end)
{
    enum { LEFT = 1, RIGHT = 2, UP = 4, DOWN = 8 };
    const char *glyphs[] = {
        " ", "─", "─", "─", "│", "┘", "└", "┴",
        "│", "┐", "┌", "┬", "│", "┤", "├", "┼"
    };
    unsigned char edges[DIAGRAM_COLUMNS] = {0};

    for (int i = first; i < end; ++i) {
        const DiagramNode *entry = &nodes[i];
        if (!entry->count)
            continue;
        int start = entry->center, finish = entry->center;
        edges[entry->center] |= UP;
        for (int j = 0; j < entry->count; ++j) {
            int column = nodes[entry->child + j].center;
            edges[column] |= DOWN;
            if (column < start)
                start = column;
            if (column > finish)
                finish = column;
        }
        for (int column = start; column < finish; ++column) {
            edges[column] |= RIGHT;
            edges[column + 1] |= LEFT;
        }
    }
    for (int row = 0; row < 3; ++row) {
        int mask = row == 0 ? UP : row == 1 ? LEFT | RIGHT | UP | DOWN : DOWN;
        int end_column = DIAGRAM_COLUMNS;
        while (end_column > 0 && !(edges[end_column - 1] & mask))
            --end_column;
        for (int column = 0; column < end_column; ++column)
            if (fputs(glyphs[edges[column] & mask], file) == EOF)
                return 0;
        if (fputc('\n', file) == EOF)
            return 0;
    }
    return 1;
}

static Status write_tree(FILE *file, const Node *root, locale_t locale)
{
    DiagramNode nodes[DIAGRAM_NODES];
    locale_t previous = locale ? uselocale(locale) : (locale_t)0;
    int count = layout_diagram(root, nodes);
    if (previous)
        uselocale(previous);
    if (!count)
        return write_compact_tree(file, root);

    for (int first = 0; first < count;) {
        int end = first + 1;
        while (end < count && nodes[end].level == nodes[first].level)
            ++end;
        if (!write_boxes(file, nodes, first, end) ||
            (end < count && !write_connectors(file, nodes, first, end)))
            return IO_ERROR;
        first = end;
    }
    return OK;
}

static Status open_output(FILE *input, const char *path, FILE **output)
{
    struct stat src, dst;
    *output = NULL;
    if (fstat(fileno(input), &src) != 0)
        return IO_ERROR;

    /* Check the opened file, not the path, before truncating it. */
    int fd = open(path, O_WRONLY | O_CREAT | O_NONBLOCK, 0666);
    if (fd < 0)
        return IO_ERROR;
    Status status = IO_ERROR;
    if (fstat(fd, &dst) == 0 && S_ISREG(dst.st_mode)) {
        if (src.st_dev == dst.st_dev && src.st_ino == dst.st_ino) {
            status = SAME_FILE;
        } else {
            *output = fdopen(fd, "w");
            if (*output)
                return ftruncate(fd, 0) == 0 ? OK : IO_ERROR;
        }
    }
    close(fd);
    return status;
}

static Status convert(FILE *input, FILE *output, size_t *line_number)
{
    char *line = NULL;
    size_t capacity = 0;
    int first = 1;
    Status status = OK;
    locale_t locale = newlocale(LC_CTYPE_MASK, "en_US.UTF-8", (locale_t)0);
    if (!locale)
        locale = newlocale(LC_CTYPE_MASK, "C.UTF-8", (locale_t)0);

    while (status == OK) {
        Node *root = NULL;
        ++*line_number;
        status = read_line(input, &line, &capacity);
        if (status == OK)
            status = parse_tree(line, &root);
        if (status == OK && !first && fputc('\n', output) == EOF)
            status = IO_ERROR;
        if (status == OK)
            status = write_tree(output, root, locale);
        free_tree(root);
        first = 0;
    }
    if (locale)
        freelocale(locale);
    free(line);
    return status == END ? OK : status;
}

int main(int argc, char *argv[])
{
    if (argc != 3 || !argv[1][0] || !argv[2][0]) {
        fputs("Usage: task <input> <output>\n", stderr);
        return EXIT_FAILURE;
    }
    FILE *input = fopen(argv[1], "rb");
    if (!input) {
        fprintf(stderr, "Cannot open input: %s\n", argv[1]);
        return EXIT_FAILURE;
    }
    FILE *output;
    size_t line_number = 0;
    Status status = open_output(input, argv[2], &output);
    if (status == OK)
        status = convert(input, output, &line_number);
    if (output && fclose(output) != 0 && status == OK)
        status = IO_ERROR;
    if (fclose(input) != 0 && status == OK)
        status = IO_ERROR;

    if (status == INVALID)
        fprintf(stderr, "Invalid expression on line %zu\n", line_number);
    else if (status == NO_MEMORY)
        fputs("Not enough memory\n", stderr);
    else if (status == SAME_FILE)
        fputs("Input and output refer to the same file\n", stderr);
    else if (status == IO_ERROR)
        fputs("File I/O error\n", stderr);
    return status == OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
