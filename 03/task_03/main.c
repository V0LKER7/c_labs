#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

/* Leaves use their byte value as index; internal nodes start at SYMBOLS. */
enum { SYMBOLS = 256, NODES = 2 * SYMBOLS - 1 };
typedef enum { OK, INVALID, OVERFLOW, IO_ERROR } Status;

typedef struct {
    uintmax_t counts[SYMBOLS], total;
} Frequencies;

typedef struct {
    uintmax_t weight;
    unsigned left, right;
} Node;

typedef struct {
    unsigned items[SYMBOLS], size;
} Heap;

typedef struct {
    char text[SYMBOLS];
    unsigned length;
} Code;

typedef struct {
    uintmax_t bits, bytes;
    long double savings;
} Estimate;

static Status read_frequencies(FILE *in, Frequencies *out)
{
    if (!in || !out || CHAR_BIT != 8)
        return INVALID;
    memset(out, 0, sizeof(*out));
    unsigned char buffer[4096];
    size_t count;
    while ((count = fread(buffer, 1, sizeof(buffer), in)) != 0) {
        if (count > UINTMAX_MAX - out->total)
            return OVERFLOW;
        out->total += count;
        for (size_t i = 0; i < count; ++i)
            ++out->counts[buffer[i]];
    }
    return ferror(in) ? IO_ERROR : OK;
}

/* The builder never inserts more than SYMBOLS entries. */
static void push(Heap *heap, const Node *nodes, unsigned node)
{
    unsigned pos = heap->size++;
    while (pos) {
        unsigned parent = (pos - 1) / 2;
        if (nodes[heap->items[parent]].weight <= nodes[node].weight)
            break;
        heap->items[pos] = heap->items[parent];
        pos = parent;
    }
    heap->items[pos] = node;
}

/* Called only on a nonempty heap. */
static void pop(Heap *heap, const Node *nodes, unsigned *out)
{
    *out = heap->items[0];
    unsigned last = heap->items[--heap->size];
    unsigned pos = 0;
    while (pos < heap->size / 2) {
        unsigned child = 2 * pos + 1;
        if (child + 1 < heap->size &&
            nodes[heap->items[child + 1]].weight < nodes[heap->items[child]].weight)
            ++child;
        if (nodes[last].weight <= nodes[heap->items[child]].weight)
            break;
        heap->items[pos] = heap->items[child];
        pos = child;
    }
    heap->items[pos] = last;
}

static void visit(const Node *nodes, unsigned node, char *path,
                  unsigned depth, Code *codes)
{
    if (node < SYMBOLS) {
        if (!depth)
            path[depth++] = '0';
        path[depth] = '\0';
        memcpy(codes[node].text, path, depth + 1);
        codes[node].length = depth;
    } else {
        path[depth] = '0';
        visit(nodes, nodes[node].left, path, depth + 1, codes);
        path[depth] = '1';
        visit(nodes, nodes[node].right, path, depth + 1, codes);
    }
}

static Status make_codes(const Frequencies *freq, Code *codes)
{
    if (!freq || !codes)
        return INVALID;
    Node nodes[NODES];
    Heap heap = {{0}, 0};
    unsigned next = SYMBOLS;
    for (unsigned i = 0; i < SYMBOLS; ++i) {
        if (freq->counts[i]) {
            nodes[i].weight = freq->counts[i];
            push(&heap, nodes, i);
        }
    }
    if (!heap.size)
        return OK;
    while (heap.size > 1) {
        unsigned left, right;
        pop(&heap, nodes, &left);
        pop(&heap, nodes, &right);
        if (nodes[left].weight > UINTMAX_MAX - nodes[right].weight)
            return OVERFLOW;
        nodes[next] = (Node){nodes[left].weight + nodes[right].weight, left, right};
        push(&heap, nodes, next++);
    }
    char path[SYMBOLS];
    visit(nodes, heap.items[0], path, 0, codes);
    return OK;
}

static Status estimate(const Frequencies *freq, const Code *codes, Estimate *out)
{
    if (!freq || !codes || !out)
        return INVALID;
    uintmax_t bits = 0;
    for (unsigned i = 0; i < SYMBOLS; ++i) {
        if (freq->counts[i]) {
            unsigned length = codes[i].length;
            if (!length || length >= SYMBOLS)
                return INVALID;
            if (freq->counts[i] > (UINTMAX_MAX - bits) / length)
                return OVERFLOW;
            bits += freq->counts[i] * length;
        }
    }
    out->bits = bits;
    out->bytes = bits / 8 + (bits % 8 != 0);
    out->savings = freq->total ?
        100.0L * (1.0L - (long double)out->bytes / freq->total) : 0.0L;
    return OK;
}

static Status print_report(FILE *out, const Frequencies *freq,
                           const Code *codes, const Estimate *size)
{
    if (!out || !freq || !codes || !size)
        return INVALID;
    for (unsigned i = 0; i < SYMBOLS; ++i) {
        if (freq->counts[i] &&
            fprintf(out, "%u %" PRIuMAX " %s\n", i, freq->counts[i], codes[i].text) < 0)
            return IO_ERROR;
    }
    if (fprintf(out, "Original bytes: %" PRIuMAX "\nEncoded bits: %" PRIuMAX
                     "\nEncoded bytes: %" PRIuMAX "\nSavings: %.2Lf%%\n",
                freq->total, size->bits, size->bytes, size->savings) < 0 ||
        fflush(out) == EOF)
        return IO_ERROR;
    return OK;
}

int main(int argc, char *argv[])
{
    if (argc != 2 || !*argv[1]) {
        fputs("Usage: task <input-file>\n", stderr);
        return 1;
    }
    FILE *in = fopen(argv[1], "rb");
    if (!in) {
        fputs("Cannot open input file.\n", stderr);
        return 1;
    }

    Frequencies freq;
    Code codes[SYMBOLS];
    Estimate size;
    Status status = read_frequencies(in, &freq);
    if (fclose(in) == EOF && status == OK)
        status = IO_ERROR;
    if (status == OK)
        status = make_codes(&freq, codes);
    if (status == OK)
        status = estimate(&freq, codes, &size);
    if (status == OK)
        status = print_report(stdout, &freq, codes, &size);

    if (status != OK) {
        fputs(status == OVERFLOW ? "File size or encoded size out of range.\n" :
              status == IO_ERROR ? "Input/output error.\n" :
              "Invalid Huffman data or unsupported byte width.\n", stderr);
        return 1;
    }
    return 0;
}
