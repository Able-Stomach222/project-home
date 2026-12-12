/* SPDX-License-Identifier: GPL-3.0-or-later */
/* u2t_check: the player's own theme checks (ui2_themes.c), run on a folder from a PC. Same code, so a theme that passes here is not refused on the Disc.
 * build: see u2pack.py (it builds this on first use).   usage: u2t_check <theme folder>   exit 0 = fine, 1 = refused (reason on stdout) */
#include "ui2_themes.h"
#include <stdio.h>
#include <string.h>
#include <dirent.h>
const char *u2t_host_dir = "";
int main(int argc, char **argv){
    if(argc < 2){ fprintf(stderr, "usage: u2t_check <theme folder>\n"); return 2; }
    char path[400]; snprintf(path, sizeof path, "%s", argv[1]); size_t n = strlen(path); while(n > 1 && path[n - 1] == '/') path[--n] = 0;
    char *sl = strrchr(path, '/'); static char parent[400]; const char *id;
    if(sl){ *sl = 0; snprintf(parent, sizeof parent, "%s", path[0] ? path : "/"); id = sl + 1; } else { snprintf(parent, sizeof parent, "."); id = path; }
    u2t_host_dir = parent; u2_theme_t t;
    if(u2t_load(id, &t) != 0 || u2t_audit(id) != 0){ printf("REFUSED: %s\n", u2t_err()); return 1; }
    int pages = 0; { char dp[480]; snprintf(dp, sizeof dp, "%s/%s", parent, id); DIR *d = opendir(dp); struct dirent *e; while(d && (e = readdir(d))) if(!strncmp(e->d_name, "font_", 5)) pages++; if(d) closedir(d); }
    if(pages && !t.font_license[0]) printf("WARNING: this theme carries a font (%d glyph pages) but theme.json has no font.license. Baked letters redistribute the font: name its licence (OFL-1.1, CC0, own work ...) or remove the font.\n", pages);
    printf("OK: %s (format_version %d)\n", t.name, t.ver); return 0;
}
