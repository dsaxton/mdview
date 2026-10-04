#include "mdview.h"

#include <errno.h>
#include <string.h>

static void record_error(Output *output)
{
    if (!output->failed) {
        output->failed = 1;
        output->error_number = errno;
    }
}

void output_string(Output *output, const char *text)
{
    if (output->failed) return;
    errno = 0;
    if (fputs(text, output->stream) == EOF) record_error(output);
}

void output_char(Output *output, uint32_t cp)
{
    unsigned char bytes[4];
    size_t count;
    if (output->failed) return;
    if (cp < 0x80) { bytes[0] = (unsigned char)cp; count = 1; }
    else if (cp < 0x800) {
        bytes[0] = (unsigned char)(0xc0 | (cp >> 6));
        bytes[1] = (unsigned char)(0x80 | (cp & 63)); count = 2;
    } else if (cp < 0x10000) {
        bytes[0] = (unsigned char)(0xe0 | (cp >> 12));
        bytes[1] = (unsigned char)(0x80 | ((cp >> 6) & 63));
        bytes[2] = (unsigned char)(0x80 | (cp & 63)); count = 3;
    } else {
        bytes[0] = (unsigned char)(0xf0 | (cp >> 18));
        bytes[1] = (unsigned char)(0x80 | ((cp >> 12) & 63));
        bytes[2] = (unsigned char)(0x80 | ((cp >> 6) & 63));
        bytes[3] = (unsigned char)(0x80 | (cp & 63)); count = 4;
    }
    errno = 0;
    if (fwrite(bytes, 1, count, output->stream) != count) record_error(output);
}

OutputStatus output_finish(Output *output)
{
    errno = 0;
    if (fflush(output->stream) == EOF || ferror(output->stream)) record_error(output);
    if (!output->failed) return OUTPUT_OK;
#ifdef EPIPE
    if (output->error_number == EPIPE) return OUTPUT_CLOSED;
#endif
    return OUTPUT_ERROR;
}

/* Diagnostics are best effort: a failed stderr cannot report its own error. */
void mv_error(const char *message)
{
    Output error = {stderr, 0, 0};
    output_string(&error, "mdview: ");
    output_string(&error, message);
    output_char(&error, '\n');
}

void mv_io_error(const char *message, int error_number)
{
    Output error = {stderr, 0, 0};
    output_string(&error, "mdview: ");
    output_string(&error, message);
    output_string(&error, ": ");
    output_string(&error, error_number ? strerror(error_number) : "I/O error");
    output_char(&error, '\n');
}
