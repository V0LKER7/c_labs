#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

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

static Status write_node(FILE *file, const Node *node, size_t depth)
{
    const char spaces[] = "                                ";
    const size_t block = (sizeof spaces - 1) / 2;

    while (depth) {
        size_t chunk = depth < block ? depth : block;
        if (fwrite(spaces, 2, chunk, file) != chunk)
            return IO_ERROR;
        depth -= chunk;
    }
    if (fwrite(node->label, 1, node->length, file) != node->length ||
        fputc('\n', file) == EOF)
        return IO_ERROR;
    return OK;
}

static Status write_tree(FILE *file, const Node *node)
{
    size_t depth = 0;

    while (node) {
        Status status = write_node(file, node, depth);
        if (status != OK)
            return status;
        if (node->child) {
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

    while (status == OK) {
        Node *root = NULL;
        ++*line_number;
        status = read_line(input, &line, &capacity);
        if (status == OK)
            status = parse_tree(line, &root);
        if (status == OK && !first && fputc('\n', output) == EOF)
            status = IO_ERROR;
        if (status == OK)
            status = write_tree(output, root);
        free_tree(root);
        first = 0;
    }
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
