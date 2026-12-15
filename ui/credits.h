/* SPDX-License-Identifier: GPL-3.0-or-later */
/* credits.h - the ONE rule for splitting an artist credit into its artists. Every list, count and artist page uses it (musicdb.c,
 * ui2.c, ui2_dev.c), so they cannot disagree about who is credited on a song.
 *
 * Separators:  ";"  and the words  feat.  feat  ft.  ft  featuring  (after a space, or after "(" / "[" ).
 * A comma is NOT a separator: it is too common inside one artist's name ("Tyler, The Creator", "Earth, Wind & Fire").
 * "&", "/", "x", "and" are not separators either ("Simon & Garfunkel", "AC/DC"). Tags that carry several artists store them
 * as repeated ARTIST entries, which the tag readers join with "; " before they get here.
 * Examples:  "A; B" -> A, B     "A feat. B" -> A, B     "A (feat. B; C)" -> A, B, C     "Tyler, The Creator" -> one artist */
#ifndef CREDITS_H
#define CREDITS_H
#include <string.h>
#include <strings.h>
#include <stddef.h>

static inline int cr_kw(const char *raw, const char *p){   /* length of a feat-word at p (0 = none); only after a space, "(" or "[", never at the very start */
    static const char *const K[] = { "featuring", "feat.", "feat", "ft.", "ft" };
    if(p == raw || !(p[-1] == ' ' || p[-1] == '(' || p[-1] == '[')) return 0;
    for(unsigned i = 0; i < sizeof K / sizeof K[0]; i++){ size_t n = strlen(K[i]); if(!strncasecmp(p, K[i], n) && p[n] == ' ') return (int)n; }
    return 0;
}
/* Split `raw` into tokens of at most N-1 bytes (toks[i] = char[N]); returns how many (at most cap). toks == NULL only counts. */
static inline int cr_split(const char *raw, char *toks, int cap, int N){
    int n = 0; const char *p = raw, *start = raw; if(!raw) return 0;
    for(;;){
        int kw = (*p && *p != ';') ? cr_kw(raw, p) : 0, end = (*p == 0 || *p == ';' || kw);
        if(end){
            const char *s = start, *e = p;
            while(s < e && (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n' || *s == '(' || *s == '[')) s++;
            while(e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n' || e[-1] == '(' || e[-1] == '[')) e--;
            if(n > 0 || start != raw){   /* a closing bracket that belongs to a "(feat. X)" wrapper, not to the name */
                if(e > s && e[-1] == ')' && !memchr(s, '(', (size_t)(e - s))) e--;
                if(e > s && e[-1] == ']' && !memchr(s, '[', (size_t)(e - s))) e--;
                while(e > s && e[-1] == ' ') e--;
            }
            if(e > s){ if(toks){ size_t L = (size_t)(e - s); if(L > (size_t)N - 1) L = (size_t)N - 1; memcpy(toks + (size_t)n * N, s, L); toks[(size_t)n * N + L] = 0; } n++; if(n >= cap) return n; }
            if(*p == 0) break;
            p += kw ? kw : 1; start = p; continue;
        }
        p++;
    }
    return n;
}
/* True if `name` is one of the artists credited in `raw` (case-insensitive). */
static inline int cr_has(const char *raw, const char *name){
    if(!raw || !name || !name[0]) return 0;
    char t[24][128]; int n = cr_split(raw, &t[0][0], 24, 128), many = 0;
    if(n >= 24) many = 1;
    for(int i = 0; i < n; i++) if(!strcasecmp(t[i], name)) return 1;
    (void)many; return 0;
}
#endif
