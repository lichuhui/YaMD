/* Spell checking (FR-FIND-005): Hunspell `.aff`/`.dic` dictionaries.
 *
 * The reader keeps the common Hunspell subset desktop dictionaries use:
 * PFX/SFX affix rules (strip, add, condition, cross product), single, long and
 * numeric flags, and the `.dic` word list. Compound rules are not expanded.
 * Words are ASCII Latin only, so Chinese and Japanese text is never flagged.
 * A learned word is kept in memory and appended to the user's learned list.
 */
#ifndef YAMD_SERVICE_SPELL_H
#define YAMD_SERVICE_SPELL_H

#include <stddef.h>

struct yamd_md_document;

typedef struct yamd_spell yamd_spell;

typedef struct yamd_spell_range {
    size_t start;
    size_t end;
} yamd_spell_range;

typedef struct yamd_spell_ranges {
    yamd_spell_range *items;
    size_t count;
    size_t cap;
} yamd_spell_ranges;

typedef struct yamd_spell_suggestions {
    int count;
    char words[6][64];
} yamd_spell_suggestions;

yamd_spell *yamd_spell_new(void);
void yamd_spell_free(yamd_spell *spell);

/* Loads `dic_path` and the sibling `.aff` (replacing the extension), then the
 * learned words from `learned_path` when it exists. Returns 1 on success, 0 on
 * failure with a message in `err`. A failed load leaves the checker empty. */
int yamd_spell_load(yamd_spell *spell, const char *dic_path, const char *learned_path,
                    char *err, size_t err_cap);
int yamd_spell_loaded(const yamd_spell *spell);
/* The dictionary path given to the last successful load, "" when none. */
const char *yamd_spell_dictionary_path(const yamd_spell *spell);

/* Whether `word[0..len)` is in the dictionary or has been learned. Non-ASCII
 * words are treated as correct (out of scope for this checker). */
int yamd_spell_check(const yamd_spell *spell, const char *word, size_t len);
int yamd_spell_learn(yamd_spell *spell, const char *word, size_t len);
void yamd_spell_suggest(const yamd_spell *spell, const char *word, size_t len,
                        yamd_spell_suggestions *out);

/* Finds the misspelled word spans in plain text. */
int yamd_spell_check_text(const yamd_spell *spell, const char *text, size_t len,
                          yamd_spell_ranges *out);
/* Finds misspelled spans in visible Markdown text, skipping code, formulas,
 * HTML, front matter, URLs and image labels. `md` is the parse of `text`. */
int yamd_spell_check_markdown(const yamd_spell *spell, struct yamd_md_document *md,
                              const char *text, size_t len, yamd_spell_ranges *out);
void yamd_spell_ranges_free(yamd_spell_ranges *ranges);

/* The misspelled word under `offset` in `text`, if any. Returns 1 with the
 * token's byte range in `start`/`end`. */
int yamd_spell_word_at(const yamd_spell *spell, const char *text, size_t len, size_t offset,
                       size_t *start, size_t *end);

#endif /* YAMD_SERVICE_SPELL_H */
