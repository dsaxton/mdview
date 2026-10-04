#ifndef MDVIEW_H
#define MDVIEW_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define MDVIEW_VERSION "0.1.0"
#define MDVIEW_MAX_WIDTH 10000

enum {
    STYLE_BOLD = 1, STYLE_ITALIC = 2, STYLE_CODE = 4,
    STYLE_LINK = 8, STYLE_DIM = 16, STYLE_STRIKE = 32
};

typedef struct {
    uint32_t cp;
    unsigned style;
} Glyph;

typedef struct {
    Glyph *data;
    size_t len, cap;
} Text;

typedef enum { TEXT_PROSE, TEXT_BLOCK_CODE, TEXT_INLINE_CODE } TextMode;
typedef struct { unsigned style; TextMode mode; } TextFormat;

typedef struct {
    FILE *stream;
    int failed, error_number;
} Output;

typedef enum { OUTPUT_OK, OUTPUT_CLOSED, OUTPUT_ERROR } OutputStatus;
typedef struct { Output *output; int width, color; } RenderOptions;

void output_string(Output *output, const char *text);
void output_char(Output *output, uint32_t cp);
OutputStatus output_finish(Output *output);
void mv_error(const char *message);
void mv_io_error(const char *message, int error_number);
char *read_input(FILE *file, size_t *length);

void *mv_alloc(size_t count, size_t size);
void *mv_resize(void *ptr, size_t count, size_t size);
void text_push(Text *text, Glyph glyph);
void text_append(Text *text, const char *bytes, size_t len, TextFormat format);
void text_entity(Text *text, const char *bytes, size_t len, unsigned style);
void text_free(Text *text);
int glyph_width(uint32_t cp);
size_t utf8_decode(const char *s, size_t len, uint32_t *cp);

/* OS facilities are optional: -DMDVIEW_PORTABLE uses only standard C99. */
int platform_init(void);
int platform_width(void);
int platform_color(void);
void platform_cleanup(void);

int render_markdown(const char *input, size_t length, const RenderOptions *options);

#endif
