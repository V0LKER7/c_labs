#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef long long Coeff;
typedef struct Term {
    int degree;
    Coeff coeff;
    struct Term *next;
} Term;

typedef enum { OK, END, SYNTAX, RANGE, ZERO_DIVISOR, NO_MEMORY, IO } Status;
typedef enum { ADD, SUB, MULT, DIV, MOD, EVAL, DIFF, CMPS } Op;

/* NULL is zero. Lists have nonzero coefficients and decreasing degrees. */
static void clear(Term **p)
{
    while (*p) {
        Term *old = *p;
        *p = old->next;
        free(old);
    }
}

static Status sum(Coeff a, Coeff b, int subtract, Coeff *out)
{
    if (subtract) {
        if ((b > 0 && a < LLONG_MIN + b) || (b < 0 && a > LLONG_MAX + b))
            return RANGE;
        *out = a - b;
    } else {
        if ((b > 0 && a > LLONG_MAX - b) || (b < 0 && a < LLONG_MIN - b))
            return RANGE;
        *out = a + b;
    }
    return OK;
}

static Status product(Coeff a, Coeff b, Coeff *out)
{
    if (a > 0 ? (b > LLONG_MAX / a || b < LLONG_MIN / a)
              : (a < 0 && ((b > 0 && a < LLONG_MIN / b) ||
                           (b < 0 && a < LLONG_MAX / b))))
        return RANGE;
    *out = a * b;
    return OK;
}

static Status insert(Term **slot, int degree, Coeff coeff)
{
    Term *t = malloc(sizeof *t);
    if (!t)
        return NO_MEMORY;
    *t = (Term){degree, coeff, *slot};
    *slot = t;
    return OK;
}

static Status append(Term ***tail, int degree, Coeff coeff)
{
    if (!coeff)
        return OK;
    Status s = insert(*tail, degree, coeff);
    if (s == OK)
        *tail = &(**tail)->next;
    return s;
}

static Status accumulate(Term **p, int degree, Coeff coeff, int subtract)
{
    if (!coeff)
        return OK;
    while (*p && (*p)->degree > degree)
        p = &(*p)->next;
    if (*p && (*p)->degree == degree) {
        Status s = sum((*p)->coeff, coeff, subtract, &(*p)->coeff);
        if (s == OK && !(*p)->coeff) {
            Term *old = *p;
            *p = old->next;
            free(old);
        }
        return s;
    }
    Coeff c;
    Status s = sum(0, coeff, subtract, &c);
    return s == OK ? insert(p, degree, c) : s;
}

/* List-producing routines take an empty output owned by the caller. */
static Status combine(const Term *a, const Term *b, int subtract, Term **out)
{
    Term **tail = out;
    Status s = OK;
    while ((a || b) && s == OK) {
        if (!b || (a && a->degree > b->degree)) {
            s = append(&tail, a->degree, a->coeff);
            a = a->next;
        } else {
            Coeff left = 0, c;
            if (a && a->degree == b->degree) {
                left = a->coeff;
                a = a->next;
            }
            s = sum(left, b->coeff, subtract, &c);
            if (s == OK)
                s = append(&tail, b->degree, c);
            b = b->next;
        }
    }
    return s;
}

static Status multiply(const Term *a, const Term *b, Term **out)
{
    Status s = OK;
    for (; a && s == OK; a = a->next) {
        for (const Term *t = b; t && s == OK; t = t->next) {
            Coeff c;
            if (a->degree > INT_MAX - t->degree)
                return RANGE;
            s = product(a->coeff, t->coeff, &c);
            if (s == OK)
                s = accumulate(out, a->degree + t->degree, c, 0);
        }
    }
    return s;
}

