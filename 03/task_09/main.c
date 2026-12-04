#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum { OK, END, INVALID, IO, MEMORY, RANGE } Status;
typedef struct { unsigned char *ptr; size_t len; } Bytes;
typedef struct { Bytes bytes; size_t cap; } Buffer;

typedef struct Node {
    size_t length, count;
    struct Node *left, *right, *parent;
    unsigned char word[];
} Node;

typedef struct { Node *root; size_t size; } Tree;

static Status push_byte(Buffer *buf, unsigned char byte)
{
    size_t n = buf->bytes.len;
    if (n > SIZE_MAX - 2) return RANGE;
    if (buf->cap < n + 2) {
        size_t cap = !buf->cap ? 64 : buf->cap > SIZE_MAX / 2 ? SIZE_MAX : buf->cap * 2;
        unsigned char *ptr = realloc(buf->bytes.ptr, cap);
        if (!ptr) return MEMORY;
        buf->bytes.ptr = ptr;
        buf->cap = cap;
    }
    buf->bytes.ptr[n] = byte;
    buf->bytes.ptr[n + 1] = '\0';
    buf->bytes.len = n + 1;
    return OK;
}

static int compare(const unsigned char *a, size_t n, const unsigned char *b, size_t m)
{
    int cmp = memcmp(a, b, n < m ? n : m);
    return cmp ? cmp : (n > m) - (n < m);
}

static Status add_node(Tree *tree, Node **link, Node *parent, Bytes word, size_t count)
{
    if (!word.len || !count) return INVALID;
    if (tree->size == SIZE_MAX || word.len > SIZE_MAX - sizeof(Node)) return RANGE;
    Node *node = malloc(sizeof *node + word.len);
    if (!node) return MEMORY;
    node->length = word.len;
    node->count = count;
    node->left = node->right = NULL;
    node->parent = parent;
    memcpy(node->word, word.ptr, word.len);
    *link = node;
    ++tree->size;
    return OK;
}

static Status insert(Tree *tree, Bytes word)
{
    Node **link = &tree->root;
    Node *parent = NULL;
    while (*link) {
        Node *node = *link;
        int cmp = compare(word.ptr, word.len, node->word, node->length);
        if (!cmp) {
            if (node->count == SIZE_MAX) return RANGE;
            ++node->count;
            return OK;
        }
        parent = node;
        link = cmp < 0 ? &node->left : &node->right;
    }
    return add_node(tree, link, parent, word, 1);
}

static Status frequency(const Tree *tree, Bytes word, size_t *out)
{
    if (!word.len) return INVALID;
    const Node *node = tree->root;
    while (node) {
        int cmp = compare(word.ptr, word.len, node->word, node->length);
        if (!cmp) break;
        node = cmp < 0 ? node->left : node->right;
    }
    *out = node ? node->count : 0;
    return OK;
}

static void clear(Tree *tree)
{
    Node *node = tree->root;
    while (node) {
        if (node->left) node = node->left;
        else if (node->right) node = node->right;
        else {
            Node *parent = node->parent;
            if (parent) {
                if (parent->left == node) parent->left = NULL;
                else parent->right = NULL;
            }

            free(node);
            node = parent;
        }
    }
    *tree = (Tree){ 0 };
}

static const Node *leftmost(const Node *node)
{
    while (node && node->left) node = node->left;
    return node;
}

static const Node *successor(const Node *node)
{
    if (node->right) return leftmost(node->right);
    while (node->parent && node == node->parent->right) node = node->parent;
    return node->parent;
}

/* A cursor visits child slots in preorder, including empty slots. */
typedef struct { Node **link; Node *parent; size_t level; } Cursor;

static void advance(Cursor *cursor)
{
    Node *node = *cursor->link;
    if (node) {
        cursor->link = &node->left;
        cursor->parent = node;
        ++cursor->level;
        return;
    }
    while (cursor->parent && cursor->link == &cursor->parent->right) {
        Node *child = cursor->parent;
        Node *parent = child->parent;
        cursor->parent = parent;
        if (parent) cursor->link = child == parent->left ? &parent->left : &parent->right;
        --cursor->level;
    }
    if (cursor->parent) cursor->link = &cursor->parent->right;
    else *cursor = (Cursor){ 0 };
}

