#include "pad_text.h"
#include "pad_text_table.h"
#include <ctype.h>
#include <string.h>
const char* const* pad_text = TABLE[0].text;
static int same(const char* a, const char* b, int whole)
{
    for (;; ++a, ++b) {
        const char x = *a == '_' ? '-' : (char)tolower((unsigned char)*a), y = *b == '_' ? '-' : (char)tolower((unsigned char)*b);
        if (!whole && (!x || x == '-') && (!y || y == '-')) return 1;
        if (x != y) return 0;
        if (!x) return 1;
    }
}
void pad_text_language(const char* code)
{
    if (code) for (int whole = 1; whole >= 0; --whole) for (int i = 0; i < (int)(sizeof TABLE / sizeof *TABLE); ++i)
        if (same(TABLE[i].code, code, whole)) { pad_text = TABLE[i].text; return; }
    pad_text = TABLE[0].text;
}
