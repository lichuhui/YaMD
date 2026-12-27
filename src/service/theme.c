#include "service/theme.h"
#include "support/path.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CSS_MAX_VARS 32
#define CSS_VAR_NAME 40
#define CSS_VAR_VALUE 96

typedef struct css_var {
    char name[CSS_VAR_NAME];
    char value[CSS_VAR_VALUE];
} css_var;

typedef struct css_vars {
    css_var item[CSS_MAX_VARS];
    int count;
} css_vars;

typedef struct css_named_color {
    const char *name;
    unsigned rgb;
} css_named_color;

/* The CSS colour keywords (CSS Color 4), in the same spelling the spec uses.
 * `grey`/`gray` pairs share their value, as do `aqua`/`cyan` and
 * `fuchsia`/`magenta`. */
static const css_named_color k_named_colors[] = {
    {"aliceblue", 0xf0f8ff},     {"antiquewhite", 0xfaebd7},  {"aqua", 0x00ffff},
    {"aquamarine", 0x7fffd4},    {"azure", 0xf0ffff},         {"beige", 0xf5f5dc},
    {"bisque", 0xffe4c4},        {"black", 0x000000},         {"blanchedalmond", 0xffebcd},
    {"blue", 0x0000ff},          {"blueviolet", 0x8a2be2},    {"brown", 0xa52a2a},
    {"burlywood", 0xdeb887},     {"cadetblue", 0x5f9ea0},     {"chartreuse", 0x7fff00},
    {"chocolate", 0xd2691e},     {"coral", 0xff7f50},         {"cornflowerblue", 0x6495ed},
    {"cornsilk", 0xfff8dc},      {"crimson", 0xdc143c},       {"cyan", 0x00ffff},
    {"darkblue", 0x00008b},      {"darkcyan", 0x008b8b},      {"darkgoldenrod", 0xb8860b},
    {"darkgray", 0xa9a9a9},      {"darkgreen", 0x006400},     {"darkgrey", 0xa9a9a9},
    {"darkkhaki", 0xbdb76b},     {"darkmagenta", 0x8b008b},   {"darkolivegreen", 0x556b2f},
    {"darkorange", 0xff8c00},    {"darkorchid", 0x9932cc},    {"darkred", 0x8b0000},
    {"darksalmon", 0xe9967a},    {"darkseagreen", 0x8fbc8f},  {"darkslateblue", 0x483d8b},
    {"darkslategray", 0x2f4f4f}, {"darkslategrey", 0x2f4f4f}, {"darkturquoise", 0x00ced1},
    {"darkviolet", 0x9400d3},    {"deeppink", 0xff1493},      {"deepskyblue", 0x00bfff},
    {"dimgray", 0x696969},       {"dimgrey", 0x696969},       {"dodgerblue", 0x1e90ff},
    {"firebrick", 0xb22222},     {"floralwhite", 0xfffaf0},   {"forestgreen", 0x228b22},
    {"fuchsia", 0xff00ff},       {"gainsboro", 0xdcdcdc},     {"ghostwhite", 0xf8f8ff},
    {"gold", 0xffd700},          {"goldenrod", 0xdaa520},     {"gray", 0x808080},
    {"green", 0x008000},         {"greenyellow", 0xadff2f},   {"grey", 0x808080},
    {"honeydew", 0xf0fff0},      {"hotpink", 0xff69b4},       {"indianred", 0xcd5c5c},
    {"indigo", 0x4b0082},        {"ivory", 0xfffff0},         {"khaki", 0xf0e68c},
    {"lavender", 0xe6e6fa},      {"lavenderblush", 0xfff0f5}, {"lawngreen", 0x7cfc00},
    {"lemonchiffon", 0xfffacd},  {"lightblue", 0xadd8e6},     {"lightcoral", 0xf08080},
    {"lightcyan", 0xe0ffff},     {"lightgoldenrodyellow", 0xfafad2},
    {"lightgray", 0xd3d3d3},     {"lightgreen", 0x90ee90},    {"lightgrey", 0xd3d3d3},
    {"lightpink", 0xffb6c1},     {"lightsalmon", 0xffa07a},   {"lightseagreen", 0x20b2aa},
    {"lightskyblue", 0x87cefa},  {"lightslategray", 0x778899},
    {"lightslategrey", 0x778899}, {"lightsteelblue", 0xb0c4de},
    {"lightyellow", 0xffffe0},   {"lime", 0x00ff00},          {"limegreen", 0x32cd32},
    {"linen", 0xfaf0e6},         {"magenta", 0xff00ff},       {"maroon", 0x800000},
    {"mediumaquamarine", 0x66cdaa}, {"mediumblue", 0x0000cd}, {"mediumorchid", 0xba55d3},
    {"mediumpurple", 0x9370db},  {"mediumseagreen", 0x3cb371},
    {"mediumslateblue", 0x7b68ee}, {"mediumspringgreen", 0x00fa9a},
    {"mediumturquoise", 0x48d1cc}, {"mediumvioletred", 0xc71585},
    {"midnightblue", 0x191970},  {"mintcream", 0xf5fffa},     {"mistyrose", 0xffe4e1},
    {"moccasin", 0xffe4b5},      {"navajowhite", 0xffdead},   {"navy", 0x000080},
    {"oldlace", 0xfdf5e6},       {"olive", 0x808000},         {"olivedrab", 0x6b8e23},
    {"orange", 0xffa500},        {"orangered", 0xff4500},     {"orchid", 0xda70d6},
    {"palegoldenrod", 0xeee8aa}, {"palegreen", 0x98fb98},     {"paleturquoise", 0xafeeee},
    {"palevioletred", 0xdb7093}, {"papayawhip", 0xffefd5},    {"peachpuff", 0xffdab9},
    {"peru", 0xcd853f},          {"pink", 0xffc0cb},          {"plum", 0xdda0dd},
    {"powderblue", 0xb0e0e6},    {"purple", 0x800080},        {"rebeccapurple", 0x663399},
    {"red", 0xff0000},           {"rosybrown", 0xbc8f8f},     {"royalblue", 0x4169e1},
    {"saddlebrown", 0x8b4513},   {"salmon", 0xfa8072},        {"sandybrown", 0xf4a460},
    {"seagreen", 0x2e8b57},      {"seashell", 0xfff5ee},      {"sienna", 0xa0522d},
    {"silver", 0xc0c0c0},        {"skyblue", 0x87ceeb},       {"slateblue", 0x6a5acd},
    {"slategray", 0x708090},     {"slategrey", 0x708090},     {"snow", 0xfffafa},
    {"springgreen", 0x00ff7f},   {"steelblue", 0x4682b4},     {"tan", 0xd2b48c},
    {"teal", 0x008080},          {"thistle", 0xd8bfd8},       {"tomato", 0xff6347},
    {"turquoise", 0x40e0d0},     {"violet", 0xee82ee},        {"wheat", 0xf5deb3},
    {"white", 0xffffff},         {"whitesmoke", 0xf5f5f5},    {"yellow", 0xffff00},
    {"yellowgreen", 0x9acd32}};

