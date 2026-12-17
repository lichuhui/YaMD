/* Syntax highlighting (FR-CODE-002/009, docs/06 §6.5.7).
 *
 * The engine is lexical: a language is described by data - keywords,
 * literals, type names, line and block comment markers, quote characters and a
 * handful of scanner flags - and one scanner walks a line from left to right,
 * carrying a small state across lines (block comment, triple-quoted or
 * template string, markup tag). The built-in languages are rows of that same
 * data; a user grammar in the configuration directory is parsed into the same
 * shape and registered beside them.
 *
 * Three callers use it:
 *   - the layout asks for the spans of each line of a fenced code block and
 *     turns them into runs whose theme token follows the span's kind;
 *   - an editing session keeps one cached token list and end state per line, so
 *     an edit re-scans from the edited line until the state it leaves behind
 *     matches the state the old text left there (FR-CODE-009);
 *   - tests and tools tokenize whole texts or single lines directly.
 */
#ifndef YAMD_CORE_SYNTAX_H
#define YAMD_CORE_SYNTAX_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum yamd_syntax_kind {
    YAMD_SYNTAX_TEXT = 0,
    YAMD_SYNTAX_COMMENT,
    YAMD_SYNTAX_KEYWORD,
    YAMD_SYNTAX_STRING,
    YAMD_SYNTAX_NUMBER,
    YAMD_SYNTAX_LITERAL,
    YAMD_SYNTAX_TYPE
} yamd_syntax_kind;

typedef struct yamd_syntax_definition yamd_syntax_definition;

/* One coloured span, a byte range of the line or text it came from. Spans of a
 * line tile the whole line in order, adjacent spans always have different
 * kinds, and a span's kind is never anything outside yamd_syntax_kind. */
typedef struct yamd_syntax_span {
    size_t start;
    size_t len;
    yamd_syntax_kind kind;
} yamd_syntax_span;

typedef struct yamd_syntax_tokens {
    yamd_syntax_span *items;
    int count;
    int cap;
} yamd_syntax_tokens;

/* The state a line inherits from the lines above it and leaves for the lines
 * below it. Two equal states mean every following line would start exactly as
 * it did before, which is when incremental re-scanning can stop. */
typedef struct yamd_syntax_state {
    unsigned block_comment; /* inside a block comment: nesting depth (>= 1) */
    unsigned triple;        /* 1: in """...""", 2: in '''...''' */
    unsigned quote;         /* active multiline string quote byte, or 0 */
    unsigned in_tag;        /* markup: inside <...> */
    unsigned tag_name;      /* markup: still reading the tag name */
    int depth;              /* net bracket nesting {} [] () */
    /* Deeper lexing: an HTML <script>/<style> body is scanned by the JS/CSS
     * definition, a JavaScript template literal or a Python f-string scans
     * its interpolation as code, and a nested block comment counts how many
     * openers are still unmatched. */
    unsigned embed;         /* 0 none, 1 script JS, 2 style CSS, 3 script plain,
                             * 4 style plain */
    unsigned tag_embed;     /* embed kind a start tag will enter after `>` */
    unsigned tag_attr_type; /* markup: the next quoted value is a `type` attr */
    unsigned tag_mime;      /* markup: the tag's type attr names an unsupported
                             * MIME type, so its body stays plain text */
    unsigned template_depth; /* > 0 while scanning an interpolation body */
    /* Interpolated text kind while template_depth == 0: 0 none (JS template
     * uses quote == '`' + the template flag), 1 Python f-string (quote is the
     * delimiter), 2 Python triple-quoted f-string, 3 Ruby #{...} string. */
    unsigned fstring;
    /* Saved outer states for nested interpolated strings / templates. */
    unsigned template_stack[8];
    unsigned quote_stack[8];
    unsigned fstring_stack[8];
    unsigned template_stack_n;
} yamd_syntax_state;

void yamd_syntax_tokens_init(yamd_syntax_tokens *tokens);
void yamd_syntax_tokens_free(yamd_syntax_tokens *tokens);
void yamd_syntax_state_init(yamd_syntax_state *state);

/* ---- language registry ------------------------------------------------- */

/* Finds a language by canonical name or alias, ASCII case-insensitively. The
 * info string of a fence is accepted as-is: only the first whitespace-delimited
 * word is looked at ("python" in "python title=x"). User definitions loaded
 * with yamd_syntax_define/load_file/load_dir take precedence over built-ins.
 * Returns NULL when the name is not known. */
const yamd_syntax_definition *yamd_syntax_lookup(const char *name, size_t len);

/* Built-in canonical languages, in table order. */
int yamd_syntax_language_count(void);
const yamd_syntax_definition *yamd_syntax_language(int index);

/* Every built-in recognized name: each canonical name and each alias, once.
 * Used by the language-completion list and by TC-CODE-003.
 * `yamd_syntax_alias` copies the `index`-th name into `out` (NUL terminated)
 * and returns 1; 0 when the index is out of range or the buffer is too small. */
