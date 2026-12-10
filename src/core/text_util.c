#include "core/text_util.h"
#include "core/utf8.h"

int yamd_text_line_count(const char *text, size_t len) {
    size_t i;
    int lines = 1;
    if (len == 0) return 1;
    for (i = 0; i < len; i++)
        if (text[i] == '\n') lines++;
    if (len > 0 && text[len - 1] == '\n') lines--;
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
        if (text[i] == '\n') {
            line_no++;
            line_start = i + 1;
        }
        i++;
    }
    if (line) *line = line_no;
    if (col) *col = (int)yamd_utf8_count(text + line_start, offset - line_start) + 1;
}
