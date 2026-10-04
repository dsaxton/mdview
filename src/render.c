#include "mdview.h"
#include "md4c.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    size_t start, end;
    int width;
} Line;

typedef struct { Line *data; size_t len, cap; } Lines;
typedef struct { Text text; MD_ALIGN align; } Cell;
typedef struct {
    Cell *cells;
    size_t cols, rows, cap, column;
    int active, in_cell;
} Table;

typedef struct {
    MD_BLOCKTYPE type;
    unsigned number;
    int tight, pending;
    char marker[40];
} Frame;

typedef struct { unsigned saved_style; size_t start; } Span;
typedef struct {
    Output *output;
    int width, color, has_output, last_blank;
    unsigned style, output_style;
    unsigned heading_level;
    MD_BLOCKTYPE leaf;
    Text paragraph;
    Frame *frames;
    size_t frame_count, frame_cap;
    Span *spans;
    size_t span_count, span_cap;
    Table table;
} Renderer;

/* Layout works on codepoints and styles, never on ANSI-escaped bytes. */
static void add_line(Lines *lines, size_t start, size_t end, int width)
{
    if (lines->len == lines->cap) {
        lines->cap = lines->cap ? lines->cap * 2 : 8;
        lines->data = mv_resize(lines->data, lines->cap, sizeof(*lines->data));
    }
    lines->data[lines->len].start = start;
    lines->data[lines->len].end = end;
    lines->data[lines->len++].width = width;
}

static int range_width(const Text *text, size_t start, size_t end)
{
    int width = 0;
    size_t i;
    for (i = start; i < end; i++) {
        width += glyph_width(text->data[i].cp);
        if (width > MDVIEW_MAX_WIDTH) return MDVIEW_MAX_WIDTH;
    }
    return width;
}

static Lines wrap_text(const Text *text, int limit)
{
    Lines lines = {0};
    size_t pos = 0;
    if (limit < 1) limit = 1;
    while (pos < text->len) {
        size_t end, next, i, last_space = SIZE_MAX;
        int width = 0;
        while (pos < text->len && text->data[pos].cp == ' ') pos++;
        if (pos == text->len) break;
        i = pos;
        while (i < text->len && text->data[i].cp != '\n') {
            int w = glyph_width(text->data[i].cp);
            if (text->data[i].cp == ' ') last_space = i;
            if (width + w > limit && i > pos) break;
            width += w;
            i++;
        }
        end = i;
        next = i;
        if (i < text->len && text->data[i].cp == '\n') next++;
        else if (i < text->len && last_space != SIZE_MAX && last_space > pos) {
            end = last_space;
            next = last_space + 1;
        }
        while (end > pos && text->data[end - 1].cp == ' ') end--;
        add_line(&lines, pos, end, range_width(text, pos, end));
        pos = next;
    }
    if (!lines.len) add_line(&lines, 0, 0, 0);
    return lines;
}

static void set_style(Renderer *r, unsigned style)
{
    if (!r->color || style == r->output_style) return;
    output_string(r->output, "\033[0m");
    if (style & STYLE_BOLD) output_string(r->output, "\033[1m");
    if (style & STYLE_ITALIC) output_string(r->output, "\033[3m");
    if (style & STYLE_CODE) output_string(r->output, "\033[36m");
    if (style & STYLE_LINK) output_string(r->output, "\033[4m");
    if (style & STYLE_DIM) output_string(r->output, "\033[2m");
    if (style & STYLE_STRIKE) output_string(r->output, "\033[9m");
    r->output_style = style;
}

static void output_ascii(Renderer *r, const char *text, unsigned style)
{
    set_style(r, style);
    output_string(r->output, text);
}

static void spaces(Renderer *r, int count)
{
    set_style(r, 0);
    while (count-- > 0) output_char(r->output, ' ');
}

