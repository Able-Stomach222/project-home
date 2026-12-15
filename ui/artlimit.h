/* SPDX-License-Identifier: GPL-3.0-or-later */
/* artlimit.h - refuse oversized cover art BEFORE the decoder is started: reads only the picture's own header
 * (FLAC PICTURE width/height, ID3v2 APIC image header, or a sidecar JPEG/PNG header), never the pixels.
 * art_oversize(path) returns 1 when either side is over ART_MAX_SIDE, 0 otherwise (also when unsure). */
#ifndef ARTLIMIT_H
#define ARTLIMIT_H
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <sys/types.h>
#ifndef ART_MAX_SIDE
#define ART_MAX_SIDE 2500
#endif
static int al_at(FILE *f, off_t o, unsigned char *b, size_t n){ return fseeko(f, o, SEEK_SET) == 0 && fread(b, 1, n, f) == n; }
/* JPEG/PNG header at offset o (img_end = end of the picture bytes): width/height or 0 */
static int al_dims(FILE *f, off_t o, off_t img_end, uint32_t *w, uint32_t *h){
    unsigned char b[32];
    if(!al_at(f, o, b, 24)) return 0;
    if(memcmp(b, "\x89PNG\r\n\x1a\n", 8) == 0){ *w = ((uint32_t)b[16]<<24)|(b[17]<<16)|(b[18]<<8)|b[19]; *h = ((uint32_t)b[20]<<24)|(b[21]<<16)|(b[22]<<8)|b[23]; return 1; }
    if(b[0] == 0xff && b[1] == 0xd8){
        off_t p = o + 2;
        for(int i = 0; i < 4096 && p + 4 <= img_end; i++){
            unsigned char m[4];
            if(!al_at(f, p, m, 4)) return 0;
            if(m[0] != 0xff){ p++; continue; }
            if(m[1] == 0xff){ p++; continue; }
            if(m[1] == 0xd8 || m[1] == 0x01 || (m[1] >= 0xd0 && m[1] <= 0xd7)){ p += 2; continue; }
            unsigned len = (m[2] << 8) | m[3];
            if((m[1] >= 0xc0 && m[1] <= 0xcf) && m[1] != 0xc4 && m[1] != 0xc8 && m[1] != 0xcc){
                unsigned char s[8]; if(!al_at(f, p + 5, s, 4)) return 0;
                *h = (s[0] << 8) | s[1]; *w = (s[2] << 8) | s[3]; return 1;
            }
            if(len < 2) return 0;
            p += 2 + len;
        }
    }
    return 0;
}
static int al_flac(FILE *f, off_t fsz){
    unsigned char h[10]; off_t o = 0;
    if(!al_at(f, 0, h, 10)) return 0;
    if(memcmp(h, "ID3", 3) == 0){ o = 10 + (((off_t)(h[6]&0x7f)<<21)|((h[7]&0x7f)<<14)|((h[8]&0x7f)<<7)|(h[9]&0x7f)); }
    unsigned char m[4]; if(!al_at(f, o, m, 4) || memcmp(m, "fLaC", 4)) return 0;
    o += 4;
    for(int i = 0; i < 256 && o + 4 <= fsz; i++){
        unsigned char bh[4]; if(!al_at(f, o, bh, 4)) return 0;
        uint32_t len = ((uint32_t)bh[1]<<16)|(bh[2]<<8)|bh[3]; int last = bh[0] >> 7, ty = bh[0] & 0x7f;
        if(ty == 6){
            unsigned char b[2048]; size_t n = len < sizeof b ? len : sizeof b;
            if(al_at(f, o + 4, b, n) && n >= 32){
                uint32_t ml = ((uint32_t)b[4]<<24)|(b[5]<<16)|(b[6]<<8)|b[7];
                if(ml < 256 && 12 + ml <= n){
                    uint32_t dl = ((uint32_t)b[8+ml]<<24)|(b[9+ml]<<16)|(b[10+ml]<<8)|b[11+ml];
                    uint32_t q = 12 + ml + dl;
                    if(dl < 1024 && q + 8 <= n){
                        uint32_t w = ((uint32_t)b[q]<<24)|(b[q+1]<<16)|(b[q+2]<<8)|b[q+3], hh = ((uint32_t)b[q+4]<<24)|(b[q+5]<<16)|(b[q+6]<<8)|b[q+7];
                        if(w > ART_MAX_SIDE || hh > ART_MAX_SIDE) return 1;
                        if(w || hh) return 0;                              /* header says it is small */
                        /* dims 0 (unknown): sniff the image bytes */
                        uint32_t il_off = q + 16; if(il_off + 4 <= n){
                            uint32_t il = ((uint32_t)b[il_off]<<24)|(b[il_off+1]<<16)|(b[il_off+2]<<8)|b[il_off+3];
                            uint32_t iw, ih; off_t io = o + 4 + il_off + 4;
                            if(il && al_dims(f, io, io + il, &iw, &ih) && (iw > ART_MAX_SIDE || ih > ART_MAX_SIDE)) return 1;
                        }
                    }
                }
            }
        }
        if(last) break;
        o += 4 + (off_t)len;
    }
    return 0;
}
static int al_id3(FILE *f, off_t fsz){
    unsigned char h[10]; if(!al_at(f, 0, h, 10) || memcmp(h, "ID3", 3)) return 0;
    int ver = h[3]; off_t end = 10 + (((off_t)(h[6]&0x7f)<<21)|((h[7]&0x7f)<<14)|((h[8]&0x7f)<<7)|(h[9]&0x7f)); if(end > fsz) end = fsz;
    off_t p = 10;
    if(h[5] & 0x40){ unsigned char e[4]; if(!al_at(f, p, e, 4)) return 0; off_t el = ver == 4 ? (((e[0]&0x7f)<<21)|((e[1]&0x7f)<<14)|((e[2]&0x7f)<<7)|(e[3]&0x7f)) : (((off_t)e[0]<<24)|(e[1]<<16)|(e[2]<<8)|e[3]) + 4; p += el; }
    while(p + 10 <= end){
        unsigned char fh[10]; if(!al_at(f, p, fh, 10) || fh[0] == 0) break;
        off_t sz = ver == 4 ? (((off_t)(fh[4]&0x7f)<<21)|((fh[5]&0x7f)<<14)|((fh[6]&0x7f)<<7)|(fh[7]&0x7f)) : (((off_t)fh[4]<<24)|(fh[5]<<16)|(fh[6]<<8)|fh[7]);
        if(sz <= 0 || p + 10 + sz > end) break;
        if(memcmp(fh, "APIC", 4) == 0){
            unsigned char b[300]; size_t n = sz < (off_t)sizeof b ? (size_t)sz : sizeof b; if(!al_at(f, p + 10, b, n)) return 0;
            size_t i = 1; while(i < n && b[i]) i++; i += 2;              /* mime\0 then the picture-type byte */
            int wide = b[0] == 1 || b[0] == 2;
            if(wide){ while(i + 1 < n && (b[i] || b[i+1])) i += 2; i += 2; } else { while(i < n && b[i]) i++; i++; }
            if(i < n){ uint32_t w, hh; off_t io = p + 10 + (off_t)i;
                if(al_dims(f, io, p + 10 + sz, &w, &hh) && (w > ART_MAX_SIDE || hh > ART_MAX_SIDE)) return 1; }
        }
        p += 10 + sz;
    }
    return 0;
}
static int art_oversize(const char *path){
    FILE *f = fopen(path, "rb"); if(!f) return 0;
    fseeko(f, 0, SEEK_END); off_t fsz = ftello(f);
    int r = 0; const char *dot = strrchr(path, '.');
    if(dot && !strcasecmp(dot, ".flac")) r = al_flac(f, fsz);
    else if(dot && (!strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg") || !strcasecmp(dot, ".png"))){ uint32_t w, h; r = al_dims(f, 0, fsz, &w, &h) && (w > ART_MAX_SIDE || h > ART_MAX_SIDE); }
    else r = al_id3(f, fsz);
    fclose(f); return r;
}
#endif