static int css_is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static int css_ascii_lower(int c) {
    return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

static int css_ci_equal(const char *a, size_t alen, const char *b, size_t blen) {
    size_t i;
    if (alen != blen) return 0;
    for (i = 0; i < alen; i++)
        if (css_ascii_lower((unsigned char)a[i]) != css_ascii_lower((unsigned char)b[i])) return 0;
    return 1;
}

/* Advances `*pos` over whitespace and comments. */
static void css_skip_ws(const char *s, size_t len, size_t *pos) {
    size_t p = *pos;
    for (;;) {
        while (p < len && css_is_space(s[p])) p++;
        if (p + 1 < len && s[p] == '/' && s[p + 1] == '*') {
            size_t q = p + 2;
            while (q + 1 < len && !(s[q] == '*' && s[q + 1] == '/')) q++;
            p = (q + 1 < len) ? q + 2 : len;
            continue;
        }
        break;
    }
    *pos = p;
}

static void css_skip_quoted(const char *s, size_t len, size_t *pos) {
    char q = s[*pos];
    size_t p = *pos + 1;
    while (p < len && s[p] != q) {
        if (s[p] == '\\' && p + 1 < len) p++;
        p++;
    }
    if (p < len) p++;
    *pos = p;
}

/* Trims whitespace and comments from both ends of [start, end). */
static void css_trim(const char *s, size_t start, size_t end, size_t *out_start,
                     size_t *out_end) {
    for (;;) {
        while (start < end && css_is_space(s[start])) start++;
        if (start + 1 < end && s[start] == '/' && s[start + 1] == '*') {
            size_t q = start + 2;
            while (q + 1 < end && !(s[q] == '*' && s[q + 1] == '/')) q++;
            if (q + 1 < end) {
                start = q + 2;
                continue;
            }
            start = end;
        }
        break;
    }
    for (;;) {
        while (end > start && css_is_space(s[end - 1])) end--;
        if (end >= start + 4 && s[end - 2] == '*' && s[end - 1] == '/') {
            size_t q = end - 2;
            int found = 0;
            while (q > start) {
                q--;
                if (s[q] == '/' && q + 1 < end && s[q + 1] == '*') {
                    end = q;
                    found = 1;
                    break;
                }
                if (q == start) break;
            }
            if (found) continue;
        }
        break;
    }
    *out_start = start;
    *out_end = end;
}

static int css_hex_digit(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static unsigned char css_clamp(double v) {
    if (v < 0.0) return 0;
    if (v > 255.0) return 255;
    return (unsigned char)(v + 0.5);
}

/* Parses one numeric component (float, optionally a percentage). Returns 1
 * when a number was read. `*percent` says whether a trailing `%` was present. */
static int css_number(const char *s, size_t len, size_t *pos, double *value, int *percent) {
    size_t p = *pos;
    char buf[48];
    size_t n = 0;
    int digits = 0;
    while (p < len && css_is_space(s[p])) p++;
    if (p < len && (s[p] == '+' || s[p] == '-')) {
        if (n + 1 < sizeof buf) buf[n++] = s[p];
        p++;
    }
    while (p < len && ((s[p] >= '0' && s[p] <= '9') || s[p] == '.')) {
        digits = 1;
        if (n + 1 < sizeof buf) buf[n++] = s[p];
        p++;
    }
    if (!digits) return 0;
    buf[n] = '\0';
    *value = strtod(buf, NULL);
    *percent = 0;
    if (p < len && s[p] == '%') {
        *percent = 1;
        p++;
    }
    *pos = p;
    return 1;
}

static double css_hue_to_rgb(double p, double q, double t) {
    if (t < 0.0) t += 1.0;
    if (t > 1.0) t -= 1.0;
    if (t < 1.0 / 6.0) return p + (q - p) * 6.0 * t;
    if (t < 0.5) return q;
    if (t < 2.0 / 3.0) return p + (q - p) * (2.0 / 3.0 - t) * 6.0;
    return p;
}

static int css_parse_function_color(const char *s, size_t len, yamd_rgba *out) {
    int hsl = 0;
    size_t pos = 0;
    double comp[4];
    int pct[4];
    int count = 0;
    if (len >= 5 && css_ci_equal(s, 5, "rgba(", 5)) pos = 5;
    else if (len >= 4 && css_ci_equal(s, 4, "rgb(", 4)) pos = 4;
    else if (len >= 5 && css_ci_equal(s, 5, "hsla(", 5)) {
        pos = 5;
        hsl = 1;
    } else if (len >= 4 && css_ci_equal(s, 4, "hsl(", 4)) {
        pos = 4;
        hsl = 1;
    } else {
        return 0;
    }
    /* The closing parenthesis is required; the value has been trimmed. */
    if (len < pos + 1 || s[len - 1] != ')') return 0;
    len--;
    while (count < 4) {
        while (pos < len && (css_is_space(s[pos]) || s[pos] == ',' || s[pos] == '/')) pos++;
        if (pos >= len) break;
        if (!css_number(s, len, &pos, &comp[count], &pct[count])) return 0;
        count++;
    }
    if (count != 3 && count != 4) return 0;
    {
        double alpha = 1.0;
        if (count == 4) alpha = pct[3] ? comp[3] / 100.0 : comp[3];
        if (hsl) {
            double h = comp[0];
            double sat = pct[1] ? comp[1] / 100.0 : comp[1] / 100.0;
            double lig = pct[2] ? comp[2] / 100.0 : comp[2] / 100.0;
            double q, p, r, g, b;
            while (h < 0.0) h += 360.0;
            while (h >= 360.0) h -= 360.0;
            h /= 360.0;
            if (sat < 0.0) sat = 0.0;
            if (sat > 1.0) sat = 1.0;
            if (lig < 0.0) lig = 0.0;
            if (lig > 1.0) lig = 1.0;
            if (sat == 0.0) {
                r = g = b = lig;
            } else {
                q = lig < 0.5 ? lig * (1.0 + sat) : lig + sat - lig * sat;
                p = 2.0 * lig - q;
                r = css_hue_to_rgb(p, q, h + 1.0 / 3.0);
                g = css_hue_to_rgb(p, q, h);
                b = css_hue_to_rgb(p, q, h - 1.0 / 3.0);
            }
            out->r = css_clamp(r * 255.0);
            out->g = css_clamp(g * 255.0);
            out->b = css_clamp(b * 255.0);
        } else {
            double r = pct[0] ? comp[0] * 2.55 : comp[0];
            double g = pct[1] ? comp[1] * 2.55 : comp[1];
            double b = pct[2] ? comp[2] * 2.55 : comp[2];
            out->r = css_clamp(r);
            out->g = css_clamp(g);
            out->b = css_clamp(b);
        }
        if (alpha < 0.0) alpha = 0.0;
        if (alpha > 1.0) alpha = 1.0;
        out->a = css_clamp(alpha * 255.0);
    }
    return 1;
}

static int css_parse_color(const char *s, size_t len, yamd_rgba *out) {
    size_t i;
    if (len == 0) return 0;
    if (s[0] == '#') {
        int digits[8];
        size_t n = len - 1;
        if (n != 3 && n != 4 && n != 6 && n != 8) return 0;
        for (i = 0; i < n; i++) {
            digits[i] = css_hex_digit((unsigned char)s[i + 1]);
            if (digits[i] < 0) return 0;
        }
        if (n == 3 || n == 4) {
            out->r = (unsigned char)(digits[0] * 17);
            out->g = (unsigned char)(digits[1] * 17);
            out->b = (unsigned char)(digits[2] * 17);
            out->a = n == 4 ? (unsigned char)(digits[3] * 17) : 255;
        } else {
            out->r = (unsigned char)(digits[0] * 16 + digits[1]);
            out->g = (unsigned char)(digits[2] * 16 + digits[3]);
            out->b = (unsigned char)(digits[4] * 16 + digits[5]);
            out->a = n == 8 ? (unsigned char)(digits[6] * 16 + digits[7]) : 255;
        }
        return 1;
    }
    if (len >= 4 && (css_ci_equal(s, 4, "rgb(", 4) || css_ci_equal(s, 4, "hsl(", 4) ||
                     (len >= 5 && (css_ci_equal(s, 5, "rgba(", 5) ||
                                   css_ci_equal(s, 5, "hsla(", 5)))))
        return css_parse_function_color(s, len, out);
    for (i = 0; i < sizeof k_named_colors / sizeof k_named_colors[0]; i++) {
        if (css_ci_equal(s, len, k_named_colors[i].name, strlen(k_named_colors[i].name))) {
            unsigned rgb = k_named_colors[i].rgb;
            out->r = (unsigned char)((rgb >> 16) & 0xff);
            out->g = (unsigned char)((rgb >> 8) & 0xff);
            out->b = (unsigned char)(rgb & 0xff);
            out->a = 255;
            return 1;
        }
    }
    return 0;
}

static int css_resolve_color(const css_vars *vars, const char *s, size_t len, yamd_rgba *out,
                             int depth);

static int css_var_lookup(const css_vars *vars, const char *name, size_t nlen, yamd_rgba *out,
                          int depth) {
    int i;
    for (i = 0; i < vars->count; i++) {
        size_t nl = strlen(vars->item[i].name);
        if (nl == nlen && memcmp(vars->item[i].name, name, nlen) == 0) {
            size_t vs = 0, ve = 0;
            size_t vlen = strlen(vars->item[i].value);
            css_trim(vars->item[i].value, 0, vlen, &vs, &ve);
            return css_resolve_color(vars, vars->item[i].value + vs, ve - vs, out, depth + 1);
        }
    }
    return 0;
}

/* Parses a linear-/radial-gradient value and returns its first colour
 * argument (docs/04 §4.10.3: gradients take the first colour). */
static int css_parse_gradient(const char *s, size_t len, yamd_rgba *out) {
    size_t i = 0, n = len, paren;
    int named = 0;
    if (n < 10) return 0;
    while (i < n && s[i] != '(') i++;
    if (i >= n || s[n - 1] != ')') return 0;
    {
        size_t k;
        for (k = 0; k + 8 <= i; k++) {
            if (css_ci_equal(s + k, 8, "gradient", 8)) {
                named = 1;
                break;
            }
        }
    }
    if (!named) return 0;
    i++;
    paren = 1;
    while (i < n && paren > 0) {
        size_t astart = i, aend, par = 0, ts = 0, te = 0;
        while (i < n) {
            char c = s[i];
            if (c == '(') {
                par++;
                i++;
                continue;
            }
            if (c == ')') {
                if (par == 0) break;
                par--;
                i++;
                continue;
            }
            if (c == ',' && par == 0) break;
            i++;
        }
        aend = i;
        css_trim(s, astart, aend, &ts, &te);
        if (te > ts) {
            /* The argument may be a direction ("to right", "180deg") or a
             * colour with a stop position ("#abc 0%" / "rgb(...) 50%"). */
            if (css_parse_color(s + ts, te - ts, out)) return 1;
            if (s[ts] == '#') {
                size_t k = ts + 1;
                while (k < te && css_hex_digit((unsigned char)s[k]) >= 0) k++;
                if (css_parse_color(s + ts, k - ts, out)) return 1;
            } else if (te - ts >= 4 && (css_ci_equal(s + ts, 4, "rgb(", 4) ||
                                        css_ci_equal(s + ts, 4, "hsl(", 4))) {
                size_t k = ts + 4;
                int par2 = 1;
                while (k < te && par2 > 0) {
                    if (s[k] == '(') par2++;
                    else if (s[k] == ')') par2--;
                    k++;
                }
                if (css_parse_color(s + ts, k - ts, out)) return 1;
            } else {
                size_t k = ts;
                while (k < te && s[k] != ' ' && s[k] != '\t' && s[k] != ',') k++;
                if (css_parse_color(s + ts, k - ts, out)) return 1;
            }
        }
        if (i < n && s[i] == ',') {
            i++;
            continue;
        }
        break;
    }
    return 0;
}

/* Resolves a colour value: `var(--name[, fallback])` (possibly nested), a
 * literal colour or a gradient's first colour, with a trailing `!important`
 * stripped. */
static int css_resolve_color(const css_vars *vars, const char *s, size_t len, yamd_rgba *out,
                             int depth) {
    size_t start = 0, end = 0, i;
    if (depth > 16) return 0;
    css_trim(s, 0, len, &start, &end);
    s += start;
    len = end - start;
    /* Strip `!important` (case-insensitive, spaces allowed before it). */
    if (len > 0) {
        size_t bang = len;
        for (i = 0; i < len; i++)
            if (s[i] == '!') {
                bang = i;
                break;
            }
        if (bang < len) {
            size_t t = bang;
            while (t > 0 && css_is_space(s[t - 1])) t--;
            if (css_ci_equal(s + bang + 1, len - bang - 1, "important", 9)) {
                len = t;
                css_trim(s, 0, len, &start, &end);
                s += start;
                len = end - start;
            }
        }
    }
    if (len == 0) return 0;
    if (len >= 5 && css_ci_equal(s, 4, "var(", 4) && s[len - 1] == ')') {
        size_t inner = 4, inner_end = len - 1, comma = 0;
        int par = 0, have_comma = 0;
        for (i = inner; i < inner_end; i++) {
            if (s[i] == '(') par++;
            else if (s[i] == ')') par--;
            else if (s[i] == ',' && par == 0) {
                comma = i;
                have_comma = 1;
                break;
            }
        }
        {
            size_t ns = inner, ne = have_comma ? comma : inner_end;
            size_t fs = 0, fe = 0;
            css_trim(s, ns, ne, &ns, &ne);
            if (ne > ns) {
                if (css_var_lookup(vars, s + ns, ne - ns, out, depth)) return 1;
            }
            if (have_comma) {
                css_trim(s, comma + 1, inner_end, &fs, &fe);
                if (fe > fs) return css_resolve_color(vars, s + fs, fe - fs, out, depth + 1);
            }
        }
        return 0;
    }
    if (css_parse_color(s, len, out)) return 1;
    return css_parse_gradient(s, len, out);
}

static int css_var_set(css_vars *vars, const char *name, size_t nlen, const char *value,
                       size_t vlen) {
    size_t vs = 0, ve = 0;
    int i;
    if (!vars || nlen == 0 || nlen >= CSS_VAR_NAME) return 0;
    css_trim(value, 0, vlen, &vs, &ve);
    if (ve <= vs || ve - vs >= CSS_VAR_VALUE) return 0;
    for (i = 0; i < vars->count; i++) {
        if (strlen(vars->item[i].name) == nlen &&
            memcmp(vars->item[i].name, name, nlen) == 0) {
            memcpy(vars->item[i].value, value + vs, ve - vs);
            vars->item[i].value[ve - vs] = '\0';
            return 1;
        }
    }
    if (vars->count >= CSS_MAX_VARS) return 0;
    memcpy(vars->item[vars->count].name, name, nlen);
    vars->item[vars->count].name[nlen] = '\0';
    memcpy(vars->item[vars->count].value, value + vs, ve - vs);
    vars->item[vars->count].value[ve - vs] = '\0';
    vars->count++;
    return 1;
}

enum { CSS_PROP_COLOR = 0, CSS_PROP_BACKGROUND = 1, CSS_PROP_BORDER = 2 };

/* Classifies a trimmed property name (`CSS_PROP_*`, or -1 when the importer
 * ignores this property). Shared by the importer and the compatibility report. */
static int css_prop_kind(const char *prop, size_t len) {
    if (css_ci_equal(prop, len, "color", 5)) return CSS_PROP_COLOR;
    if (css_ci_equal(prop, len, "background", 10) ||
        css_ci_equal(prop, len, "background-color", 16))
        return CSS_PROP_BACKGROUND;
    if (css_ci_equal(prop, len, "border-color", 12) ||
        css_ci_equal(prop, len, "border-left-color", 17) ||
        css_ci_equal(prop, len, "border-top-color", 16) ||
        css_ci_equal(prop, len, "border-right-color", 18) ||
        css_ci_equal(prop, len, "border-bottom-color", 19))
        return CSS_PROP_BORDER;
    return -1;
}

/* The token a selector targets for a colour property (`color`, `background`
 * or a border colour), or -1 when the selector names nothing this module
 * understands. Only the last compound selector matters: `.cm-s-inner
 * .cm-keyword` colours the keyword class; `#write h1` colours headings. */
static int css_selector_token(const char *sel, size_t len, int prop_kind) {
    size_t start = 0, end = len, i;
    int is_bg = prop_kind == CSS_PROP_BACKGROUND;
    int is_border = prop_kind == CSS_PROP_BORDER;
    css_trim(sel, 0, len, &start, &end);
    /* Keep the last compound selector after any combinator (whitespace, >, +,
     * ~). */
    {
        size_t last = start;
        for (i = start; i < end; i++) {
            char c = sel[i];
            if (css_is_space(c) || c == '>' || c == '+' || c == '~') last = i + 1;
        }
        start = last;
        while (start < end && css_is_space(sel[start])) start++;
    }
    /* `::selection` is a pseudo-element that still names a token. */
    for (i = start; i + 11 <= end; i++) {
        if (css_ci_equal(sel + i, 11, "::selection", 11))
            return is_bg ? YAMD_THEME_SELECTION_BACKGROUND : -1;
    }
    /* Drop pseudo-classes/elements from the compound. */
    for (i = start; i < end; i++)
        if (sel[i] == ':') {
            end = i;
            break;
        }
    /* Classes take precedence (code tokens are always class-based). */
    i = start;
    while (i < end) {
        if (sel[i] == '.') {
            size_t cs = ++i, ce;
            while (i < end && ((sel[i] >= 'a' && sel[i] <= 'z') ||
                               (sel[i] >= 'A' && sel[i] <= 'Z') ||
                               (sel[i] >= '0' && sel[i] <= '9') || sel[i] == '_' ||
                               sel[i] == '-'))
                i++;
            ce = i;
            if (ce > cs) {
                size_t n = ce - cs;
                const char *c = sel + cs;
                if (css_ci_equal(c, n, "md-fences", 9) || css_ci_equal(c, n, "CodeMirror", 10) ||
                    css_ci_equal(c, n, "code-block", 10)) {
                    if (is_border) return -1;
                    return is_bg ? YAMD_THEME_CODE_BACKGROUND : YAMD_THEME_CODE_TEXT;
                }
                if (css_ci_equal(c, n, "code-text", 9))
                    return prop_kind == CSS_PROP_COLOR ? YAMD_THEME_CODE_TEXT : -1;
                if (css_ci_equal(c, n, "code-background", 15))
                    return is_bg ? YAMD_THEME_CODE_BACKGROUND : -1;
                if (css_ci_equal(c, n, "markdown-body", 13) || css_ci_equal(c, n, "mark", 4) ||
                    css_ci_equal(c, n, "md-inline-code", 14))
                    return css_ci_equal(c, n, "markdown-body", 13)
                               ? (is_bg ? YAMD_THEME_BACKGROUND
                                        : (prop_kind == CSS_PROP_COLOR ? YAMD_THEME_TEXT : -1))
                               : css_ci_equal(c, n, "mark", 4)
                                     ? (is_bg ? YAMD_THEME_HIGHLIGHT_BACKGROUND : -1)
                                     : (is_bg ? YAMD_THEME_INLINE_CODE_BACKGROUND
                                              : (prop_kind == CSS_PROP_COLOR
                                                     ? YAMD_THEME_CODE_TEXT
                                                     : -1));
                if (!is_bg && !is_border) {
                    if (css_ci_equal(c, n, "cm-keyword", 10) ||
                        css_ci_equal(c, n, "code-keyword", 12))
                        return YAMD_THEME_CODE_KEYWORD;
                    if (css_ci_equal(c, n, "cm-comment", 10) ||
                        css_ci_equal(c, n, "code-comment", 12))
                        return YAMD_THEME_CODE_COMMENT;
                    if (css_ci_equal(c, n, "cm-string", 9) || css_ci_equal(c, n, "cm-string-2", 11) ||
                        css_ci_equal(c, n, "code-string", 11))
                        return YAMD_THEME_CODE_STRING;
                    if (css_ci_equal(c, n, "cm-number", 9) || css_ci_equal(c, n, "code-number", 11))
                        return YAMD_THEME_CODE_NUMBER;
                    if (css_ci_equal(c, n, "cm-atom", 7) || css_ci_equal(c, n, "cm-literal", 10) ||
                        css_ci_equal(c, n, "cm-bool", 7) || css_ci_equal(c, n, "code-literal", 12))
                        return YAMD_THEME_CODE_LITERAL;
                    if (css_ci_equal(c, n, "cm-type", 7) || css_ci_equal(c, n, "cm-def", 6) ||
                        css_ci_equal(c, n, "cm-builtin", 10) || css_ci_equal(c, n, "code-type", 9))
                        return YAMD_THEME_CODE_TYPE;
                }
            }
        } else {
            i++;
        }
    }
    /* `#write` and element selectors name the document tokens. */
    {
        size_t ts = start, te = end;
        int is_write = 0;
        if (ts < te && sel[ts] == '#') {
            if (css_ci_equal(sel + ts + 1, te - ts - 1, "write", 5)) is_write = 1;
        }
        if (is_write || (te - ts == 4 && css_ci_equal(sel + ts, te - ts, "body", 4))) {
            if (is_border) return -1;
            return is_bg ? YAMD_THEME_BACKGROUND
                         : (prop_kind == CSS_PROP_COLOR ? YAMD_THEME_TEXT : -1);
        }
        if (ts + 1 < te && (sel[ts] == 'h' || sel[ts] == 'H') && sel[ts + 1] >= '1' &&
            sel[ts + 1] <= '6' && te - ts == 2) {
            if (prop_kind == CSS_PROP_COLOR) return YAMD_THEME_HEADING;
            return -1;
        }
        if (!is_bg && !is_border && te - ts == 1 && css_ci_equal(sel + ts, 1, "a", 1))
            return YAMD_THEME_LINK;
        if (te - ts == 1 && css_ci_equal(sel + ts, 1, "p", 1))
            return prop_kind == CSS_PROP_COLOR ? YAMD_THEME_TEXT : -1;
        if (te - ts == 4 && css_ci_equal(sel + ts, 4, "code", 4)) {
            if (is_bg) return YAMD_THEME_INLINE_CODE_BACKGROUND;
            if (prop_kind == CSS_PROP_COLOR) return YAMD_THEME_CODE_TEXT;
            return -1;
        }
        if (te - ts == 2 && css_ci_equal(sel + ts, 2, "tt", 2)) {
            if (is_bg) return YAMD_THEME_INLINE_CODE_BACKGROUND;
            if (prop_kind == CSS_PROP_COLOR) return YAMD_THEME_CODE_TEXT;
            return -1;
        }
        if (te - ts == 4 && css_ci_equal(sel + ts, 4, "mark", 4))
            return is_bg ? YAMD_THEME_HIGHLIGHT_BACKGROUND : -1;
        if (te - ts == 2 && css_ci_equal(sel + ts, 2, "th", 2)) {
            if (is_bg) return YAMD_THEME_TABLE_HEAD_BACKGROUND;
            if (is_border) return YAMD_THEME_TABLE_BORDER;
            return -1;
        }
        if ((te - ts == 2 && css_ci_equal(sel + ts, 2, "td", 2)) ||
            (te - ts == 5 && css_ci_equal(sel + ts, 5, "table", 5))) {
            if (is_border) return YAMD_THEME_TABLE_BORDER;
            return -1;
        }
        if (te - ts == 10 && css_ci_equal(sel + ts, 10, "blockquote", 10)) {
            if (is_bg) return YAMD_THEME_QUOTE_BACKGROUND;
            if (is_border) return YAMD_THEME_QUOTE_BAR;
            if (prop_kind == CSS_PROP_COLOR) return YAMD_THEME_TEXT_MUTED;
            return -1;
        }
        if (te - ts == 2 && css_ci_equal(sel + ts, 2, "hr", 2)) return YAMD_THEME_RULE;
    }
    return -1;
}

static int css_selector_is_root(const char *sel, size_t len) {
    size_t i = 0;
    while (i < len) {
        size_t start, end;
        while (i < len && (css_is_space(sel[i]) || sel[i] == ',')) i++;
        start = i;
        while (i < len && sel[i] != ',') i++;
        end = i;
        {
            size_t ts = 0, te = 0;
            css_trim(sel, start, end, &ts, &te);
            if (te > ts && css_ci_equal(sel + ts, te - ts, ":root", 5)) return 1;
        }
    }
    return 0;
}

/* Splits a comma-separated selector list on top-level commas (ignoring commas
 * inside parentheses). Returns 1 and advances `*pos` on each sub-selector. */
static int css_next_subselector(const char *sel, size_t len, size_t *pos, size_t *out_start,
                                size_t *out_end) {
    size_t i = *pos, start, end, par = 0;
    while (i < len && (css_is_space(sel[i]) || sel[i] == ',')) i++;
    if (i >= len) {
        *pos = i;
        return 0;
    }
    start = i;
    while (i < len) {
        if (sel[i] == '(') par++;
        else if (sel[i] == ')' && par > 0) par--;
        else if (sel[i] == ',' && par == 0) break;
        i++;
    }
    end = i;
    *pos = i;
    *out_start = start;
    *out_end = end;
    return 1;
}

/* Applies one declaration to every selector in a comma-separated list that
 * names a theme token. Returns 1 when at least one token was set. */
static int css_apply_rule(yamd_theme *theme, const char *sel, size_t len, int prop_kind,
                          yamd_rgba color) {
    size_t pos = 0;
    int hit = 0;
    for (;;) {
        size_t start = 0, end = 0;
        int token;
        if (!css_next_subselector(sel, len, &pos, &start, &end)) break;
        token = css_selector_token(sel + start, end - start, prop_kind);
        if (token >= 0 && token < YAMD_THEME_TOKEN_COUNT) {
            theme->token[token] = color;
            hit = 1;
        }
    }
    return hit;
}

/* Skips an at-rule (`@import ...;` or `@media { ... }`). */
static void css_skip_at_rule(const char *s, size_t len, size_t *pos) {
    size_t p = *pos;
    int depth = 0;
    while (p < len) {
        if (s[p] == '/' && p + 1 < len && s[p + 1] == '*') {
            size_t q = p + 2;
            while (q + 1 < len && !(s[q] == '*' && s[q + 1] == '/')) q++;
            p = (q + 1 < len) ? q + 2 : len;
            continue;
        }
        if (s[p] == '"' || s[p] == '\'') {
            css_skip_quoted(s, len, &p);
            continue;
        }
        if (s[p] == '{') {
            depth++;
        } else if (s[p] == '}') {
            if (depth > 0) depth--;
            if (depth == 0) {
                p++;
                break;
            }
        } else if (s[p] == ';' && depth == 0) {
            p++;
            break;
        }
        p++;
    }
    *pos = p;
}

/* One parse pass over the CSS text. `collect_only` gathers every `:root`
 * custom property into `vars` (last definition wins, regardless of where the
 * block sits); the apply pass then resolves values against that final table.
 * Returns the number of declarations applied (0 in the collect pass). */
static int css_apply_pass(yamd_theme *theme, const char *css, size_t len, css_vars *vars,
                          int collect_only) {
    size_t pos = 0;
    int applied = 0;

    if (!css) return 0;
    while (pos < len) {
        size_t sel_start, sel_end, p;
        int is_root, found = 0;

        css_skip_ws(css, len, &pos);
        if (pos >= len) break;
        if (css[pos] == '}') {
            pos++;
            continue;
        }
        if (css[pos] == '@') {
            css_skip_at_rule(css, len, &pos);
            continue;
        }
        sel_start = pos;
        p = pos;
        while (p < len) {
            if (css[p] == '/' && p + 1 < len && css[p + 1] == '*') {
                size_t q = p + 2;
                while (q + 1 < len && !(css[q] == '*' && css[q + 1] == '/')) q++;
                p = (q + 1 < len) ? q + 2 : len;
                continue;
            }
            if (css[p] == '"' || css[p] == '\'') {
                css_skip_quoted(css, len, &p);
                continue;
            }
            if (css[p] == '{') {
                found = 1;
                break;
            }
            if (css[p] == '}' || css[p] == ';') break;
            p++;
        }
        if (!found) {
            if (p < len && css[p] == '}') pos = p;
            else if (p < len) pos = p + 1;
            else pos = len;
            continue;
        }
        sel_end = p;
        pos = p + 1;
        is_root = css_selector_is_root(css + sel_start, sel_end - sel_start);

        /* Declarations up to the matching closing brace. */
        while (pos < len) {
            size_t prop_start, prop_end, val_start, val_end, ps = 0, pe = 0, vs = 0, ve = 0;
            int has_colon = 0;

            css_skip_ws(css, len, &pos);
            if (pos >= len) break;
            if (css[pos] == '}') {
                pos++;
                break;
            }
            if (css[pos] == ';') {
                pos++;
                continue;
            }
            prop_start = pos;
            p = pos;
            while (p < len) {
                if (css[p] == '/' && p + 1 < len && css[p + 1] == '*') {
                    size_t q = p + 2;
                    while (q + 1 < len && !(css[q] == '*' && css[q + 1] == '/')) q++;
                    p = (q + 1 < len) ? q + 2 : len;
                    continue;
                }
                if (css[p] == '"' || css[p] == '\'') {
                    css_skip_quoted(css, len, &p);
                    continue;
                }
                if (css[p] == ':') {
                    has_colon = 1;
                    break;
                }
                if (css[p] == ';' || css[p] == '}') break;
                p++;
            }
            if (!has_colon) {
                if (p < len && css[p] == ';') pos = p + 1;
                else if (p < len) pos = p;
                else pos = len;
                continue;
            }
            prop_end = p;
            val_start = p + 1;
            p = val_start;
            {
                int par = 0;
                while (p < len) {
                    if (css[p] == '/' && p + 1 < len && css[p + 1] == '*') {
                        size_t q = p + 2;
                        while (q + 1 < len && !(css[q] == '*' && css[q + 1] == '/')) q++;
                        p = (q + 1 < len) ? q + 2 : len;
                        continue;
                    }
                    if (css[p] == '"' || css[p] == '\'') {
                        css_skip_quoted(css, len, &p);
                        continue;
                    }
                    if (css[p] == '(') par++;
                    else if (css[p] == ')' && par > 0) par--;
                    else if ((css[p] == ';' || css[p] == '}') && par == 0) break;
                    p++;
                }
            }
            val_end = p;
            if (p < len && css[p] == ';') pos = p + 1;
            else pos = p;

            css_trim(css, prop_start, prop_end, &ps, &pe);
            css_trim(css, val_start, val_end, &vs, &ve);
            if (pe <= ps || ve <= vs) continue;
            if (is_root) {
                if (collect_only && pe - ps > 2 && css[ps] == '-' && css[ps + 1] == '-')
                    (void)css_var_set(vars, css + ps, pe - ps, css + vs, ve - vs);
                continue;
            }
            if (collect_only) continue;
            {
                int kind = css_prop_kind(css + ps, pe - ps);
                yamd_rgba color;
                if (kind < 0) continue;
                if (!css_resolve_color(vars, css + vs, ve - vs, &color, 0)) continue;
                if (theme && css_apply_rule(theme, css + sel_start, sel_end - sel_start, kind,
                                            color))
                    applied++;
            }
        }
    }
    return applied;
}

int yamd_theme_apply_css(yamd_theme *theme, const char *css, size_t len) {
    css_vars vars;
    if (!theme || !css) return 0;
    memset(&vars, 0, sizeof vars);
    (void)css_apply_pass(NULL, css, len, &vars, 1);
    return css_apply_pass(theme, css, len, &vars, 0);
}

/* ---- Compatibility report (FR-UI-009) ---- */

static void css_compat_copy(char *dst, size_t cap, const char *src, size_t len) {
    size_t n = len;
    if (!dst || cap == 0) return;
    if (n >= cap) n = cap - 1;
    if (src && n > 0) memcpy(dst, src, n);
    dst[n] = '\0';
}

static void css_compat_copy_lower(char *dst, size_t cap, const char *src, size_t len) {
    size_t n = len, i;
    if (!dst || cap == 0) return;
    if (n >= cap) n = cap - 1;
    for (i = 0; src && i < n; i++) dst[i] = (char)css_ascii_lower((unsigned char)src[i]);
    dst[n] = '\0';
}

static int css_line_at(const char *s, size_t len, size_t pos) {
    size_t i, line = 1;
    size_t limit = pos < len ? pos : len;
    for (i = 0; i < limit; i++)
        if (s[i] == '\n') line++;
    return line > (size_t)INT_MAX ? INT_MAX : (int)line;
}

/* Records one not-applied detail: updates the per-reason counters on every
 * call, stores inline while capacity remains and counts overflow otherwise. */
static void css_compat_add_detail(yamd_theme_compat_report *out, const char *css, size_t len,
                                  size_t line_pos, yamd_theme_compat_reason reason,
                                  const char *sel, size_t sel_len,
                                  const char *prop, size_t prop_len,
                                  const char *val, size_t val_len) {
    yamd_theme_compat_item *it;
    if (!out || reason == YAMD_THEME_COMPAT_APPLIED) return;
    switch (reason) {
    case YAMD_THEME_COMPAT_UNSUPPORTED_SELECTOR: out->unsupported_selector_count++; break;
    case YAMD_THEME_COMPAT_UNSUPPORTED_PROPERTY: out->unsupported_property_count++; break;
    case YAMD_THEME_COMPAT_UNSUPPORTED_AT_RULE: out->at_rule_count++; break;
    case YAMD_THEME_COMPAT_INVALID_VALUE: out->invalid_value_count++; break;
    default: break;
    }
    if (out->item_count >= YAMD_THEME_COMPAT_REPORT_CAPACITY) {
        out->overflow_count++;
        return;
    }
    it = &out->items[out->item_count];
    memset(it, 0, sizeof *it);
    it->reason = reason;
    it->line = css_line_at(css, len, line_pos);
    while (sel_len > 0 && (sel[0] == ' ' || sel[0] == '\t' || sel[0] == '\r' || sel[0] == '\n')) {
        sel++;
        sel_len--;
    }
    while (sel_len > 0 && (sel[sel_len - 1] == ' ' || sel[sel_len - 1] == '\t' ||
                           sel[sel_len - 1] == '\r' || sel[sel_len - 1] == '\n'))
        sel_len--;
    css_compat_copy(it->selector, sizeof it->selector, sel, sel_len);
    css_compat_copy_lower(it->property, sizeof it->property, prop, prop_len);
    css_compat_copy(it->value, sizeof it->value, val, val_len);
    out->item_count++;
}

/* Skips and records one at-rule starting at `css[*pos] == '@'`. */
static void css_compat_analyze_at_rule(yamd_theme_compat_report *out, const char *css,
                                       size_t len, size_t *pos_io) {
    size_t at_start = *pos_io, after = at_start, h, par = 0, n, hs = 0, he = 0, ps = 0, pe = 0;
    int is_import;
    css_skip_at_rule(css, len, &after);
    if (after <= at_start) after = at_start + 1 < len ? at_start + 1 : len;

    h = at_start;
    while (h < after) {
        if (css[h] == '/' && h + 1 < after && css[h + 1] == '*') {
            size_t q = h + 2;
            while (q + 1 < after && !(css[q] == '*' && css[q + 1] == '/')) q++;
            h = (q + 1 < after) ? q + 2 : after;
            continue;
        }
        if (css[h] == '"' || css[h] == '\'') {
            size_t q = h;
            css_skip_quoted(css, after, &q);
            h = q;
            continue;
        }
        if (css[h] == '(') par++;
        else if (css[h] == ')' && par > 0) par--;
        else if ((css[h] == '{' || css[h] == ';') && par == 0) break;
        h++;
    }
    css_trim(css, at_start, h, &hs, &he);
    n = hs;
    while (n < he && (css[n] == '@' || (css[n] >= 'a' && css[n] <= 'z') ||
                      (css[n] >= 'A' && css[n] <= 'Z') || (css[n] >= '0' && css[n] <= '9') ||
                      css[n] == '-' || css[n] == '_'))
        n++;
    css_trim(css, n, he, &ps, &pe);
    is_import = (n - hs == 7 && css_ci_equal(css + hs, n - hs, "@import", 7));

    out->total_rules++;
    out->not_applied_rules++;
    if (is_import) out->import_count++;
    css_compat_add_detail(out, css, len, at_start, YAMD_THEME_COMPAT_UNSUPPORTED_AT_RULE,
                          css + hs, he - hs, css + hs, n - hs, css + ps, pe - ps);
    *pos_io = after;
}

/* Analyses the declarations of a style rule whose `{` has just been consumed
 * (`*pos_io` points just after `{`). Mirrors `css_apply_pass` token for token. */
static void css_compat_analyze_decls(yamd_theme_compat_report *out, const char *css, size_t len,
                                     size_t *pos_io, size_t sel_start, size_t sel_end,
                                     int is_root, css_vars *vars) {
    size_t pos = *pos_io;
    size_t rule_sel_len = sel_end - sel_start;
    int r_app = 0, r_na = 0, sel_miss = 0;

    while (pos < len) {
        size_t prop_start, prop_end, val_start, val_end, ps = 0, pe = 0, vs = 0, ve = 0;
        size_t p;
        int has_colon = 0;

        css_skip_ws(css, len, &pos);
        if (pos >= len) break;
        if (css[pos] == '}') {
            pos++;
            break;
        }
        if (css[pos] == ';') {
            pos++;
            continue;
        }
        prop_start = pos;
        p = pos;
        while (p < len) {
            if (css[p] == '/' && p + 1 < len && css[p + 1] == '*') {
                size_t q = p + 2;
                while (q + 1 < len && !(css[q] == '*' && css[q + 1] == '/')) q++;
                p = (q + 1 < len) ? q + 2 : len;
                continue;
            }
            if (css[p] == '"' || css[p] == '\'') {
                css_skip_quoted(css, len, &p);
                continue;
            }
            if (css[p] == ':') {
                has_colon = 1;
                break;
            }
            if (css[p] == ';' || css[p] == '}') break;
            p++;
        }
        if (!has_colon) {
            if (p < len && css[p] == ';') pos = p + 1;
            else if (p < len) pos = p;
            else pos = len;
            continue;
        }
        prop_end = p;
        val_start = p + 1;
        p = val_start;
        {
            int par = 0;
            while (p < len) {
                if (css[p] == '/' && p + 1 < len && css[p + 1] == '*') {
                    size_t q = p + 2;
                    while (q + 1 < len && !(css[q] == '*' && css[q + 1] == '/')) q++;
                    p = (q + 1 < len) ? q + 2 : len;
                    continue;
                }
                if (css[p] == '"' || css[p] == '\'') {
                    css_skip_quoted(css, len, &p);
                    continue;
                }
                if (css[p] == '(') par++;
                else if (css[p] == ')' && par > 0) par--;
                else if ((css[p] == ';' || css[p] == '}') && par == 0) break;
                p++;
            }
        }
        val_end = p;
        if (p < len && css[p] == ';') pos = p + 1;
        else pos = p;

        css_trim(css, prop_start, prop_end, &ps, &pe);
        css_trim(css, val_start, val_end, &vs, &ve);
        if (pe <= ps || ve <= vs) continue;

        out->total_declarations++;

        if (is_root) {
            if (pe - ps > 2 && css[ps] == '-' && css[ps + 1] == '-') {
                if (css_var_set(vars, css + ps, pe - ps, css + vs, ve - vs)) {
                    out->applied_declarations++;
                    r_app++;
                } else {
                    out->not_applied_declarations++;
                    r_na++;
                    css_compat_add_detail(out, css, len, prop_start,
                                          YAMD_THEME_COMPAT_INVALID_VALUE,
                                          css + sel_start, rule_sel_len, css + ps, pe - ps,
                                          css + vs, ve - vs);
                }
            } else {
                out->not_applied_declarations++;
                r_na++;
                css_compat_add_detail(out, css, len, prop_start,
                                      YAMD_THEME_COMPAT_UNSUPPORTED_SELECTOR,
                                      css + sel_start, rule_sel_len, css + ps, pe - ps,
                                      css + vs, ve - vs);
            }
            continue;
        }

        {
            int kind = css_prop_kind(css + ps, pe - ps);
            if (kind < 0) {
                out->not_applied_declarations++;
                r_na++;
                css_compat_add_detail(out, css, len, prop_start,
                                      YAMD_THEME_COMPAT_UNSUPPORTED_PROPERTY,
                                      css + sel_start, rule_sel_len, css + ps, pe - ps,
                                      css + vs, ve - vs);
            } else {
                size_t sub_pos = 0;
                int matched = 0, unmatched = 0;
                for (;;) {
                    size_t ss = 0, se = 0, ts = 0, te = 0;
                    int token;
                    if (!css_next_subselector(css + sel_start, rule_sel_len, &sub_pos, &ss, &se))
                        break;
                    token = css_selector_token(css + sel_start + ss, se - ss, kind);
                    if (token >= 0 && token < YAMD_THEME_TOKEN_COUNT) {
                        matched = 1;
                    } else {
                        unmatched++;
                        css_trim(css, sel_start + ss, sel_start + se, &ts, &te);
                        css_compat_add_detail(out, css, len, sel_start + ss,
                                              YAMD_THEME_COMPAT_UNSUPPORTED_SELECTOR,
                                              css + ts, te - ts, css + ps, pe - ps,
                                              css + vs, ve - vs);
                    }
                }
                if (unmatched > 0) sel_miss = 1;
                {
                    yamd_rgba color;
                    int color_ok = css_resolve_color(vars, css + vs, ve - vs, &color, 0);
                    if (matched && color_ok) {
                        out->applied_declarations++;
                        r_app++;
                    } else {
                        out->not_applied_declarations++;
                        r_na++;
                        if (!color_ok && matched) {
                            css_compat_add_detail(out, css, len, prop_start,
                                                  YAMD_THEME_COMPAT_INVALID_VALUE,
                                                  css + sel_start, rule_sel_len,
                                                  css + ps, pe - ps, css + vs, ve - vs);
                        }
                    }
                }
            }
        }
    }

    *pos_io = pos;
    if (r_app > 0) {
        if (r_na == 0 && !sel_miss) out->applied_rules++;
        else out->partial_rules++;
    } else {
        out->not_applied_rules++;
    }
}

void yamd_theme_compat_report_init(yamd_theme_compat_report *r) {
    if (r) memset(r, 0, sizeof *r);
}

int yamd_theme_analyze_css(const char *css, size_t len, yamd_theme_compat_report *out) {
    css_vars vars;
    size_t pos = 0;
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!css) return 0;

    /* Reuse the importer's own pass 1 so `var()` resolves against the exact
     * same `:root` custom property table as `yamd_theme_apply_css`. */
    memset(&vars, 0, sizeof vars);
    (void)css_apply_pass(NULL, css, len, &vars, 1);

    while (pos < len) {
        size_t sel_start, sel_end, p;
        int is_root, found = 0;

        css_skip_ws(css, len, &pos);
        if (pos >= len) break;
        if (css[pos] == '}') {
            pos++;
            continue;
        }
        if (css[pos] == '@') {
            css_compat_analyze_at_rule(out, css, len, &pos);
            continue;
        }
        sel_start = pos;
        p = pos;
        while (p < len) {
            if (css[p] == '/' && p + 1 < len && css[p + 1] == '*') {
                size_t q = p + 2;
                while (q + 1 < len && !(css[q] == '*' && css[q + 1] == '/')) q++;
                p = (q + 1 < len) ? q + 2 : len;
                continue;
            }
            if (css[p] == '"' || css[p] == '\'') {
                css_skip_quoted(css, len, &p);
                continue;
            }
            if (css[p] == '{') {
                found = 1;
                break;
            }
            if (css[p] == '}' || css[p] == ';') break;
            p++;
        }
        if (!found) {
            if (p < len && css[p] == '}') pos = p;
            else if (p < len) pos = p + 1;
            else pos = len;
            continue;
        }
        sel_end = p;
        pos = p + 1;
        is_root = css_selector_is_root(css + sel_start, sel_end - sel_start);
        out->total_rules++;
        css_compat_analyze_decls(out, css, len, &pos, sel_start, sel_end, is_root, &vars);
    }
    return 1;
}

typedef struct css_fmt_writer {
    char *buf;
    size_t cap;
    size_t len;
} css_fmt_writer;

static void css_fmt_nputs(css_fmt_writer *w, const char *s, size_t max_len) {
    size_t i = 0;
    if (!w || !s) return;
    for (i = 0; i < max_len && s[i] != '\0'; i++) {
        size_t idx = w->len + i;
        if (w->buf && w->cap > 0 && idx < w->cap - 1) w->buf[idx] = s[i];
    }
    w->len += i;
}

static void css_fmt_puts(css_fmt_writer *w, const char *s) {
    if (s) css_fmt_nputs(w, s, strlen(s));
}

static void css_fmt_int(css_fmt_writer *w, int value) {
    char tmp[32];
    snprintf(tmp, sizeof tmp, "%d", value);
    css_fmt_puts(w, tmp);
}

int yamd_theme_compat_report_format(const yamd_theme_compat_report *r, char *buf,
                                    size_t cap) {
    css_fmt_writer w;
    int n, i;
    w.buf = buf;
    w.cap = cap;
    w.len = 0;
    if (!r) {
        if (buf && cap > 0) buf[0] = '\0';
        return 0;
    }
    if (!buf) return 0;

    css_fmt_puts(&w, "Theme CSS compatibility report\nRules: total=");
    css_fmt_int(&w, r->total_rules);
    css_fmt_puts(&w, " applied=");
    css_fmt_int(&w, r->applied_rules);
    css_fmt_puts(&w, " partial=");
    css_fmt_int(&w, r->partial_rules);
    css_fmt_puts(&w, " not_applied=");
    css_fmt_int(&w, r->not_applied_rules);
    css_fmt_puts(&w, "\nDeclarations: total=");
    css_fmt_int(&w, r->total_declarations);
    css_fmt_puts(&w, " applied=");
    css_fmt_int(&w, r->applied_declarations);
    css_fmt_puts(&w, " not_applied=");
    css_fmt_int(&w, r->not_applied_declarations);
    css_fmt_puts(&w, "\nAt-rules skipped: ");
    css_fmt_int(&w, r->at_rule_count);
    css_fmt_puts(&w, " (imports ignored: ");
    css_fmt_int(&w, r->import_count);
    css_fmt_puts(&w, ")\nDetails: stored=");
    css_fmt_int(&w, r->item_count);
    css_fmt_puts(&w, " overflow=");
    css_fmt_int(&w, r->overflow_count);
    css_fmt_puts(&w, " (selector=");
    css_fmt_int(&w, r->unsupported_selector_count);
    css_fmt_puts(&w, " property=");
    css_fmt_int(&w, r->unsupported_property_count);
    css_fmt_puts(&w, " value=");
    css_fmt_int(&w, r->invalid_value_count);
    css_fmt_puts(&w, " at-rule=");
    css_fmt_int(&w, r->at_rule_count);
    css_fmt_puts(&w, ")\n");

    n = r->item_count;
    if (n < 0) n = 0;
    if (n > YAMD_THEME_COMPAT_REPORT_CAPACITY) n = YAMD_THEME_COMPAT_REPORT_CAPACITY;
    for (i = 0; i < n; i++) {
        const yamd_theme_compat_item *it = &r->items[i];
        css_fmt_puts(&w, "- [line ");
        css_fmt_int(&w, it->line);
        css_fmt_puts(&w, "] ");
        switch (it->reason) {
        case YAMD_THEME_COMPAT_UNSUPPORTED_SELECTOR:
            css_fmt_puts(&w, "unsupported selector: ");
            css_fmt_nputs(&w, it->selector, sizeof it->selector);
            css_fmt_puts(&w, " (property: ");
            css_fmt_nputs(&w, it->property, sizeof it->property);
            css_fmt_puts(&w, ")");
            break;
        case YAMD_THEME_COMPAT_UNSUPPORTED_PROPERTY:
            css_fmt_puts(&w, "unsupported property: ");
            css_fmt_nputs(&w, it->property, sizeof it->property);
            css_fmt_puts(&w, " (selector: ");
            css_fmt_nputs(&w, it->selector, sizeof it->selector);
            css_fmt_puts(&w, ")");
            break;
        case YAMD_THEME_COMPAT_UNSUPPORTED_AT_RULE:
            css_fmt_puts(&w, "unsupported at-rule: ");
            css_fmt_nputs(&w, it->property, sizeof it->property);
            css_fmt_puts(&w, " (selector: ");
            css_fmt_nputs(&w, it->selector, sizeof it->selector);
            css_fmt_puts(&w, ")");
            break;
        case YAMD_THEME_COMPAT_INVALID_VALUE:
            css_fmt_puts(&w, "invalid value: ");
            css_fmt_nputs(&w, it->value, sizeof it->value);
            css_fmt_puts(&w, " (property: ");
            css_fmt_nputs(&w, it->property, sizeof it->property);
            css_fmt_puts(&w, ", selector: ");
            css_fmt_nputs(&w, it->selector, sizeof it->selector);
            css_fmt_puts(&w, ")");
            break;
        default:
            css_fmt_puts(&w, "detail: ");
            css_fmt_nputs(&w, it->property, sizeof it->property);
            break;
        }
        css_fmt_puts(&w, "\n");
    }
    if (r->overflow_count > 0) {
        css_fmt_puts(&w, "- ... and ");
        css_fmt_int(&w, r->overflow_count);
        css_fmt_puts(&w, " more unapplied detail(s) omitted at capacity\n");
    }

    if (cap > 0) {
        size_t last = w.len < cap - 1 ? w.len : cap - 1;
        buf[last] = '\0';
    }
    return w.len > (size_t)INT_MAX ? INT_MAX : (int)w.len;
}

static int css_read_file(const char *path, char **out, size_t *out_len) {
    FILE *f;
    long size;
    char *buf;
    size_t got;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (!path || !path[0]) return -1;
    f = yamd_path_fopen(path, "rb");
    if (!f) return -1;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return -1;
    }
    size = ftell(f);
    if (size < 0 || size > 4 * 1024 * 1024) {
        fclose(f);
        return -1;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return -1;
    }
    buf = (char *)malloc((size_t)size + 1);
    if (!buf) {
        fclose(f);
        return -1;
    }
    got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    buf[got] = '\0';
    *out = buf;
    *out_len = got;
    return 0;
}

