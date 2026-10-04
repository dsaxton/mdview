#include "mdview.h"
#include "entity.h"

#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t first, last; } Interval;
#include "widths.h"

void *mv_resize(void *ptr, size_t count, size_t size)
{
    void *result;
    if (!count || !size) {
        free(ptr);
        return NULL;
    }
    if (count > SIZE_MAX / size) {
        mv_error("input is too large");
        exit(1);
    }
    result = realloc(ptr, count * size);
    if (!result) {
        mv_error("out of memory");
        exit(1);
    }
    return result;
}

void *mv_alloc(size_t count, size_t size)
{
    void *ptr = mv_resize(NULL, count, size);
    if (count && size) memset(ptr, 0, count * size);
    return ptr;
}

static int in_intervals(uint32_t cp, const Interval *table, size_t count)
{
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (cp < table[mid].first) hi = mid;
        else if (cp > table[mid].last) lo = mid + 1;
        else return 1;
    }
    return 0;
}

int glyph_width(uint32_t cp)
{
    if (cp == '\n') return 0;
    if (in_intervals(cp, zero_width, sizeof(zero_width) / sizeof(*zero_width)))
        return 0;
    return in_intervals(cp, double_width,
                        sizeof(double_width) / sizeof(*double_width)) ? 2 : 1;
}

size_t utf8_decode(const char *s, size_t len, uint32_t *cp)
{
    const unsigned char *p = (const unsigned char *)s;
    unsigned count, i;
    uint32_t value;
    if (!len) return 0;
    if (p[0] < 0x80) { *cp = p[0]; return 1; }
    if (p[0] >= 0xc2 && p[0] <= 0xdf) { count = 2; value = p[0] & 0x1f; }
    else if (p[0] >= 0xe0 && p[0] <= 0xef) { count = 3; value = p[0] & 0x0f; }
    else if (p[0] >= 0xf0 && p[0] <= 0xf4) { count = 4; value = p[0] & 7; }
    else { *cp = 0xfffd; return 1; }
    if (len < count) { *cp = 0xfffd; return 1; }
    for (i = 1; i < count; i++) {
        if ((p[i] & 0xc0) != 0x80) { *cp = 0xfffd; return 1; }
        value = (value << 6) | (p[i] & 0x3f);
    }
    if ((count == 2 && value < 0x80) || (count == 3 && value < 0x800) ||
        (count == 4 && value < 0x10000) || value > 0x10ffff ||
        (value >= 0xd800 && value <= 0xdfff)) {
        *cp = 0xfffd;
        return 1;
    }
    *cp = value;
    return count;
}

static uint32_t safe_codepoint(uint32_t cp)
{
    /* Never forward document-supplied terminal controls or bidi overrides. */
    if (cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff) ||
        cp < 0x20 || (cp >= 0x7f && cp <= 0x9f) ||
        (cp >= 0x202a && cp <= 0x202e) ||
        (cp >= 0x2066 && cp <= 0x2069)) return 0xfffd;
    return cp;
}

void text_push(Text *text, Glyph glyph)
{
    if (text->len == text->cap) {
        size_t cap = text->cap ? text->cap * 2 : 64;
        if (cap < text->cap) {
            mv_error("input is too large");
            exit(1);
        }
        text->data = mv_resize(text->data, cap, sizeof(*text->data));
        text->cap = cap;
    }
    text->data[text->len++] = glyph;
}

void text_append(Text *text, const char *bytes, size_t len, TextFormat format)
{
    size_t pos = 0;
    unsigned style = format.style;
    TextMode mode = format.mode;
    while (pos < len) {
        uint32_t cp;
        pos += utf8_decode(bytes + pos, len - pos, &cp);
        if (cp == '\n' && mode == TEXT_BLOCK_CODE) text_push(text, (Glyph){cp, style});
        else if (cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r') {
            if (mode == TEXT_BLOCK_CODE && cp == '\t') text_push(text, (Glyph){'\t', style});
            else if (mode != TEXT_PROSE && cp == '\r') text_push(text, (Glyph){0xfffd, style});
            else if (mode != TEXT_PROSE || !text->len ||
                     text->data[text->len - 1].cp != ' ')
                text_push(text, (Glyph){' ', style});
        } else text_push(text, (Glyph){safe_codepoint(cp), style});
    }
}

void text_entity(Text *text, const char *bytes, size_t len, unsigned style)
{
    if (len > 3 && bytes[0] == '&' && bytes[1] == '#') {
        size_t i = 2;
        uint32_t cp = 0;
        unsigned base = 10;
        if (bytes[i] == 'x' || bytes[i] == 'X') { base = 16; i++; }
        for (; i < len && bytes[i] != ';'; i++) {
            unsigned char ch = (unsigned char)bytes[i];
            unsigned digit = ch >= '0' && ch <= '9' ? (unsigned)(ch - '0') :
                ch >= 'a' && ch <= 'f' ? (unsigned)(ch - 'a' + 10) :
                ch >= 'A' && ch <= 'F' ? (unsigned)(ch - 'A' + 10) : base;
            if (digit >= base || cp > (0x10ffff - digit) / base) {
                cp = 0xfffd;
                break;
            }
            cp = cp * base + digit;
        }
        if (cp == '\t' || cp == '\n' || cp == '\r') text_push(text, (Glyph){' ', style});
        else text_push(text, (Glyph){safe_codepoint(cp), style});
    } else {
        const ENTITY *entity = entity_lookup(bytes, len);
        if (!entity) text_append(text, bytes, len, (TextFormat){style, TEXT_PROSE});
        else {
            unsigned i;
            for (i = 0; i < 2 && entity->codepoints[i]; i++) {
                uint32_t cp = entity->codepoints[i];
                if (cp == '\t' || cp == '\n') cp = ' ';
                text_push(text, (Glyph){safe_codepoint(cp), style});
            }
        }
    }
}

void text_free(Text *text)
{
    free(text->data);
    memset(text, 0, sizeof(*text));
}
