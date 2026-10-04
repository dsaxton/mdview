/* Linux/glibc regression fixture; not required for a portable source build. */
#include "mdview.h"

#include <errno.h>
#include <stdlib.h>

static ssize_t failing_read(void *cookie, char *buffer, size_t size)
{
    unsigned *calls = cookie;
    (*calls)++;
    if (*calls == 1 && size) {
        buffer[0] = 'x';
        return 1;
    }
    errno = EIO;
    return -1;
}

int main(void)
{
    unsigned calls = 0;
    size_t length = 0;
    cookie_io_functions_t functions = {0};
    FILE *file;
    char *input;
    int result;
    functions.read = failing_read;
    file = fopencookie(&calls, "r", functions);
    if (!file) return 1;
    /* fread returns one byte and sets ferror after the second callback.
     * A third callback means the CLI retried an already-failed read. */
    input = read_input(file, &length);
    result = input != NULL || calls != 2;
    free(input);
    if (fclose(file) == EOF) return 1;
    return result;
}
