#include "mdview.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>

char *read_input(FILE *file, size_t *length)
{
    size_t cap = 8192, len = 0;
    char *input = mv_alloc(cap, 1);
    for (;;) {
        size_t got;
        if (cap - len < 4096) {
            size_t next = cap > (size_t)UINT_MAX / 2 ? (size_t)UINT_MAX : cap * 2;
            if (next <= cap) {
                mv_error("input exceeds the parser's size limit");
                free(input);
                return NULL;
            }
            input = mv_resize(input, next, 1);
            cap = next;
        }
        got = fread(input + len, 1, cap - len, file);
        len += got;
        /* A partial read can set the error or EOF flag while returning bytes. */
        if (ferror(file)) {
            mv_io_error("cannot read input", errno);
            free(input);
            return NULL;
        }
        if (feof(file) || !got) break;
    }
    *length = len;
    return input;
}