/* Bound indentation so deeply nested input still leaves room for text. */
static int prefix(Renderer *r, int emit, int consume)
{
    size_t i;
    int width = 0, max = r->width > 2 ? r->width - 2 : 0;
    for (i = 0; i < r->frame_count; i++) {
        Frame *frame = &r->frames[i];
        const char *s = NULL;
        size_t j, len = 0;
        if (frame->type == MD_BLOCK_QUOTE) { s = "> "; len = 2; }
        else if (frame->type == MD_BLOCK_UL || frame->type == MD_BLOCK_OL) len = 2;
        else if (frame->type == MD_BLOCK_LI) {
            len = strlen(frame->marker);
            if (frame->pending && consume) s = frame->marker;
        }
        for (j = 0; j < len && width < max;) {
            uint32_t cp;
            size_t size;
            int columns;
            /* Non-pending items occupy the display width of their marker. */
            if (s || frame->type == MD_BLOCK_LI)
                size = utf8_decode(s ? s + j : frame->marker + j, len - j, &cp);
            else { cp = ' '; size = 1; }
            columns = glyph_width(cp);
            if (width + columns > max) break;
            if (emit) {
                set_style(r, STYLE_DIM);
                if (s) output_char(r->output, cp);
                else {
                    int k;
                    for (k = 0; k < columns; k++) output_char(r->output, ' ');
                }
            }
            j += size;
            width += columns;
        }
        if (emit && consume && frame->type == MD_BLOCK_LI) frame->pending = 0;
    }
    return width;
}

static void end_line(Renderer *r, int blank)
{
    set_style(r, 0);
    output_char(r->output, '\n');
    r->has_output = 1;
    r->last_blank = blank;
}

static void gap(Renderer *r)
{
    if (r->has_output && !r->last_blank) {
        (void)prefix(r, 1, 0);
        end_line(r, 1);
    }
}

static void output_range(Renderer *r, const Text *text, size_t start, size_t end)
{
    size_t i;
    if (!text->len) return;
    assert(text->data != NULL);
    assert(start <= end && end <= text->len);
    for (i = start; i < end; i++) {
        set_style(r, text->data[i].style);
        output_char(r->output, text->data[i].cp);
    }
}

static void output_wrapped(Renderer *r, const Text *text)
{
    size_t i;
    Lines lines = wrap_text(text, r->width - prefix(r, 0, 0));
    for (i = 0; i < lines.len; i++) {
        (void)prefix(r, 1, 1);
        output_range(r, text, lines.data[i].start, lines.data[i].end);
        end_line(r, 0);
    }
    free(lines.data);
}

static void heading_rule(Renderer *r, int width)
{
    char fill = r->heading_level == 1 ? '=' : '-';
    (void)prefix(r, 1, 1);
    set_style(r, STYLE_BOLD);
    while (width-- > 0) output_char(r->output, fill);
    end_line(r, 0);
}

static void output_heading(Renderer *r, const Text *text)
{
    size_t i;
    int widest = 0, available = r->width - prefix(r, 0, 0);
    Lines lines = wrap_text(text, available);
    for (i = 0; i < lines.len; i++)
        if (lines.data[i].width > widest) widest = lines.data[i].width;
    /* A full-width title banner gives level one more visual weight. */
    if (r->heading_level == 1) heading_rule(r, available);
    for (i = 0; i < lines.len; i++) {
        (void)prefix(r, 1, 1);
        output_range(r, text, lines.data[i].start, lines.data[i].end);
        end_line(r, 0);
    }
    if (r->heading_level <= 2)
        heading_rule(r, r->heading_level == 1 ? available : widest);
    free(lines.data);
}

static void output_code(Renderer *r, const Text *text)
{
    size_t i = 0;
    while (i < text->len) {
        int column = 0;
        (void)prefix(r, 1, 1);
        output_ascii(r, "    ", STYLE_DIM);
        for (; i < text->len && text->data[i].cp != '\n'; i++) {
            uint32_t cp = text->data[i].cp;
            if (cp == '\t') {
                int count = 4 - column % 4;
                spaces(r, count);
                column = 0;
            } else {
                set_style(r, STYLE_CODE);
                output_char(r->output, cp);
                column = (column + glyph_width(cp)) % 4;
            }
        }
        if (i < text->len) i++;
        end_line(r, 0);
    }
}

static void flush_paragraph(Renderer *r)
{
    if (!r->paragraph.len) return;
    if (r->leaf == MD_BLOCK_CODE || r->leaf == MD_BLOCK_HTML)
        output_code(r, &r->paragraph);
    else if (r->leaf == MD_BLOCK_H) output_heading(r, &r->paragraph);
    else output_wrapped(r, &r->paragraph);
    r->paragraph.len = 0;
}

static Frame *push_frame(Renderer *r, MD_BLOCKTYPE type)
{
    Frame *frame;
    if (r->frame_count == r->frame_cap) {
        r->frame_cap = r->frame_cap ? r->frame_cap * 2 : 16;
        r->frames = mv_resize(r->frames, r->frame_cap, sizeof(*r->frames));
    }
    frame = &r->frames[r->frame_count++];
    memset(frame, 0, sizeof(*frame));
    frame->type = type;
    return frame;
}

