#include "core/text_util.h"
#include "core/utf8.h"

/* A line break is CRLF, LF or CR. CRLF is one break, not two. */
static size_t break_len(const char *text, size_t len, size_t i) {
    if (text[i] == '\r') return (i + 1 < len && text[i + 1] == '\n') ? 2 : 1;
    if (text[i] == '\n') return 1;
    return 0;
}

int yamd_text_line_count(const char *text, size_t len) {
    size_t i = 0;
    int lines = 1;
    /* This loop is the line_count benchmark (tools/bench), so the break
     * handling is inline rather than a per-byte helper call. */
    while (i < len) {
        char c = text[i++];
        if (c == '\n') {
            lines++;
        } else if (c == '\r') {
            if (i < len && text[i] == '\n') i++;
            lines++;
        }
    }
    /* A final break ends the last line; it does not open an empty one. */
    if (len > 0 && (text[len - 1] == '\n' || text[len - 1] == '\r')) lines--;
    return lines;
}

yamd_eol yamd_text_detect_eol(const char *text, size_t len) {
    size_t i;
    size_t lf = 0, crlf = 0, cr = 0;
    for (i = 0; i < len; i++) {
        if (text[i] == '\r') {
            if (i + 1 < len && text[i + 1] == '\n') { crlf++; i++; }
            else cr++;
        } else if (text[i] == '\n') {
            lf++;
        }
    }
    if (crlf > lf && crlf >= cr) return YAMD_EOL_CRLF;
    if (cr > lf && cr > crlf) return YAMD_EOL_CR;
    return YAMD_EOL_LF;
}

void yamd_text_line_col(const char *text, size_t len, size_t offset, int *line, int *col) {
    int line_no = 1;
    size_t line_start = 0, i = 0;
    if (offset > len) offset = len;
    while (i < offset) {
        size_t br = break_len(text, len, i);
        if (br) {
            if (i + br <= offset) {
                line_no++;
                line_start = i + br;
            }
            i += br;
        } else {
            i++;
        }
    }
    if (line) *line = line_no;
    if (col) *col = (int)yamd_utf8_count(text + line_start, offset - line_start) + 1;
}