int yamd_theme_apply_file(yamd_theme *theme, const char *path) {
    char *buf = NULL;
    size_t len = 0;
    int applied;
    if (!theme) return -1;
    if (css_read_file(path, &buf, &len) != 0) return -1;
    applied = yamd_theme_apply_css(theme, buf, len);
    free(buf);
    return applied;
}

const char *yamd_theme_default_name(yamd_theme_kind kind) {
    return kind == YAMD_THEME_DARK ? "night" : "github";
}

static int css_safe_theme_name(const char *name) {
    const char *p;
    if (!name || !name[0] || strlen(name) >= 64) return 0;
    for (p = name; *p; p++) {
        if (*p == '/' || *p == '\\' || *p == ':') return 0;
    }
    if (strstr(name, "..")) return 0;
    return 1;
}

int yamd_theme_load_cascade(yamd_theme *theme, const char *themes_dir,
                            const char *theme_name) {
    char path[1400];
    const char *name;
    int total = 0, n;

    if (!theme || !themes_dir || !themes_dir[0]) return 0;
    {
        yamd_path_stat_info dir_st;
        /* A missing themes directory makes all three CSS file reads fail; one
         * directory stat avoids three file-open round trips on every open. */
        if (yamd_path_stat(themes_dir, &dir_st) != 0 || !dir_st.is_dir) return 0;
    }
    if (theme_name && theme_name[0]) {
        if (!css_safe_theme_name(theme_name)) return 0;
        name = theme_name;
    } else {
        name = yamd_theme_default_name(theme->kind);
    }
    snprintf(path, sizeof path, "%s/%s.css", themes_dir, name);
    n = yamd_theme_apply_file(theme, path);
    if (n > 0) total += n;
    snprintf(path, sizeof path, "%s/base.user.css", themes_dir);
    n = yamd_theme_apply_file(theme, path);
    if (n > 0) total += n;
    snprintf(path, sizeof path, "%s/%s.user.css", themes_dir, name);
    n = yamd_theme_apply_file(theme, path);
    if (n > 0) total += n;
    return total;
}