static Status divide(const Term *a, const Term *b, int remainder, Term **out)
{
    if (!b)
        return ZERO_DIVISOR;
    Term *r = NULL, *q = NULL;
    Term **tail = &q;
    Status s = combine(a, NULL, 0, &r);
    while (s == OK && r && r->degree >= b->degree) {
        int shift = r->degree - b->degree;
        if (r->coeff == LLONG_MIN && b->coeff == -1 && LLONG_MIN < -LLONG_MAX) {
            s = RANGE;
            break;
        }
        Coeff c = r->coeff / b->coeff;
        if (!c)
            break;
        s = append(&tail, shift, c);
        if (s != OK)
            break;
        r->coeff %= b->coeff;
        int same_degree = r->coeff != 0;
        if (!same_degree) {
            Term *old = r;
            r = r->next;
            free(old);
        }
        for (const Term *t = b->next; t && s == OK; t = t->next) {
            Coeff change;
            s = product(c, t->coeff, &change);
            if (s == OK)
                s = accumulate(&r, t->degree + shift, change, 1);
        }
        /* If the degree didn't drop, the next leading quotient would be zero. */
        if (same_degree)
            break;
    }
    if (s == OK) {
        *out = remainder ? r : q;
        if (remainder)
            r = NULL;
        else
            q = NULL;
    }
    clear(&r);
    clear(&q);
    return s;
}

static Status differentiate(const Term *p, Term **out)
{
    Term **tail = out;
    Status s = OK;
    for (; p && p->degree && s == OK; p = p->next) {
        Coeff c;
        s = product(p->coeff, p->degree, &c);
        if (s == OK)
            s = append(&tail, p->degree - 1, c);
    }
    return s;
}

static Status scale_value(Coeff *value, Coeff x, int power)
{
    Status s = OK;
    for (; *value && power && s == OK; power /= 2) {
        if (power % 2)
            s = product(*value, x, value);
        if (s == OK && power > 1)
            s = product(x, x, &x);
    }
    return s;
}

static Status evaluate(const Term *p, Coeff x, Coeff *out)
{
    Coeff value = 0;
    int degree = p ? p->degree : 0;
    Status s = OK;
    for (; p && s == OK; p = p->next) {
        s = scale_value(&value, x, degree - p->degree);
        if (s == OK)
            s = sum(value, p->coeff, 0, &value);
        degree = p->degree;
    }
    if (s == OK)
        s = scale_value(&value, x, degree);
    if (s == OK)
        *out = value;
    return s;
}

static Status replace_product(Term **p, const Term *factor)
{
    Term *next = NULL;
    Status s = multiply(*p, factor, &next);
    clear(p);
    *p = next;
    return s;
}

static Status scale_poly(Term **p, const Term *base, int power)
{
    Term *square = NULL;
    const Term *factor = base;
    Status s = OK;
    for (; *p && power && s == OK; power /= 2) {
        if (power % 2)
            s = replace_product(p, factor);
        if (s == OK && *p && power > 1) {
            Term *next = NULL;
            s = multiply(factor, factor, &next);
            clear(&square);
            factor = square = next;
        }
    }
    clear(&square);
    return s;
}

static Status compose(const Term *p, const Term *inner, Term **out)
{
    int degree = p ? p->degree : 0;
    Status s = OK;
    for (; p && s == OK; p = p->next) {
        s = scale_poly(out, inner, degree - p->degree);
        if (s == OK)
            s = accumulate(out, 0, p->coeff, 0);
        degree = p->degree;
    }
    return s == OK ? scale_poly(out, inner, degree) : s;
}

static void spaces(const char **p)
{
    while (isspace((unsigned char)**p))
        ++*p;
}

static int take(const char **p, char c)
{
    spaces(p);
    if (**p != c)
        return 0;
    ++*p;
    return 1;
}

static Status digits(const char **p, unsigned long long limit,
                     unsigned long long *out)
{
    unsigned long long n = 0;
    if (!isdigit((unsigned char)**p))
        return SYNTAX;
    do {
        unsigned d = (unsigned)(*(*p)++ - '0');
        if (n > limit / 10 || (n == limit / 10 && d > limit % 10))
            return RANGE;
        n = n * 10 + d;
    } while (isdigit((unsigned char)**p));
    *out = n;
    return OK;
}

