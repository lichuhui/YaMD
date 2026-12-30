#include "core/text_util.h"
#include <stdint.h>
#include <string.h>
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
    size_t lf = 0, crlf = 0, cr = 0;
    const char *cur = text, *end = text + len;
    /* Two vectorized memchr passes beat restarting a scalar/SWAR loop at every
     * line ending: LF and CR counts are exact for CR, LF and CRLF mixtures. */
    while (cur < end) {
        const char *nl = (const char *)memchr(cur, '\n', (size_t)(end - cur));
        if (!nl) break;
        if (nl > text && nl[-1] == '\r') crlf++;
        else lf++;
        cur = nl + 1;
    }
    cur = text;
    while (cur < end) {
        const char *crp = (const char *)memchr(cur, '\r', (size_t)(end - cur));
        if (!crp) break;
        if (crp + 1 >= end || crp[1] != '\n') cr++;
        cur = crp + 1;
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

/* Decodes the code point at byte offset `i` with CR/CRLF normalized to '\n';
 * returns the source bytes consumed (1..4, or 0 at end of input). */
static size_t stats_next_cp(const char *text, size_t len, size_t i, uint32_t *cp) {
    int n;
    if (i >= len) {
        if (cp) *cp = 0;
        return 0;
    }
    if (text[i] == '\r') {
        if (cp) *cp = '\n';
        return (i + 1 < len && text[i + 1] == '\n') ? 2 : 1;
    }
    if (text[i] == '\n') {
        if (cp) *cp = '\n';
        return 1;
    }
    n = yamd_utf8_decode(text, len, i, cp);
    if (n <= 0) {
        if (cp) *cp = (uint32_t)(unsigned char)text[i];
        return 1;
    }
    return (size_t)n;
}

static int stats_is_space(uint32_t cp) {
    if (cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == 0x0Bu || cp == 0x0Cu)
        return 1;
    if (cp == 0x00A0u || cp == 0x1680u || cp == 0x2028u || cp == 0x2029u ||
        cp == 0x202Fu || cp == 0x205Fu || cp == 0x3000u || cp == 0xFEFFu)
        return 1;
    return cp >= 0x2000u && cp <= 0x200Au;
}

static int stats_is_cjk(uint32_t cp) {
    if (cp >= 0x3040u && cp <= 0x30FFu) return 1; /* Hiragana + Katakana */
    if (cp >= 0x3400u && cp <= 0x4DBFu) return 1; /* CJK Extension A */
    if (cp >= 0x4E00u && cp <= 0x9FFFu) return 1; /* CJK Unified Ideographs */
    if (cp >= 0xAC00u && cp <= 0xD7A3u) return 1; /* Hangul syllables */
    if (cp >= 0xF900u && cp <= 0xFAFFu) return 1; /* CJK Compatibility */
    if (cp >= 0x20000u && cp <= 0x2FA1Fu) return 1; /* CJK extensions B.. */
    return 0;
}

static int stats_is_latin_alnum(uint32_t cp) {
    if ((cp >= '0' && cp <= '9') || (cp >= 'A' && cp <= 'Z') ||
        (cp >= 'a' && cp <= 'z'))
        return 1;
    if (cp >= 0x00C0u && cp <= 0x02AFu && cp != 0x00D7u && cp != 0x00F7u)
        return 1;
    return 0;
}

static int stats_effective_wpm(int wpm) {
    if (wpm <= 0) return 400;
    if (wpm < 50) return 50;
    if (wpm > 2000) return 2000;
    return wpm;
}

static int stats_is_ascii_alnum(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

int yamd_text_count_stats(const char *text, size_t len, int wpm, yamd_text_stats *out) {
    yamd_text_stats st;
    size_t i = 0, breaks = 0;
    int in_latin = 0;

    if (!out || (!text && len > 0)) return 0;
    memset(&st, 0, sizeof st);
    while (i < len) {
        unsigned char uc = (unsigned char)text[i];
        if (uc < 0x80u) {
            /* ASCII is the bulk of prose and source files: handle it without a
             * per-byte yamd_utf8_decode call, and count line breaks in the same
             * pass instead of a second yamd_text_line_count sweep (TC-LAY-014). */
            if (uc == '\r') {
                size_t step = (i + 1 < len && text[i + 1] == '\n') ? 2 : 1;
                st.chars++;
                breaks++;
                in_latin = 0;
                i += step;
                continue;
            }
            if (uc == '\n') {
                st.chars++;
                breaks++;
                in_latin = 0;
                i++;
                continue;
            }
            st.chars++;
            if (uc == ' ' || uc == '\t' || uc == 0x0Bu || uc == 0x0Cu) {
                in_latin = 0;
            } else {
                st.chars_no_space++;
                if (stats_is_ascii_alnum(uc)) {
                    if (!in_latin) st.words++;
                    in_latin = 1;
                } else if ((uc == '\'' || uc == '-') && in_latin) {
                    if (i + 1 < len && (unsigned char)text[i + 1] < 0x80u) {
                        if (!stats_is_ascii_alnum((unsigned char)text[i + 1])) in_latin = 0;
                    } else {
                        uint32_t next = 0;
                        size_t nstep = stats_next_cp(text, len, i + 1, &next);
                        if (nstep == 0 || !stats_is_latin_alnum(next)) in_latin = 0;
                    }
                } else {
                    in_latin = 0;
                }
            }
            i++;
            continue;
        }
        {
            uint32_t cp = 0;
            size_t step = stats_next_cp(text, len, i, &cp);
            if (step == 0) break;
            st.chars++;
            if (stats_is_space(cp)) {
                in_latin = 0;
            } else {
                st.chars_no_space++;
                if (stats_is_cjk(cp)) {
                    st.words++;
                    in_latin = 0;
                } else if (stats_is_latin_alnum(cp)) {
                    if (!in_latin) st.words++;
                    in_latin = 1;
                } else if (cp == 0x2019u && in_latin) {
                    uint32_t next = 0;
                    size_t nstep = stats_next_cp(text, len, i + step, &next);
                    if (nstep == 0 || !stats_is_latin_alnum(next)) in_latin = 0;
                } else {
                    in_latin = 0;
                }
            }
            i += step;
        }
    }
    /* Same line count as yamd_text_line_count: a final break closes its line
     * rather than opening an empty one. Any trailing CR or LF incremented
     * `breaks` (CRLF counted once in the CR branch), so breaks >= 1 here. */
    st.lines = len == 0 ? 0 : breaks + 1u -
                                   ((size_t)(text[len - 1] == '\n' || text[len - 1] == '\r') ? 1u : 0u);
    st.reading_minutes = (double)st.words / (double)stats_effective_wpm(wpm);
    *out = st;
    return 1;
}

int yamd_text_stats_doc(const yamd_doc *doc, int selection_only, int wpm, yamd_text_stats *out) {
    const char *text;
    size_t a = 0, b;

    if (!doc || !out) return 0;
    b = doc->len;
    text = yamd_doc_text(doc);
    if (!text && doc->len > 0) return 0;
    if (selection_only && yamd_doc_has_selection(doc)) {
        if (yamd_doc_selection(doc, &a, &b)) {
            if (a > doc->len) a = doc->len;
            if (b > doc->len) b = doc->len;
            if (b < a) b = a;
        } else {
            a = 0;
            b = doc->len;
        }
    } else {
        b = doc->len;
    }
    return yamd_text_count_stats(text ? text + a : NULL, b - a, wpm, out);
}