static Frame *current_list(Renderer *r)
{
    size_t i = r->frame_count;
    while (i) {
        Frame *frame = &r->frames[--i];
        if (frame->type == MD_BLOCK_UL || frame->type == MD_BLOCK_OL) return frame;
    }
    return NULL;
}

static int tight_list(Renderer *r)
{
    Frame *list = current_list(r);
    return list && list->tight;
}

static Text *target(Renderer *r)
{
    Table *table = &r->table;
    if (table->in_cell) return &table->cells[(table->rows - 1) * table->cols +
                                            table->column].text;
    return &r->paragraph;
}

static void append_literal(Renderer *r, const char *s, unsigned style)
{
    text_append(target(r), s, strlen(s), (TextFormat){style, TEXT_PROSE});
}

static void table_free(Table *table)
{
    size_t i;
    for (i = 0; i < table->rows * table->cols; i++) text_free(&table->cells[i].text);
    free(table->cells);
    memset(table, 0, sizeof(*table));
}

static int preferred_width(const Text *text)
{
    size_t i;
    int widest = 1, width = 0;
    for (i = 0; i < text->len; i++) {
        if (text->data[i].cp == '\n') width = 0;
        else if (width < MDVIEW_MAX_WIDTH) width += glyph_width(text->data[i].cp);
        if (width > widest) widest = width;
    }
    return widest;
}

static void table_border(Renderer *r, const int *widths, char fill)
{
    size_t col;
    (void)prefix(r, 1, 1);
    set_style(r, STYLE_DIM);
    output_char(r->output, '+');
    for (col = 0; col < r->table.cols; col++) {
        int j;
        for (j = 0; j < widths[col] + 2; j++) output_char(r->output, fill);
        output_char(r->output, '+');
    }
    end_line(r, 0);
}

static void table_stacked(Renderer *r)
{
    Table *table = &r->table;
    size_t row, col;
    for (row = table->rows > 1 ? 1 : 0; row < table->rows; row++) {
        if (row > 1) gap(r);
        if (table->rows > 1) {
            Text marker = {0};
            char label[48];
            (void)snprintf(label, sizeof(label), "[row %lu]", (unsigned long)row);
            text_append(&marker, label, strlen(label), (TextFormat){STYLE_DIM, TEXT_PROSE});
            output_wrapped(r, &marker);
            text_free(&marker);
        }
        for (col = 0; col < table->cols; col++) {
            Text combined = {0};
            Text *header = &table->cells[col].text;
            Text *value = &table->cells[row * table->cols + col].text;
            size_t i;
            if (table->rows > 1) {
                if (!header->len) {
                    char label[48];
                    (void)snprintf(label, sizeof(label), "Column %lu", (unsigned long)col + 1);
                    text_append(&combined, label, strlen(label), (TextFormat){STYLE_BOLD, TEXT_PROSE});
                } else for (i = 0; i < header->len; i++)
                    text_push(&combined, header->data[i]);
                text_append(&combined, ": ", 2, (TextFormat){STYLE_BOLD, TEXT_PROSE});
            }
            for (i = 0; i < value->len; i++)
                text_push(&combined, value->data[i]);
            output_wrapped(r, &combined);
            text_free(&combined);
        }
    }
}