static Status coefficient(const char **p, int neg, Coeff *out)
{
    unsigned long long magnitude;
    unsigned long long min_magnitude = (unsigned long long)(-(LLONG_MIN + 1)) + 1;
    Status s = digits(p, neg ? min_magnitude : LLONG_MAX, &magnitude);
    if (s == OK)
        *out = neg ? (magnitude == min_magnitude ? LLONG_MIN : -(Coeff)magnitude)
                   : (Coeff)magnitude;
    return s;
}

static Status polynomial(const char **p, Term **out)
{
    int neg = take(p, '-');
    if (!neg)
        take(p, '+');
    for (;;) {
        spaces(p);
        int has_coeff = isdigit((unsigned char)**p);
        Coeff c = neg ? -1 : 1;
        Status s = has_coeff ? coefficient(p, neg, &c) : OK;
        if (s != OK)
            return s;
        int degree = 0;
        if (take(p, 'x')) {
            degree = 1;
            if (take(p, '^')) {
                unsigned long long d;
                spaces(p);
                s = digits(p, INT_MAX, &d);
                if (s != OK)
                    return s;
                degree = (int)d;
            }
        } else if (!has_coeff) {
            return SYNTAX;
        }
        s = accumulate(out, degree, c, 0);
        if (s != OK)
            return s;
        neg = take(p, '-');
        if (!neg && !take(p, '+'))
            return OK;
    }
}

static Status operation(const char **p, Op *out)
{
    const char *const names[] = {"Add", "Sub", "Mult", "Div", "Mod", "Eval", "Diff", "Cmps"};
    spaces(p);
    const char *start = *p;
    while (isalpha((unsigned char)**p))
        ++*p;
    for (size_t i = 0; i < sizeof names / sizeof *names; ++i) {
        size_t size = (size_t)(*p - start);
        if (size == strlen(names[i]) && strncmp(start, names[i], size) == 0) {
            *out = (Op)i;
            return take(p, '(') ? OK : SYNTAX;
        }
    }
    return SYNTAX;
}

static Status calculate_binary(Op op, const Term *a, const Term *b, Term **result)
{
    switch (op) {
    case ADD: return combine(a, b, 0, result);
    case SUB: return combine(a, b, 1, result);
    case MULT: return multiply(a, b, result);
    case DIV: return divide(a, b, 0, result);
    case MOD: return divide(a, b, 1, result);
    case CMPS: return compose(a, b, result);
    default: return SYNTAX;
    }
}

static Status end_arguments(const char **p)
{
    if (!take(p, ')')) return SYNTAX;
    spaces(p);
    return **p ? SYNTAX : OK;
}

static Status eval_arguments(const char *p, const Term *acc, Coeff *value)
{
    Term *poly = NULL;
    const Term *operand = acc;
    Coeff point;
    Status s = OK;
    /* A polynomial contains no parentheses or commas. */
    const char *separator = strpbrk(p, ",)");
    if (separator && *separator == ',') {
        s = polynomial(&p, &poly);
        if (s == OK && !take(&p, ',')) s = SYNTAX;
        operand = poly;
    }
    if (s == OK) {
        int neg = take(&p, '-');
        if (!neg)
            take(&p, '+');
        spaces(&p);
        s = coefficient(&p, neg, &point);
    }
    if (s == OK) s = end_arguments(&p);
    if (s == OK) s = evaluate(operand, point, value);
    clear(&poly);
    return s;
}

static Status diff_arguments(const char *p, const Term *acc, Term **result)
{
    Term *poly = NULL;
    spaces(&p);
    int implicit = *p == ')';
    Status s = implicit ? OK : polynomial(&p, &poly);
    if (s == OK) s = end_arguments(&p);
    if (s == OK) s = differentiate(implicit ? acc : poly, result);
    clear(&poly);
    return s;
}

static Status binary_arguments(const char *p, Op op, const Term *acc, Term **result)
{
    Term *first = NULL, *second = NULL;
    Status s = polynomial(&p, &first);
    int explicit = s == OK && take(&p, ',');
    if (explicit) s = polynomial(&p, &second);
    if (s == OK) s = end_arguments(&p);
    if (s == OK)
        s = calculate_binary(op, explicit ? first : acc, explicit ? second : first, result);
    clear(&second);
    clear(&first);
    return s;
}

