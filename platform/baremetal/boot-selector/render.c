/* SPDX-License-Identifier: MIT. Original five-by-seven bitmap lettering. */
#include "menu.h"

static const uint8_t glyphs[][7] = {
 {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
 {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
 {14,17,16,23,17,17,14},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
 {7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
 {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
 {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
 {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
 {17,17,17,17,17,10,4},{17,17,17,21,21,27,17},{17,17,10,4,10,17,17},
 {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
 {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
 {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
 {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
 {14,17,17,15,1,1,14},{0,0,0,0,0,4,4},{0,0,0,31,0,0,0}
};
typedef struct { uint32_t *p; size_t stride; } Canvas;
static void rect(Canvas c, unsigned x, unsigned y, unsigned w, unsigned h, uint32_t color)
{
    if (x >= AHV_MENU_WIDTH || y >= AHV_MENU_HEIGHT) return;
    if (w > AHV_MENU_WIDTH - x) w = AHV_MENU_WIDTH - x;
    if (h > AHV_MENU_HEIGHT - y) h = AHV_MENU_HEIGHT - y;
    for (unsigned r = y; r < y + h; ++r)
        for (unsigned col = x; col < x + w; ++col) c.p[r*c.stride+col] = color;
}
static void text(Canvas c, unsigned x, unsigned y, const char *s, unsigned scale, uint32_t color)
{
    for (size_t n = 0; s[n] && n < 29; ++n, x += 6*scale) {
        unsigned char ch = (unsigned char)s[n];
        if (ch >= 'a' && ch <= 'z') ch -= 'a'-'A';
        int index = ch >= 'A' && ch <= 'Z' ? ch-'A' :
                    ch >= '0' && ch <= '9' ? ch-'0'+26 : ch == '.' ? 36 : ch == '-' ? 37 : -1;
        if (index < 0) continue;
        for (unsigned r = 0; r < 7; ++r) for (unsigned col = 0; col < 5; ++col)
            if (glyphs[index][r] & (1u << (4-col))) rect(c,x+col*scale,y+r*scale,scale,scale,color);
    }
}

int ahv_menu_render(const AhvMenu *m, uint32_t *pixels, size_t capacity, size_t stride)
{
    if (!m || !m->entries || !pixels || stride < AHV_MENU_WIDTH ||
        stride > SIZE_MAX/AHV_MENU_HEIGHT || capacity < stride*AHV_MENU_HEIGHT ||
        m->count > 4 || m->selected >= m->count) return 0;
    Canvas c = { pixels, stride };
    const uint32_t background=0xff101214u, ink=0xfff0f2f4u, muted=0xffa0a6b0u;
    rect(c,0,0,720,1440,background);
    /* Thirteen glyph cells, minus the trailing space, fit inside the panel. */
    text(c,(AHV_MENU_WIDTH-(13*6-1)*7)/2,69,"PinePhone iOS",7,ink);
    text(c,44,180,"Choose your system",4,ink);
    text(c,44,233,"Latest ready OS starts below",3,muted);
    for (size_t i = 0; i < m->count; ++i) {
        unsigned y=328+(unsigned)i*180;
        uint32_t color=m->entries[i].ready ? ink : 0xff707781u;
        if (i == m->selected) {
            rect(c,30,y-16,660,155,0xff3979dcu);
            rect(c,34,y-12,652,147,0xff152942u);
        }
        if (m->entries[i].recovery) {
            rect(c,65,y+12,62,58,color);rect(c,73,y+20,46,34,background);
            rect(c,86,y+76,20,6,color);
        } else {
            rect(c,76,y,42,88,color);rect(c,80,y+9,34,64,background);
            rect(c,93,y+77,8,6,background);
        }
        text(c,162,y+5,m->entries[i].title,4,color);
        text(c,162,y+62,m->entries[i].detail,3,color);
    }
    uint32_t seconds=ahv_menu_seconds(m);
    if (m->committed) text(c,44,1110,"Starting selected system",3,ink);
    else if (m->paused) text(c,44,1110,"Timer paused - press Power",3,ink);
    else {
        char value[3] = { (char)('0'+seconds/10), (char)('0'+seconds%10), 0 };
        text(c,44,1093,value[0]=='0' ? value+1 : value,9,ink);
        text(c,184,1110,"seconds until automatic boot",3,ink);
        unsigned width=seconds*632/(AHV_MENU_COUNTDOWN_MS/1000);
        rect(c,44,1190,632,8,0xff313740u);rect(c,44,1190,width,8,0xff6b9de8u);
    }
    text(c,44,1290,"Volume keys - move",3,muted);
    text(c,44,1340,"Power - start",3,muted);
    return 1;
}