static Status depth(Tree tree, size_t *out)
{
    *out = 0;
    for (Cursor c = { &tree.root, NULL, 1 }; c.link; advance(&c))
        if (*c.link && c.level > *out) *out = c.level;
    return OK;
}

static Status extreme(const Tree *tree, int longest, const Node **out)
{
    *out = leftmost(tree->root);
    for (const Node *node = *out; node; node = successor(node)) {
        if (longest ? node->length > (*out)->length : node->length < (*out)->length)
            *out = node;
    }
    return OK;
}

static int by_frequency(const void *a, const void *b)
{
    const Node *left = *(const Node *const *)a;
    const Node *right = *(const Node *const *)b;
    if (left->count != right->count) return left->count > right->count ? -1 : 1;
    return compare(left->word, left->length, right->word, right->length);
}

static Status top_words(const Tree *tree, size_t n, const Node ***out, size_t *length)
{
    if (!n) return INVALID;
    *out = NULL;
    *length = n < tree->size ? n : tree->size;
    if (!*length) return OK;
    if (tree->size > SIZE_MAX / sizeof **out) return RANGE;
    const Node **items = malloc(tree->size * sizeof *items);
    if (!items) return MEMORY;
    size_t i = 0;
    for (const Node *node = leftmost(tree->root); node; node = successor(node))
        items[i++] = node;
    qsort(items, i, sizeof *items, by_frequency);
    *out = items;
    return OK;
}

static Status positive(Bytes input, size_t *out)
{
    size_t value = 0;
    if (!input.len) return INVALID;
    for (size_t i = 0; i < input.len; ++i) {
        unsigned char c = input.ptr[i];
        if (c < '0' || c > '9') return INVALID;
        unsigned int digit = c - '0';
        if (value > (SIZE_MAX - digit) / 10) return RANGE;
        value = value * 10 + digit;
    }
    if (!value) return INVALID;
    *out = value;
    return OK;
}