int yamd_theme_read_cascade(const char *themes_dir, const char *theme_name, char **out,
                            size_t *out_len) {
    char path[1400];
    char *acc = NULL;
    size_t acc_len = 0, acc_cap = 0;
    int found = 0, i;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (!out || !out_len || !themes_dir || !themes_dir[0]) return 0;
    if (!css_safe_theme_name(theme_name)) return 0;
    for (i = 0; i < 3; i++) {
        char *buf = NULL;
        size_t len = 0;
        if (i == 1)
            snprintf(path, sizeof path, "%s/base.user.css", themes_dir);
        else if (i == 0)
            snprintf(path, sizeof path, "%s/%s.css", themes_dir, theme_name);
        else
            snprintf(path, sizeof path, "%s/%s.user.css", themes_dir, theme_name);
        if (css_read_file(path, &buf, &len) != 0) continue;
        found = 1;
        if (acc_len + len + 2 > acc_cap) {
            size_t want = acc_len + len + 2;
            size_t cap = acc_cap ? acc_cap : 256;
            char *grown;
            while (cap < want) cap *= 2;
            grown = (char *)realloc(acc, cap);
            if (!grown) {
                free(buf);
                free(acc);
                *out = NULL;
                *out_len = 0;
                return 0;
            }
            acc = grown;
            acc_cap = cap;
        }
        if (!acc || (len > 0 && !buf) || acc_len + len + 1 >= acc_cap) {
            free(buf);
            free(acc);
            *out = NULL;
            *out_len = 0;
            return 0;
        }
        if (acc_len > 0) acc[acc_len++] = '\n';
        if (len > 0) memcpy(acc + acc_len, buf, len);
        acc_len += len;
        acc[acc_len] = '\0';
        free(buf);
    }
    if (!found) {
        free(acc);
        return 0;
    }
    if (!acc) {
        acc = (char *)malloc(1);
        if (!acc) return 0;
        acc[0] = '\0';
    }
    *out = acc;
    *out_len = acc_len;
    return 1;
}

int yamd_theme_dir_from_config(const char *config_path, char *out, size_t cap) {
    const char *slash = NULL, *p;
    size_t n;
    if (!config_path || !config_path[0] || !out || cap == 0) return 0;
    for (p = config_path; *p; p++)
        if (*p == '/' || *p == '\\') slash = p;
    if (!slash) {
        if (cap < 9) return 0;
        snprintf(out, cap, "./themes");
        return 1;
    }
    n = (size_t)(slash - config_path);
    if (n + 8 >= cap) return 0;
    memcpy(out, config_path, n);
    if (n == 0) {
        if (cap < 9) return 0;
        snprintf(out, cap, "/themes");
        return 1;
    }
    memcpy(out + n, "/themes", 8);
    return 1;
}