int yamd_syntax_alias_count(void);
int yamd_syntax_alias(int index, char *out, size_t cap);

const char *yamd_syntax_name(const yamd_syntax_definition *def);
/* True for the plain-text language whose blocks are intentionally left one
 * uncoloured run. */
int yamd_syntax_is_plain(const yamd_syntax_definition *def);

/* ---- user grammar definitions (FR-EXT-001, docs/04 §4.11.3) ------------- */

/* Parses one definition from memory. The format is line-oriented, `key: value`
 * or `key = value`, blank lines and lines starting with `#` ignored:
 *
 *   name: mylang
 *   alias: ml, my-lang
 *   extends: c
 *   keyword: let fn return
 *   literal: true false
 *   type: int string
 *   line_comment: //
 *   block_comment: / *  (two tokens: start end; * and / joined without space)
 *   flags: ci triple backtick prop_colon php_tag hash_word template nested_comment fstring
 *
 * `keyword`/`literal`/`type`/`alias` may repeat. `extends` copies the fields
 * of a known language before this definition's own fields are applied.
 * Returns the registered definition, or NULL when the text has no `name` or
 * allocation fails. The definition stays valid until yamd_syntax_clear_user. */
const yamd_syntax_definition *yamd_syntax_define(const char *text, size_t len);

/* Reads a UTF-8 grammar file and registers its definition. */
const yamd_syntax_definition *yamd_syntax_load_file(const char *path);

/* Registers every `*.lang` file in `dir` (non-recursive, sorted by name).
 * Missing directories return 0 without error; otherwise the number of files
 * loaded is returned. */
int yamd_syntax_load_dir(const char *dir);

/* Forgets and frees all user definitions; built-ins stay. */
void yamd_syntax_clear_user(void);

/* ---- scanning ---------------------------------------------------------- */

/* Scans one line (without its line terminator). `state` is the state at the
 * line's start on entry and the state at its end on return. `out` is cleared
 * and receives spans covering [0, len) in order. Returns 0 on success, -1 on
 * allocation failure. */
int yamd_syntax_scan_line(const yamd_syntax_definition *def, const char *line, size_t len,
                          yamd_syntax_state *state, yamd_syntax_tokens *out);

/* Scans a whole text. Line terminators are emitted as plain TEXT spans so the
 * result covers [0, len). Returns 0 on success, -1 on allocation failure. */
int yamd_syntax_highlight(const yamd_syntax_definition *def, const char *text, size_t len,
                          yamd_syntax_tokens *out);

/* ---- incremental session (FR-CODE-009, TC-CODE-004) --------------------- */

typedef struct yamd_syntax_session yamd_syntax_session;

yamd_syntax_session *yamd_syntax_session_new(const yamd_syntax_definition *def);
void yamd_syntax_session_free(yamd_syntax_session *session);

/* Replaces the text and highlights every line. Returns 0 on success. */
int yamd_syntax_session_set_text(yamd_syntax_session *session, const char *text, size_t len);

/* The chunked form of set_text: `begin` takes the text and splits it into
 * lines without scanning any, `scan_some` scans up to `max_lines` lines from
 * where the previous chunk stopped (the worker checks its cancellation flag
 * between chunks), and `complete` says whether every line has tokens. A
 * session built this way can still be handed to yamd_syntax_session_update:
 * lines before the edit keep what was scanned and the unscanned tail is
 * scanned in the same pass. */
int yamd_syntax_session_begin(yamd_syntax_session *session, const char *text, size_t len);
int yamd_syntax_session_scan_some(yamd_syntax_session *session, int max_lines, int *scanned);
int yamd_syntax_session_complete(const yamd_syntax_session *session);

/* Tells the session that the text was edited starting at `changed_line`
 * (0-based; the line containing the first changed byte). Lines before it keep
 * their cached tokens. Scanning starts at `changed_line` and stops after the
 * first line whose new end state equals the end state cached for that line, so
 * a balanced brace or a closed comment only re-scans the lines under its
 * effect. `rescanned` receives how many lines were scanned, or NULL. Returns 0
 * on success, -1 on allocation failure. */
int yamd_syntax_session_update(yamd_syntax_session *session, const char *text, size_t len,
                               int changed_line, int *rescanned);

int yamd_syntax_session_line_count(const yamd_syntax_session *session);
int yamd_syntax_session_last_scanned(const yamd_syntax_session *session);
/* Cached tokens of one line (empty when the line is empty or out of range). */
const yamd_syntax_span *yamd_syntax_session_spans(const yamd_syntax_session *session, int line,
                                                  int *count);
const char *yamd_syntax_session_text(const yamd_syntax_session *session, size_t *len);
/* True when the session was built for `def` and its text is byte-for-byte
 * `text[0, len)`. The layout asks this before trusting a cached session. */
int yamd_syntax_session_matches(const yamd_syntax_session *session,
                                const yamd_syntax_definition *def, const char *text, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_CORE_SYNTAX_H */