static void table_render(Renderer *r)
{
    Table *table = &r->table;
    int *widths, *preferred, budget, total = 0;
    int available = r->width - prefix(r, 0, 0);
    size_t row, col;
    if (!table->cols || !table->rows) return;
    /* Each column needs two padding spaces and one border column. */
    if (table->cols > (size_t)available / 4) { table_stacked(r); return; }
    budget = available - (int)(3 * table->cols + 1);
    widths = mv_alloc(table->cols, sizeof(*widths));
    preferred = mv_alloc(table->cols, sizeof(*preferred));
    for (col = 0; col < table->cols; col++) {
        int min = 1, pref = 1;
        for (row = 0; row < table->rows; row++) {
            Text *text = &table->cells[row * table->cols + col].text;
            int w = preferred_width(text);
            size_t i;
            if (w > pref) pref = w;
            for (i = 0; i < text->len; i++) {
                w = glyph_width(text->data[i].cp);
                if (w > min) min = w;
            }
        }
        preferred[col] = pref;
        widths[col] = pref < 3 ? pref : 3;
        if (widths[col] < min) widths[col] = min;
        total += widths[col];
    }
    if (total > budget) table_stacked(r);
    else {
        /* First give every column a useful share (up to twelve columns).
         * Only then spend spare space on the longest cells. */
        int grew = 1;
        while (total < budget && grew) {
            grew = 0;
            for (col = 0; col < table->cols && total < budget; col++) {
                int useful = preferred[col] < 12 ? preferred[col] : 12;
                if (widths[col] < useful) {
                    widths[col]++;
                    total++;
                    grew = 1;
                }
            }
        }
        while (total < budget) {
            size_t best = 0;
            int deficit = 0;
            for (col = 0; col < table->cols; col++) {
                int d = preferred[col] - widths[col];
                if (d > deficit) { deficit = d; best = col; }
            }
            if (!deficit) break;
            widths[best]++;
            total++;
        }
        table_border(r, widths, '-');
        for (row = 0; row < table->rows; row++) {
            size_t line, height = 1;
            Lines *wrapped = mv_alloc(table->cols, sizeof(*wrapped));
            for (col = 0; col < table->cols; col++) {
                wrapped[col] = wrap_text(&table->cells[row * table->cols + col].text,
                                         widths[col]);
                if (wrapped[col].len > height) height = wrapped[col].len;
            }
            for (line = 0; line < height; line++) {
                (void)prefix(r, 1, 1);
                output_ascii(r, "|", STYLE_DIM);
                for (col = 0; col < table->cols; col++) {
                    Cell *cell = &table->cells[row * table->cols + col];
                    Line *part = line < wrapped[col].len ? &wrapped[col].data[line] : NULL;
                    int padding = widths[col] - (part ? part->width : 0);
                    int left = cell->align == MD_ALIGN_RIGHT ? padding :
                        cell->align == MD_ALIGN_CENTER ? padding / 2 : 0;
                    spaces(r, 1 + left);
                    if (part) output_range(r, &cell->text, part->start, part->end);
                    spaces(r, 1 + padding - left);
                    output_ascii(r, "|", STYLE_DIM);
                }
                end_line(r, 0);
            }
            for (col = 0; col < table->cols; col++) free(wrapped[col].data);
            free(wrapped);
            table_border(r, widths, row == 0 ? '=' : '-');
        }
    }
    free(widths);
    free(preferred);
}

static int handle_enter_block(Renderer *r, MD_BLOCKTYPE type, void *detail)
{
    Frame *frame;
    switch (type) {
    case MD_BLOCK_QUOTE:
        flush_paragraph(r);
        if (!tight_list(r)) gap(r);
        (void)push_frame(r, type);
        break;
    case MD_BLOCK_UL:
    case MD_BLOCK_OL:
        flush_paragraph(r);
        if (!r->frame_count) gap(r);
        frame = push_frame(r, type);
        if (type == MD_BLOCK_OL) {
            MD_BLOCK_OL_DETAIL *list = detail;
            frame->number = list->start;
            frame->tight = list->is_tight;
        } else frame->tight = ((MD_BLOCK_UL_DETAIL *)detail)->is_tight;
        break;
    case MD_BLOCK_LI: {
        MD_BLOCK_LI_DETAIL *item = detail;
        const char *task = item->is_task ?
            (item->task_mark == ' ' ? "[ ] " : "[x] ") : "";
        unsigned number = 0;
        int ordered, written;
        Frame *list;
        flush_paragraph(r);
        list = current_list(r);
        if (list && !list->tight) gap(r);
        ordered = list && list->type == MD_BLOCK_OL;
        if (ordered) {
            number = list->number;
            if (list->number != (unsigned)-1) list->number++;
        }
        frame = push_frame(r, type);
        if (ordered)
            written = snprintf(frame->marker, sizeof(frame->marker), "%u. %s", number, task);
        else written = snprintf(frame->marker, sizeof(frame->marker), "\xe2\x80\xa2 %s", task);
        if (written < 0 || (size_t)written >= sizeof(frame->marker)) {
            mv_error("cannot format list marker");
            return 1;
        }
        frame->pending = 1;
        r->leaf = MD_BLOCK_P;
        break;
    }
    case MD_BLOCK_P:
    case MD_BLOCK_H:
    case MD_BLOCK_CODE:
    case MD_BLOCK_HTML:
        flush_paragraph(r);
        if (!tight_list(r) || type != MD_BLOCK_P) gap(r);
        r->leaf = type;
        r->style = type == MD_BLOCK_H ? STYLE_BOLD : 0;
        if (type == MD_BLOCK_H)
            r->heading_level = ((MD_BLOCK_H_DETAIL *)detail)->level;
        break;
    case MD_BLOCK_HR: {
        int i, width;
        flush_paragraph(r);
        gap(r);
        width = r->width - prefix(r, 1, 1);
        set_style(r, STYLE_DIM);
        for (i = 0; i < width; i++) output_char(r->output, '-');
        end_line(r, 0);
        break;
    }
    case MD_BLOCK_TABLE:
        flush_paragraph(r);
        gap(r);
        r->table.active = 1;
        r->table.cols = ((MD_BLOCK_TABLE_DETAIL *)detail)->col_count;
        break;
    case MD_BLOCK_TR: {
        Table *table = &r->table;
        if (table->rows == table->cap) {
            size_t old = table->cap;
            table->cap = table->cap ? table->cap * 2 : 8;
            if (table->cols && table->cap > SIZE_MAX / table->cols) {
                mv_error("table is too large");
                return 1;
            }
            table->cells = mv_resize(table->cells, table->cap * table->cols,
                                     sizeof(*table->cells));
            memset(table->cells + old * table->cols, 0,
                   (table->cap - old) * table->cols * sizeof(*table->cells));
        }
        table->rows++;
        table->column = 0;
        break;
    }
    case MD_BLOCK_TH:
    case MD_BLOCK_TD:
        r->table.in_cell = 1;
        r->style = type == MD_BLOCK_TH ? STYLE_BOLD : 0;
        r->table.cells[(r->table.rows - 1) * r->table.cols +
                       r->table.column].align = ((MD_BLOCK_TD_DETAIL *)detail)->align;
        break;
    default: break;
    }
    return r->output->failed ? 1 : 0;
}