static int hex_digit(unsigned char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static Status hex_byte(const unsigned char *text, unsigned char *out)
{
    int high = hex_digit(text[0]), low = hex_digit(text[1]);
    if (high < 0 || low < 0) return INVALID;
    *out = (unsigned char)(high * 16 + low);
    return OK;
}

static Status unescape(Bytes *word)
{
    size_t i = 0, n = 0;
    while (i < word->len) {
        unsigned char c = word->ptr[i++];
        if (c == '\\') {
            if (i == word->len) return INVALID;
            c = word->ptr[i++];
            if (c == 'n') c = '\n';
            else if (c == 'r') c = '\r';
            else if (c == 't') c = '\t';
            else if (c == 'x') {
                if (word->len - i < 2 || hex_byte(word->ptr + i, &c) != OK) return INVALID;
                i += 2;
            } else if (c != '\\' && c != '"') return INVALID;
        }
        word->ptr[n++] = c;
    }
    word->len = n;
    return OK;
}

static Status separators(int argc, char *argv[], unsigned char table[256])
{
    if (argc == 2) {
        const unsigned char defaults[] = " \t\n\r\v\f";
        for (size_t i = 0; i < sizeof defaults - 1; ++i) table[defaults[i]] = 1;
    }
    for (int i = 2; i < argc; ++i) {
        size_t len = strlen(argv[i]);
        if (len == 1) table[(unsigned char)argv[i][0]] = 1;
        else {
            unsigned char copy[4];
            if (len < 2 || len > sizeof copy || argv[i][0] != '\\') return INVALID;
            memcpy(copy, argv[i], len);
            Bytes word = { copy, len };
            if (unescape(&word) != OK || word.len != 1) return INVALID;
            table[copy[0]] = 1;
        }
    }
    return OK;
}

static Status read_text(FILE *file, const unsigned char table[256], Tree *tree)
{
    Buffer buf = { 0 };
    Status status = OK;
    int c;
    while (status == OK && (c = fgetc(file)) != EOF) {
        if (!table[(unsigned char)c]) status = push_byte(&buf, (unsigned char)c);
        else if (buf.bytes.len) {
            status = insert(tree, buf.bytes);
            buf.bytes.len = 0;
        }
    }
    if (status == OK && ferror(file)) status = IO;
    if (status == OK && buf.bytes.len) status = insert(tree, buf.bytes);
    free(buf.bytes.ptr);
    return status;
}

static Status read_line(FILE *file, Buffer *buf, int strict)
{
    buf->bytes.len = 0;
    int c;
    while ((c = fgetc(file)) != EOF && c != '\n') {
        Status status = push_byte(buf, (unsigned char)c);
        if (status != OK) return status;
    }
    if (c == '\n') return OK;
    if (ferror(file)) return IO;
    if (!buf->bytes.len) return END;
    return strict ? INVALID : OK;
}

static Status write_tree(FILE *file, Tree tree)
{
    if (fputs("BST1\n", file) == EOF) return IO;
    for (Cursor c = { &tree.root, NULL, 1 }; c.link; advance(&c)) {
        const Node *node = *c.link;
        if (!node) {
            if (fputs("#\n", file) == EOF) return IO;
        } else {
            if (fprintf(file, "%zu ", node->count) < 0) return IO;
            for (size_t i = 0; i < node->length; ++i)
                if (fprintf(file, "%02X", (unsigned int)node->word[i]) < 0) return IO;
            if (fputc('\n', file) == EOF) return IO;
        }
    }
    return OK;
}

static Status decode_record(Bytes line, Bytes *word, size_t *count)
{
    size_t split = 0;
    while (split < line.len && line.ptr[split] != ' ') ++split;
    if (split == line.len) return INVALID;
    Status status = positive((Bytes){ line.ptr, split }, count);
    if (status != OK) return status == RANGE ? INVALID : status;
    size_t digits = line.len - split - 1;
    if (!digits || digits % 2) return INVALID;
    *word = (Bytes){ line.ptr + split + 1, digits / 2 };
    for (size_t i = 0; i < word->len; ++i)
        if (hex_byte(word->ptr + 2 * i, &word->ptr[i]) != OK) return INVALID;
    return OK;
}

static Status read_tree(FILE *file, Tree *tree)
{
    Buffer buf = { 0 };
    Status status = read_line(file, &buf, 1);
    if (status == END || (status == OK &&
        (buf.bytes.len != 4 || memcmp(buf.bytes.ptr, "BST1", 4)))) status = INVALID;
    Cursor c = { &tree->root, NULL, 1 };
    while (status == OK && c.link) {
        status = read_line(file, &buf, 1);
        if (status == END) status = INVALID;
        if (status == OK && !(buf.bytes.len == 1 && buf.bytes.ptr[0] == '#')) {
            size_t count;
            Bytes word;
            status = decode_record(buf.bytes, &word, &count);
            if (status == OK) status = add_node(tree, c.link, c.parent, word, count);
        }
        if (status == OK) advance(&c);
    }
    if (status == OK) {
        if (fgetc(file) != EOF) status = INVALID;
        else if (ferror(file)) status = IO;
    }
    /* Strict in-order growth also catches duplicates and ancestor-bound violations. */
    if (status == OK) {
        const Node *previous = NULL;
        for (const Node *node = leftmost(tree->root); node; node = successor(node)) {
            if (previous && compare(previous->word, previous->length, node->word, node->length) >= 0) {
                status = INVALID;
                break;
            }
            previous = node;
        }
    }
    free(buf.bytes.ptr);
    return status;
}

static Status save(const char *path, Tree tree)
{
    FILE *file = fopen(path, "wb");
    if (!file) return IO;
    Status status = write_tree(file, tree);
    if (fclose(file) == EOF && status == OK) status = IO;
    return status;
}

static Status load(const char *path, Tree *tree)
{
    FILE *file = fopen(path, "rb");
    if (!file) return IO;
    Tree loaded = { 0 };
    Status status = read_tree(file, &loaded);
    if (fclose(file) == EOF && status == OK) status = IO;
    if (status == OK) {
        clear(tree);
        *tree = loaded;
    } else clear(&loaded);
    return status;
}

static Status print_word(const Node *node)
{
    if (putchar('"') == EOF) return IO;
    for (size_t i = 0; i < node->length; ++i) {
        unsigned char c = node->word[i];
        if ((c == '\\' || c == '"') && putchar('\\') == EOF) return IO;
        if (c >= 32 && c < 127) {
            if (putchar(c) == EOF) return IO;
        } else if (printf("\\x%02X", (unsigned int)c) < 0) return IO;
    }
    return putchar('"') == EOF ? IO : OK;
}

static Status print_row(const Node *node)
{
    if (print_word(node) != OK || printf(": %zu\n", node->count) < 0) return IO;
    return OK;
}

static Status print_top(const Tree *tree, size_t n)
{
    const Node **items = NULL;
    size_t length;
    Status status = top_words(tree, n, &items, &length);
    if (status == OK && !length && puts("No words.") == EOF) status = IO;
    for (size_t i = 0; status == OK && i < length; ++i) status = print_row(items[i]);
    free(items);
    return status;
}

static Status run_command(Tree *tree, int command, Bytes argument)
{
    size_t n;
    const Node *node;
    Status status;
    switch (command) {
        case '1':
            status = unescape(&argument);
            if (status == OK) status = frequency(tree, argument, &n);
            if (status == OK && printf("Count: %zu\n", n) < 0) status = IO;
            return status;
        case '2':
            status = positive(argument, &n);
            return status == OK ? print_top(tree, n) : status;
        case '3':
        case '4':
            status = extreme(tree, command == '4', &node);
            if (status != OK) return status;
            if (!node) return puts("No words.") == EOF ? IO : OK;
            if (fputs(command == '3' ? "Shortest: " : "Longest: ", stdout) == EOF ||
                print_word(node) != OK || putchar('\n') == EOF) return IO;
            return OK;
        case '5':
            status = depth(*tree, &n);
            if (status == OK && printf("Depth: %zu\n", n) < 0) status = IO;
            return status;
        case '6':
        case '7':
            if (!argument.len || memchr(argument.ptr, '\0', argument.len)) return INVALID;
            status = command == '6' ? save((const char *)argument.ptr, *tree)
                                    : load((const char *)argument.ptr, tree);
            if (status == OK && puts(command == '6' ? "Saved." : "Loaded.") == EOF) status = IO;
            return status;
        case '8':
            if (!tree->root) return puts("No words.") == EOF ? IO : OK;
            for (node = leftmost(tree->root); node; node = successor(node))
                if (print_row(node) != OK) return IO;
            return OK;
        default:
            return INVALID;
    }
}

static void report(Status status)
{
    const char *message;
    switch (status) {
        case INVALID: message = "Invalid data"; break;
        case IO: message = "I/O error"; break;
        case MEMORY: message = "Out of memory"; break;
        case RANGE: message = "Value out of range"; break;
        default: return;
    }
    fprintf(stderr, "%s.\n", message);
}

static Status menu(Tree *tree)
{
    Buffer buf = { 0 };
    Status status = OK;
    if (puts("1 Count | 2 Top N | 3 Shortest | 4 Longest | 5 Depth\n"
             "6 Save | 7 Load | 8 All words | 0 Quit") == EOF) return IO;
    while (status == OK) {
        if (fputs("> ", stdout) == EOF || fflush(stdout) == EOF) {
            status = IO;
            break;
        }
        status = read_line(stdin, &buf, 0);
        if (status != OK) break;
        int command = buf.bytes.len == 1 ? buf.bytes.ptr[0] : -1;
        if (command == '0') break;
        if (command == '1' || command == '2' || command == '6' || command == '7') {
            const char *prompt = command == '1' ? "Word: " : command == '2' ? "N: " : "Path: ";
            if (fputs(prompt, stdout) == EOF || fflush(stdout) == EOF) {
                status = IO;
                break;
            }
            status = read_line(stdin, &buf, 0);
            if (status != OK) break;
        }
        report(run_command(tree, command, buf.bytes));
        if (ferror(stdout)) status = IO;
    }
    free(buf.bytes.ptr);
    return status == END ? OK : status;
}

int main(int argc, char *argv[])
{
    if (argc < 2 || !argv[1][0]) {
        fputs("Usage: task <file> [separator ...]\n", stderr);
        return EXIT_FAILURE;
    }
    unsigned char table[256] = { 0 };
    Status status = separators(argc, argv, table);
    Tree tree = { 0 };
    if (status == OK) {
        FILE *file = fopen(argv[1], "rb");
        if (!file) status = IO;
        else {
            status = read_text(file, table, &tree);
            if (fclose(file) == EOF && status == OK) status = IO;
        }
    }
    if (status == OK) status = menu(&tree);
    if (fflush(stdout) == EOF && status == OK) status = IO;
    clear(&tree);
    report(status);
    return status == OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
