#include "mdview.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

static void usage(Output *out)
{
    output_string(out, "Usage: mdview [OPTIONS] [FILE|-]\n"
          "Render Markdown in the terminal; read stdin when FILE is omitted.\n\n"
          "  --width N                 Wrap to N columns (default: terminal or 80)\n"
          "  --color auto|always|never  ANSI styles (default: auto; honors NO_COLOR)\n"
          "  --plain                   Disable ANSI styles\n"
          "  -h, --help                Show this help\n"
          "  --version                 Show version\n"
          "  --                        End options\n\n"
          "Example: mdview --color always README.md | less -R\n");
}

static int parse_width(const char *value)
{
    char *end;
    long width;
    const char *p;
    if (!*value) return 0;
    for (p = value; *p; p++) if (*p < '0' || *p > '9') return 0;
    errno = 0;
    width = strtol(value, &end, 10);
    if (errno || *end || width < 1 || width > MDVIEW_MAX_WIDTH) return 0;
    return (int)width;
}

/* Quote untrusted file names instead of sending terminal controls to stderr. */
static void print_path(Output *out, const char *path)
{
    const unsigned char *p = (const unsigned char *)path;
    output_char(out, '\'');
    for (; *p; p++) {
        if (*p < 0x20 || *p == 0x7f || (*p >= 0x80 && *p <= 0x9f)) {
            static const char hex[] = "0123456789abcdef";
            output_string(out, "\\x");
            output_char(out, (uint32_t)hex[*p >> 4]);
            output_char(out, (uint32_t)hex[*p & 15]);
        } else {
            /* A file name is a byte sequence, not necessarily UTF-8. */
            char byte[2] = {(char)*p, '\0'};
            output_string(out, byte);
        }
    }
    output_char(out, '\'');
}

static char *load_input(const char *path, size_t *length)
{
    FILE *file;
    char *input;
    if (!path || strcmp(path, "-") == 0) return read_input(stdin, length);
    file = fopen(path, "rb");
    if (!file) {
        int open_error = errno;
        Output error = {stderr, 0, 0};
        output_string(&error, "mdview: cannot open ");
        print_path(&error, path);
        output_string(&error, ": ");
        output_string(&error, strerror(open_error));
        output_char(&error, '\n');
        return NULL;
    }
    input = read_input(file, length);
    if (fclose(file) == EOF) {
        if (input) mv_io_error("cannot close input", errno);
        free(input);
        return NULL;
    }
    return input;
}

static int finish_output(Output *output, int result)
{
    OutputStatus status = output_finish(output);
    if (status == OUTPUT_CLOSED) return 0;
    if (status == OUTPUT_ERROR) {
        mv_io_error("cannot write output", output->error_number);
        return 1;
    }
    return result;
}

int main(int argc, char **argv)
{
    int i, width = 0, color_mode = 0, plain = 0, options = 1, result, color;
    Output output = {stdout, 0, 0};
    RenderOptions render_options;
    const char *path = NULL;
    char *input;
    size_t length;
    (void)platform_init();
    if (atexit(platform_cleanup) != 0) {
        mv_error("cannot register terminal cleanup");
        platform_cleanup();
        return 1;
    }
    for (i = 1; i < argc; i++) {
        const char *arg = argv[i], *value = NULL;
        if (options && strcmp(arg, "--") == 0) { options = 0; continue; }
        if (options && (strcmp(arg, "--help") == 0 || strcmp(arg, "-h") == 0)) {
            usage(&output); return finish_output(&output, 0);
        }
        if (options && strcmp(arg, "--version") == 0) {
            output_string(&output, "mdview " MDVIEW_VERSION " (MD4C 0.5.2)\n");
            return finish_output(&output, 0);
        }
        if (options && strcmp(arg, "--plain") == 0) { plain = 1; continue; }
        if (options && (strcmp(arg, "--width") == 0 || strncmp(arg, "--width=", 8) == 0)) {
            value = arg[7] == '=' ? arg + 8 : ++i < argc ? argv[i] : NULL;
            width = value ? parse_width(value) : 0;
            if (!width) {
                mv_error("--width requires an integer from 1 to 10000");
                return 2;
            }
            continue;
        }
        if (options && (strcmp(arg, "--color") == 0 || strncmp(arg, "--color=", 8) == 0)) {
            value = arg[7] == '=' ? arg + 8 : ++i < argc ? argv[i] : NULL;
            if (value && strcmp(value, "auto") == 0) color_mode = 0;
            else if (value && strcmp(value, "always") == 0) color_mode = 1;
            else if (value && strcmp(value, "never") == 0) color_mode = 2;
            else {
                mv_error("--color requires auto, always, or never");
                return 2;
            }
            continue;
        }
        if (options && arg[0] == '-' && arg[1]) {
            mv_error("unknown option; see --help"); return 2;
        }
        if (path) {
            mv_error("expected a single input file"); return 2;
        }
        path = arg;
    }
    if (!width) width = platform_width();
    if (width < 1 || width > MDVIEW_MAX_WIDTH) width = 80;
    color = !plain && (color_mode == 1 || (color_mode == 0 &&
            !getenv("NO_COLOR") && platform_color()));
    input = load_input(path, &length);
    if (!input) return 1;
    render_options.output = &output;
    render_options.width = width;
    render_options.color = color;
    /* Ignore an optional UTF-8 byte order mark. */
    if (length >= 3 && memcmp(input, "\xef\xbb\xbf", 3) == 0)
        result = render_markdown(input + 3, length - 3, &render_options);
    else result = render_markdown(input, length, &render_options);
    free(input);
    return finish_output(&output, result);
}