static int handle_leave_block(Renderer *r, MD_BLOCKTYPE type, void *detail)
{
    (void)detail;
    switch (type) {
    case MD_BLOCK_P:
    case MD_BLOCK_H:
    case MD_BLOCK_CODE:
    case MD_BLOCK_HTML:
        flush_paragraph(r);
        r->style = 0;
        r->leaf = MD_BLOCK_P;
        break;
    case MD_BLOCK_LI:
        if (!r->paragraph.len && r->frames[r->frame_count - 1].pending) {
            (void)prefix(r, 1, 1);
            end_line(r, 0);
        }
        /* fall through */
    case MD_BLOCK_QUOTE:
    case MD_BLOCK_UL:
    case MD_BLOCK_OL:
        flush_paragraph(r);
        if (r->frame_count) r->frame_count--;
        break;
    case MD_BLOCK_TABLE:
        table_render(r);
        table_free(&r->table);
        r->style = 0;
        break;
    case MD_BLOCK_TH:
    case MD_BLOCK_TD:
        r->table.in_cell = 0;
        r->table.column++;
        r->style = 0;
        break;
    case MD_BLOCK_DOC:
        flush_paragraph(r);
        break;
    default: break;
    }
    return r->output->failed ? 1 : 0;
}

static void append_attribute(Text *text, const MD_ATTRIBUTE *attr, unsigned style)
{
    size_t i;
    for (i = 0; attr->size && attr->substr_offsets[i] < attr->size; i++) {
        size_t start = attr->substr_offsets[i], end = attr->substr_offsets[i + 1];
        if (attr->substr_types[i] == MD_TEXT_ENTITY)
            text_entity(text, attr->text + start, end - start, style);
        else if (attr->substr_types[i] == MD_TEXT_NULLCHAR)
            text_push(text, (Glyph){0xfffd, style});
        else text_append(text, attr->text + start, end - start, (TextFormat){style, TEXT_PROSE});
    }
}