static Status execute(const char *p, Term **acc, int *is_eval, Coeff *value)
{
    Op op;
    Status s = operation(&p, &op);
    if (s != OK) return s;
    *is_eval = op == EVAL;
    if (*is_eval) return eval_arguments(p, *acc, value);

    Term *result = NULL;
    s = op == DIFF ? diff_arguments(p, *acc, &result)
                   : binary_arguments(p, op, *acc, &result);
    if (s == OK) {
        clear(acc);
        *acc = result;
    } else {
        clear(&result);
    }
    return s;
}

static Status buffer_char(char **buf, size_t *cap, size_t *len, int c)
{
    if (*len == *cap) {
        if (*cap > (size_t)-1 / 2)
            return RANGE;
        size_t size = *cap ? *cap * 2 : 128;
        char *next = realloc(*buf, size);
        if (!next)
            return NO_MEMORY;
        *buf = next;
        *cap = size;
    }
    (*buf)[(*len)++] = (char)c;
    return OK;
}

static Status read_command(FILE *file, char **buf, size_t *cap)
{
    size_t len = 0;
    int c, line = 0, block = 0;
    while ((c = fgetc(file)) != EOF) {
        if (line) {
            if (c == '\n')
                line = 0;
            continue;
        }
        if (block) {
            if (c == '[')
                return SYNTAX;
            if (c == ']')
                block = 0;
            continue;
        }
        if (c == ';')
            return buffer_char(buf, cap, &len, '\0');
        if (c == '\0' || c == ']')
            return SYNTAX;
        line = c == '%';
        block = c == '[';
        if (line || block || isspace((unsigned char)c)) {
            if (!len || (*buf)[len - 1] == ' ')
                continue;
            c = ' ';
        }
        Status s = buffer_char(buf, cap, &len, c);
        if (s != OK)
            return s;
    }
    return ferror(file) ? IO : (block || len ? SYNTAX : END);
}

static unsigned long long absolute(Coeff c)
{
    return c < 0 ? 0ULL - (unsigned long long)c : (unsigned long long)c;
}

static Status print_poly(const Term *p)
{
    if (!p)
        return puts("0") == EOF ? IO : OK;
    int first = 1;
    for (; p; p = p->next) {
        if (p->coeff < 0 || !first)
            if (putchar(p->coeff < 0 ? '-' : '+') == EOF)
                return IO;
        unsigned long long n = absolute(p->coeff);
        if ((!p->degree || n != 1) && printf("%llu", n) < 0)
            return IO;
        if (p->degree && putchar('x') == EOF)
            return IO;
        if (p->degree > 1 && printf("^%d", p->degree) < 0)
            return IO;
        first = 0;
    }
    return putchar('\n') == EOF ? IO : OK;
}

static Status run(FILE *file)
{
    Term *acc = NULL;
    char *buf = NULL;
    size_t cap = 0;
    Status s;
    while ((s = read_command(file, &buf, &cap)) == OK) {
        Coeff value;
        int is_eval;
        s = execute(buf, &acc, &is_eval, &value);
        if (s == OK)
            s = is_eval ? (printf("%lld\n", value) < 0 ? IO : OK) : print_poly(acc);
        if (s != OK)
            break;
    }
    free(buf);
    clear(&acc);
    return s == END ? OK : s;
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <commands.txt>\n", argv[0]);
        return EXIT_FAILURE;
    }
    FILE *file = fopen(argv[1], "r");
    if (!file) {
        fprintf(stderr, "Cannot open '%s'\n", argv[1]);
        return EXIT_FAILURE;
    }
    Status s = run(file);
    if (fclose(file) == EOF && s == OK)
        s = IO;
    if (fflush(stdout) == EOF && s == OK)
        s = IO;
    if (s != OK) {
        const char *const errors[] = {"", "", "syntax error", "integer overflow",
                                     "division by zero", "out of memory", "I/O error"};
        fprintf(stderr, "%s: %s\n", argv[1], errors[s]);
    }
    return s == OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
