/* Turns the cells of a wallpaper into pixels, copying only the letters that changed, and keeps its pace */
#include "app.h"

#define MAX_GLYPHS 4095
#define PER_ROW 64                      /* letters per row in the atlas */

static double animTime;                 /* stands still while paused */
static double prevFrame, nextFrame;

static struct { wchar_t letter; int color; } glyphs[MAX_GLYPHS];
static int nGlyphs;

static uint16_t hashTable[8192];        /* hash table: 0 = free; otherwise, glyph number + 1 */

int glyph(wchar_t letter, int color) {
    uint32_t h = ((uint32_t)color * 31u + letter) * 2654435761u >> 19;
    for (; hashTable[h]; h = (h + 1) & 8191)
        if (glyphs[hashTable[h] - 1].letter == letter && glyphs[hashTable[h] - 1].color == color) return hashTable[h] - 1;
    if (nGlyphs >= MAX_GLYPHS) return -1;
    glyphs[nGlyphs].letter = letter;
    glyphs[nGlyphs].color = color;
    hashTable[h] = (uint16_t)++nGlyphs;
    return nGlyphs - 1;
}

void forgetGlyphs(void) { nGlyphs = 0; memset(hashTable, 0, sizeof hashTable); }

float randf(float a, float b) {
    static uint32_t s;
    if (!s) s = (uint32_t)(uint64_t)(seconds() * 1e7) | 1;
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    return a + (b - a) * (float)(s >> 8) / 16777216.0f;
}

/* ------------------------------- View ------------------------------- */

void viewFree(View *v) {
    if (v->state) wallpaper->destroy(v->state);
    for (int i = 0; i < MAX_FRAMES; i++) { canvasDestroy(&v->frames[i].canvas); free(v->frames[i].cells); }
    canvasDestroy(&v->atlas);
    free(v->r.cells);
    memset(v, 0, sizeof *v);
}

/* Draws each letter only once, when it first appears; from then on it is just copied. Slot 0 is plain background */
static void paintAtlas(View *v) {
    const int cw = v->r.cw, ch = v->r.ch;
    if (!v->painted) canvasFill(&v->atlas, *wallpaper->color);
    lettersBegin(&v->atlas, cw, ch);
    for (int i = v->painted; i < nGlyphs; i++) letterDraw((i + 1) % PER_ROW * cw, (i + 1) / PER_ROW * ch, glyphs[i].letter, glyphs[i].color);
    lettersEnd();
    v->painted = nGlyphs;
}

int viewPrepare(View *v, int W, int H, int nFrames) {
    Grid *r = &v->r;
    viewFree(v);
    r->W = W > 0 ? W : 1;
    r->H = H > 0 ? H : 1;
    r->ch = (int)((r->W < r->H ? r->W : r->H) / *wallpaper->rows + 0.5f); if (r->ch < 8) r->ch = 8;
    r->cw = (int)(r->ch * 0.6f + 0.5f); if (r->cw < 5) r->cw = 5;
    r->c0 = r->f0 = 0;
    r->cols = (r->W + r->cw - 1) / r->cw;
    r->rows = (r->H + r->ch - 1) / r->ch;
    if (wallpaper->region) wallpaper->region(r);

    const size_t n = sizeof(int16_t) * r->cols * r->rows;
    r->cells = malloc(n);
    v->state = wallpaper->create(r);
    int okay = r->cells && v->state && canvasCreate(&v->atlas, r->cw * PER_ROW, r->ch * ((MAX_GLYPHS + 1) / PER_ROW), 0);
    for (int i = 0; okay && i < nFrames; i++) {
        Frame *f = &v->frames[i];
        f->cells = malloc(n);
        okay = f->cells && canvasCreate(&f->canvas, r->cols * r->cw, r->rows * r->ch, 1);
        if (!okay) break;
        canvasFill(&f->canvas, *wallpaper->color);
        memset(f->cells, 255, n);       /* all empty (-1), like the canvas */
    }
    if (!okay) { viewFree(v); return 0; }
    paintAtlas(v);
    return 1;
}

void viewAdvance(View *v, float dt) {
    Grid *r = &v->r;
    if (!v->state) return;
    memset(r->cells, 255, sizeof(int16_t) * r->cols * r->rows);
    wallpaper->advance(v->state, r, dt, animTime);
    if (v->painted < nGlyphs) paintAtlas(v);
}

void viewPaint(View *v, int frame, void (*changed)(void *, int x, int y, int w, int h), void *x) {
    const Grid *r = &v->r;
    Frame *to = &v->frames[frame];
    if (!v->state) return;
    const int cw = r->cw, ch = r->ch, step = to->canvas.stride, atlasStride = v->atlas.stride;
    for (int f = 0; f < r->rows; f++) {
        int ini = -1, last = -1;
        const int16_t *now = r->cells + (size_t)f * r->cols;
        int16_t *prev = to->cells + (size_t)f * r->cols;
        for (int c = 0; c <= r->cols; c++) {
            if (ini >= 0 && (c == r->cols || c - last > 12)) { /* end of the run */
                if (changed) changed(x, ini * cw, f * ch, (last - ini + 1) * cw, ch);
                ini = -1;
            }
            if (c == r->cols || now[c] == prev[c]) continue;
            prev[c] = now[c];
            const int g = now[c] + 1;
            const uint32_t *o = v->atlas.px + (size_t)(g / PER_ROW) * ch * atlasStride + (size_t)(g % PER_ROW) * cw;
            uint32_t *d = to->canvas.px + (size_t)f * ch * step + (size_t)c * cw;
            for (int y = 0; y < ch; y++, o += atlasStride, d += step) memcpy(d, o, cw * sizeof *d);
            if (ini < 0) ini = c;
            last = c;
        }
    }
}

/* -------------------------------- Pace -------------------------------- */

void paceReset(double now) { prevFrame = nextFrame = now; }

int paceDue(double now, float *dt) {
    if (now < nextFrame) return 0;
    *dt = (float)(now - prevFrame < 0.25 ? now - prevFrame : 0.25);
    animTime += *dt;
    prevFrame = now;
    nextFrame += 1 / *wallpaper->fps;
    if (nextFrame < now) nextFrame = now + 1 / *wallpaper->fps;
    return 1;
}

double paceWait(double now) { return nextFrame - now; }