static int handle_enter_span(Renderer *r, MD_SPANTYPE type, void *detail)
{
    Span *span;
    (void)detail;
    if (r->span_count == r->span_cap) {
        r->span_cap = r->span_cap ? r->span_cap * 2 : 16;
        r->spans = mv_resize(r->spans, r->span_cap, sizeof(*r->spans));
    }
    span = &r->spans[r->span_count++];
    span->saved_style = r->style;
    span->start = target(r)->len;
    switch (type) {
    case MD_SPAN_EM: r->style |= STYLE_ITALIC; break;
    case MD_SPAN_STRONG: r->style |= STYLE_BOLD; break;
    case MD_SPAN_DEL: r->style |= STYLE_STRIKE; break;
    case MD_SPAN_CODE:
        r->style |= STYLE_CODE;
        append_literal(r, "`", r->style);
        break;
    case MD_SPAN_A: r->style |= STYLE_LINK; break;
    case MD_SPAN_IMG:
        append_literal(r, "[image: ", r->style | STYLE_DIM);
        break;
    default: break;
    }
    return 0;
}

static int handle_leave_span(Renderer *r, MD_SPANTYPE type, void *detail)
{
    Span span = r->spans[--r->span_count];
    Text *text = target(r);
    if (type == MD_SPAN_CODE) append_literal(r, "`", r->style);
    if (type == MD_SPAN_A || type == MD_SPAN_IMG) {
        Text destination = {0};
        const MD_ATTRIBUTE *attr = type == MD_SPAN_A ?
            &((MD_SPAN_A_DETAIL *)detail)->href : &((MD_SPAN_IMG_DETAIL *)detail)->src;
        size_t i;
        int same;
        append_attribute(&destination, attr, span.saved_style | STYLE_DIM);
        same = destination.len == text->len - span.start;
        for (i = 0; same && i < destination.len; i++)
            if (destination.data[i].cp != text->data[span.start + i].cp) same = 0;
        if (type == MD_SPAN_IMG) append_literal(r, "]", span.saved_style | STYLE_DIM);
        if (!same && destination.len) {
            append_literal(r, " (", span.saved_style | STYLE_DIM);
            for (i = 0; i < destination.len; i++)
                text_push(text, destination.data[i]);
            append_literal(r, ")", span.saved_style | STYLE_DIM);
        }
        text_free(&destination);
    }
    r->style = span.saved_style;
    return 0;
}

static int render_text(MD_TEXTTYPE type, const MD_CHAR *bytes, MD_SIZE size,
                       void *userdata)
{
    Renderer *r = userdata;
    Text *text = target(r);
    switch (type) {
    case MD_TEXT_BR: text_push(text, (Glyph){'\n', r->style}); break;
    case MD_TEXT_SOFTBR: text_append(text, " ", 1, (TextFormat){r->style, TEXT_PROSE}); break;
    case MD_TEXT_NULLCHAR: text_push(text, (Glyph){0xfffd, r->style}); break;
    case MD_TEXT_ENTITY: text_entity(text, bytes, size, r->style); break;
    default: {
        TextFormat format = {r->style, TEXT_PROSE};
        if (r->leaf == MD_BLOCK_CODE || r->leaf == MD_BLOCK_HTML)
            format.mode = TEXT_BLOCK_CODE;
        else if (r->style & STYLE_CODE) format.mode = TEXT_INLINE_CODE;
        text_append(text, bytes, size, format);
        break;
    }
    }
    return 0;
}

/* Keep MD4C's mandated opaque arguments together at the adapter boundary. */
static int enter_block(MD_BLOCKTYPE type, void *detail, void *userdata)
{
    return handle_enter_block(userdata, type, detail);
}

static int leave_block(MD_BLOCKTYPE type, void *detail, void *userdata)
{
    return handle_leave_block(userdata, type, detail);
}

static int enter_span(MD_SPANTYPE type, void *detail, void *userdata)
{
    return handle_enter_span(userdata, type, detail);
}

static int leave_span(MD_SPANTYPE type, void *detail, void *userdata)
{
    return handle_leave_span(userdata, type, detail);
}

int render_markdown(const char *input, size_t length, const RenderOptions *options)
{
    Renderer r = {0};
    MD_PARSER parser = {0};
    int result;
    r.output = options->output;
    r.width = options->width;
    r.color = options->color;
    r.leaf = MD_BLOCK_P;
    parser.flags = MD_DIALECT_GITHUB;
    parser.enter_block = enter_block;
    parser.leave_block = leave_block;
    parser.enter_span = enter_span;
    parser.leave_span = leave_span;
    parser.text = render_text;
    result = md_parse(input, (MD_SIZE)length, &parser, &r);
    set_style(&r, 0);
    table_free(&r.table);
    text_free(&r.paragraph);
    free(r.frames);
    free(r.spans);
    if (result && !r.output->failed) mv_error("Markdown parsing failed");
    return result ? 1 : 0;
}
