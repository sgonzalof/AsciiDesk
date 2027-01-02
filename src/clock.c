/* Clock with digits made of grains, which the wind blows apart and rebuilds every minute */
#include "core.h"

#define CELL_W 0.6f                     /* a column measures 0.6 rows */
#define NC 24                           /* color levels */
static const char SOLID[] = "#%@&8$";   /* grains inside the digits */
static const char EDGE[] = ".:-=+*";    /* edges, by how covered the cell is */
static const char FLYING[] = ".,:*o";   /* loose grains, by speed */
#define NL 6
#define NV 5
enum { RESTING, WAITING, LOOSE, RETURNING, FALLING };

ClockCfg clockCfg;

static const Setting SETTINGS[] = {
    {"fps", 'f', &clockCfg.fps, "24", 1, 60},
    {"rows", 'f', &clockCfg.rows, "90", 20, 200},
    {"size", 'f', &clockCfg.size, "0.4", 0.05f, 0.9f},
    {"centerX", 'f', &clockCfg.centerX, "0.5", 0, 1},
    {"centerY", 'f', &clockCfg.centerY, "0.46", 0, 1},
    {"hours24", 'b', &clockCfg.h24, "1", 0, 0},
    {"date", 'b', &clockCfg.date, "1", 0, 0},
    {"seconds", 'b', &clockCfg.seconds, "1", 0, 0},
    {"wind", 'f', &clockCfg.wind, "1", 0, 5},
    {"looseGrains", 'f', &clockCfg.looseGrains, "5", 0, 200},
    {"locale", 't', oldLocale, "", 0, 0},  /* before [general] language existed */
    {"font", 't', clockCfg.font, "Segoe UI", 0, 0},
    {"background", 'c', &clockCfg.background, "#070b0c", 0, 0},
    {"color1", 'c', &clockCfg.color[0], "#163a3a", 0, 0},
    {"color2", 'c', &clockCfg.color[1], "#2a8a7e", 0, 0},
    {"color3", 'c', &clockCfg.color[2], "#92debe", 0, 0},
    {"color4", 'c', &clockCfg.color[3], "#fafae6", 0, 0},
    {0}
};

typedef struct { float x, y, vx, vy, light, t, freeSpace, k, tx, ty, v; uint8_t e, l, surplus; } Grain;
typedef struct { int16_t c, f; float v; } Dot;
typedef struct { Dot *p; int n; } Shape;
typedef struct { int col, row, symbol, n, capacity; Grain *g; } Slot;
typedef struct { float x, y, v, f; } Speck;

typedef struct {
    ClockCfg cfg;
    Shape shapes[11];                   /* 0-9 and the colon */
    Slot slots[5];                      /* H H : M M */
    Speck *dust;
    int nDust, lastSecond;
    float animTime, breeze, spark, digitH, y0;
    int16_t gSolid[NL][NC], gEdge[NL][NC], gFlying[NV][NC], gMark[3];
    wchar_t text[96];                   /* date already written: refreshed once a second */
    int textColor;
    void *rain;                         /* only when it is the whole wallpaper */
} Clock;

static int randomInt(int n) { int i = (int)randf(0, (float)n); return i < n ? i : n - 1; }

void clockDestroy(void *e) {
    Clock *r = e;
    if (!r) return;
    for (int i = 0; i < 11; i++) free(r->shapes[i].p);
    for (int i = 0; i < 5; i++) free(r->slots[i].g);
    free(r->dust);
    rainDestroy(r->rain);
    free(r);
}

/* Draws each digit with a normal font and checks how much of each cell it covers */
static int createShapes(Clock *r, const Grid *g) {
    const int S = 8;
    const float width = g->cols * CELL_W;
    float letter = r->cfg.size * g->rows / 0.72f;
    if (letter > width * 0.92f / 2.86f) letter = width * 0.92f / 2.86f;
    r->digitH = letter * 0.72f;
    r->y0 = g->rows * r->cfg.centerY - r->digitH / 2;
    const int cellsW = (int)ceilf(letter * 0.66f / CELL_W), cellsH = (int)ceilf(r->digitH) + 2;
    const int w = (int)(cellsW * CELL_W * S + 0.5f), h = cellsH * S;

    BITMAPINFO b = {0};
    b.bmiHeader.biSize = sizeof b.bmiHeader;
    b.bmiHeader.biWidth = w;
    b.bmiHeader.biHeight = -h;
    b.bmiHeader.biPlanes = 1;
    b.bmiHeader.biBitCount = 32;
    uint32_t *px = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bm = CreateDIBSection(dc, &b, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    int okay = bm != NULL;
    if (okay) {
        HGDIOBJ oldObj = SelectObject(dc, bm);
        HFONT f = CreateFontW(-(int)(letter * S + 0.5f), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                              CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS, r->cfg.font);
        HGDIOBJ fv = SelectObject(dc, f);
        SetTextAlign(dc, TA_CENTER | TA_BASELINE);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        for (int d = 0; d < 11 && okay; d++) {
            wchar_t symbol = d == 10 ? L':' : (wchar_t)(L'0' + d);
            memset(px, 0, sizeof *px * w * h);
            TextOutW(dc, w / 2, (int)((r->digitH + 1) * S), &symbol, 1);
            GdiFlush();
            Dot *p = malloc(sizeof *p * cellsW * cellsH);
            int n = 0;
            if (!p) { okay = 0; break; }
            for (int fr = 0; fr < cellsH; fr++)
                for (int c = 0; c < cellsW; c++) {
                    int sum = 0, m = 0;
                    for (int y = fr * S; y < (fr + 1) * S; y += 2)
                        for (int x = (int)(c * CELL_W * S); x < (c + 1) * CELL_W * S && x < w; x++, m++)
                            sum += px[y * w + x] & 255;
                    float v = m ? sum / (m * 255.0f) : 0;
                    if (v > 0.12f) p[n++] = (Dot){(int16_t)c, (int16_t)fr, v};
                }
            r->shapes[d] = (Shape){p, n};
        }
        SelectObject(dc, fv);
        SelectObject(dc, oldObj);
        DeleteObject(f);
        DeleteObject(bm);
    }
    DeleteDC(dc);

    /* Position of the five slots */
    const float step = letter * 0.62f, colonW = letter * 0.36f, total = step * 4 + colonW, adjust = (letter * 0.66f - step) / 2;
    const float limit = width - total - 1, x0 = clampf(width * r->cfg.centerX - total / 2, 1, limit > 1 ? limit : 1);
    const float xs[5] = {0, step, step * 2 - (step - colonW) / 2, step * 2 + colonW, step * 3 + colonW};
    for (int i = 0; i < 5; i++) {
        r->slots[i].col = (int)floorf((x0 + xs[i] - adjust) / CELL_W + 0.5f);
        r->slots[i].row = (int)floorf(r->y0 + 0.5f);
        r->slots[i].symbol = -1;
    }
    return okay;
}

/* ------------------------------ Grains ------------------------------ */

static void morph(Clock *r, const Grid *g, Slot *h, int symbol, int first) {
    const Shape *F = &r->shapes[symbol];
    int alive = 0;
    h->symbol = symbol;
    if (h->n + F->n > h->capacity) {
        int capacity = (h->n + F->n) * 3 / 2 + 16;
        Grain *grown = realloc(h->g, sizeof *grown * capacity);
        if (!grown) return;
        h->g = grown;
        h->capacity = capacity;
    }
    /* Live ones first, then those already falling */
    for (int i = 0; i < h->n; i++)
        if (h->g[i].e != FALLING) { Grain t = h->g[alive]; h->g[alive] = h->g[i]; h->g[i] = t; alive++; }
    /* Missing grains split off from others; surplus ones fall */
    while (alive < F->n) {
        Grain n = {0};
        if (!first && alive) { const Grain *o = &h->g[randomInt(alive)]; n.x = o->x; n.y = o->y; }
        else { n.x = randf(0, g->cols * CELL_W); n.y = randf(-0.3f, 1.1f) * g->rows; }
        n.light = 1;
        n.v = 1;
        n.l = (uint8_t)randomInt(NL);
        h->g[h->n++] = h->g[alive];
        h->g[alive++] = n;
    }
    /* Shuffled so that each grain goes somewhere new */
    for (int i = alive - 1; i > 0; i--) { int j = randomInt(i + 1); Grain t = h->g[i]; h->g[i] = h->g[j]; h->g[j] = t; }
    for (int i = 0; i < alive; i++) {
        Grain *a = &h->g[i];
        /* It crumbles like sand, starting from the windward side */
        float inside = clampf((a->x / CELL_W - h->col) / (r->digitH * 0.9f), 0, 1);
        a->t = first ? 0 : (r->breeze > 0 ? inside : 1 - inside) * 0.7f + randf(0, 0.35f);
        a->e = first ? RETURNING : WAITING;
        a->freeSpace = randf(0.7f, 1.3f);
        a->k = randf(16, 34);
        a->surplus = i >= F->n;
        if (!a->surplus) {
            a->tx = (h->col + F->p[i].c + 0.5f) * CELL_W;
            a->ty = h->row + F->p[i].f + 0.5f;
            a->v = F->p[i].v;
        }
    }
}

static void setTime(Clock *r, const Grid *g, const SYSTEMTIME *s, int first) {
    int h = s->wHour, changes = 0;
    if (!r->cfg.h24) { h %= 12; if (!h) h = 12; }
    const int shown[5] = {h / 10, h % 10, 10, s->wMinute / 10, s->wMinute % 10};
    for (int i = 0; i < 5; i++) {
        if (r->slots[i].symbol == shown[i]) continue;
        if (!changes) { changes = 1; r->breeze = randf(0, 1) < 0.5f ? -1.0f : 1.0f; }
        morph(r, g, &r->slots[i], shown[i], first);
    }
}

/* Returns 0 when the grain disappears */
static int moveGrain(const Clock *r, const Grid *c, Grain *g, float dt) {
    if (g->e == RESTING) return 1;
    g->t -= dt;
    if (g->e == WAITING) {
        if (g->t > 0) return 1;
        g->e = g->surplus ? FALLING : LOOSE;
        g->t = g->freeSpace;
        g->vx = r->breeze * randf(2, 9) * r->cfg.wind;
        g->vy = randf(-7, 3) * r->cfg.wind;
    }
    if (g->e == LOOSE || g->e == FALLING) {
        /* Eddies: the wind changes from place to place */
        float a = sinf(g->x * 0.13f + r->animTime * 1.1f) + cosf(g->y * 0.17f - r->animTime * 0.8f);
        g->vx += (r->breeze * 13 + 15 * cosf(a * 2.4f)) * r->cfg.wind * dt;
        g->vy += (15 * sinf(a * 2.4f) * r->cfg.wind + (g->e == FALLING ? 14 : 1)) * dt;
        if (g->e == FALLING) { g->light -= dt * 0.55f; if (g->light <= 0 || g->y > c->rows) return 0; }
        else if (g->t <= 0) g->e = RETURNING;
    } else {
        /* Damped spring towards its new place */
        float z = 2 * sqrtf(g->k) * 0.82f, dx = g->tx - g->x, dy = g->ty - g->y;
        g->vx += (dx * g->k - g->vx * z) * dt;
        g->vy += (dy * g->k - g->vy * z) * dt;
        if (fabsf(dx) < 0.25f && fabsf(dy) < 0.35f && g->vx * g->vx + g->vy * g->vy < 2.25f) {
            g->x = g->tx; g->y = g->ty; g->vx = g->vy = 0;
            g->e = RESTING;
        }
    }
    g->x += g->vx * dt;
    g->y += g->vy * dt;
    return 1;
}

/* -------------------------------- Drawing -------------------------------- */

static void put(Grid *g, float x, float y, int what) {
    int c = (int)floorf(x / CELL_W), f = (int)floorf(y);
    if (c >= 0 && c < g->cols && f >= 0 && f < g->rows) g->cells[f * g->cols + c] = (int16_t)what;
}

static void writeDate(Clock *r, const SYSTEMTIME *s) {
    wchar_t day[48] = L"", month[48] = L"";
    const wchar_t *loc = dateLocale(), *half = r->cfg.h24 ? L"" : s->wHour < 12 ? L"AM" : L"PM";
    if (!r->cfg.date) { wcscpy(r->text, half); return; }
    GetDateFormatEx(loc, 0, s, L"dddd", day, 48, NULL);
    if (!GetDateFormatEx(loc, DATE_MONTHDAY, s, NULL, month, 48, NULL)) GetDateFormatEx(loc, 0, s, L"d MMMM", month, 48, NULL);
    swprintf(r->text, 96, L"%ls, %ls%ls%ls", day, month, *half ? L"  " : L"", half);
    CharUpperW(r->text);
}

static int secondsStep(const Clock *r, const Grid *g) {
    const int step = (int)((r->cfg.textWidth ? r->cfg.textWidth : g->cols * 0.6f) / 60);
    return step < 1 ? 1 : step > 3 ? 3 : step;
}
static int secondsRow(const Clock *r, const Grid *g) { return (int)floorf(r->y0 + r->digitH + (r->cfg.secondsGap > 0 ? r->cfg.secondsGap : g->rows * 0.075f) + 0.5f); }
static int dateGap(const Clock *r) { return r->cfg.dateGap ? r->cfg.dateGap : 5; }

void clockQuiet(void *e, const Grid *g, void *rain) {
    const Clock *r = e;
    const int left = r->slots[0].col - 2, right = r->slots[4].col * 2 - r->slots[3].col + 2, top = (int)r->y0 - 1;
    rainQuiet(rain, g, left, top, right - left, (int)ceilf(r->digitH) + 3, QUIET_DIM);
    if (!r->cfg.seconds && !r->cfg.date && r->cfg.h24) return;
    const int w = secondsStep(r, g) * 60 + 4, from = secondsRow(r, g) - 1;
    rainQuiet(rain, g, (int)(g->cols * r->cfg.centerX + 0.5f) - w / 2, from, w, dateGap(r) + 3, QUIET_EMPTY);
}

static void drawSeconds(Clock *r, Grid *g, int f, int middle, int sec, float dt) {
    const int step = secondsStep(r, g), x = middle - (int)(step * 59 / 2.0f + 0.5f);
    if (f < 0 || f >= g->rows) return;
    for (int i = 0; i < 60; i++) {
        int c = x + i * step;
        if (c >= 0 && c < g->cols) g->cells[f * g->cols + c] = r->gMark[i < sec ? 1 : i == sec ? 2 : 0];
    }
    /* Every second, a spark jumps from its mark */
    if ((r->spark += dt) < 0.45f)
        put(g, (x + sec * step + 0.5f) * CELL_W, f - 0.5f - r->spark * 7, r->gFlying[r->spark < 0.2f ? 3 : 0][NC - 1 - (int)(r->spark * 28)]);
}

void *clockCreate(const Grid *g, const ClockCfg *cfg) {
    Clock *r = calloc(1, sizeof *r);
    SYSTEMTIME s;
    if (!r) return NULL;
    r->cfg = *cfg;
    const int kana = filmLetters();
    for (int n = 0; n < NC; n++) {
        int c = gradient(r->cfg.color, 4, (float)n / (NC - 1));
        for (int i = 0; i < NL; i++) {
            r->gSolid[i][n] = (int16_t)(kana ? glyph(filmLetter((unsigned)i * 5), c | FILM(1, 0)) : glyph((wchar_t)SOLID[i], c));
            r->gEdge[i][n] = (int16_t)(kana ? glyph(filmLetter((unsigned)i * 5 + 1), mix(r->cfg.background, c, 0.3f + 0.1f * i) | FILM(1, 0)) : glyph((wchar_t)EDGE[i], c));
        }
        for (int i = 0; i < NV; i++) r->gFlying[i][n] = (int16_t)glyph((wchar_t)FLYING[i], c);
    }
    const int dimmed = gradient(r->cfg.color, 4, 4.0f / (NC - 1)), middle = gradient(r->cfg.color, 4, 13.0f / (NC - 1));
    r->gMark[0] = (int16_t)glyph(L'.', dimmed);
    r->gMark[1] = (int16_t)glyph(L'|', middle);
    r->gMark[2] = (int16_t)glyph(L'|', r->cfg.color[3]);
    r->textColor = middle;

    r->nDust = (int)(g->cols * g->rows / 420.0f + 0.5f);
    r->dust = malloc(sizeof(Speck) * (r->nDust + 1));
    if (!r->dust || !createShapes(r, g)) { clockDestroy(r); return NULL; }
    for (int i = 0; i < r->nDust; i++)
        r->dust[i] = (Speck){randf(0, g->cols * CELL_W), randf(0, (float)g->rows), randf(0.3f, 1.2f), randf(0, FULL_TURN)};
    r->breeze = 1;
    r->lastSecond = -1;
    r->spark = 9;
    GetLocalTime(&s);
    setTime(r, g, &s, 1);
    if (refreshing) for (int i = 0; i < 5; i++) for (int j = 0; j < r->slots[i].n; j++) {      /* already in place */
        Grain *a = &r->slots[i].g[j];
        a->x = a->tx; a->y = a->ty;
        a->e = RESTING;
    }
    return r;
}

void clockAdvance(void *e, Grid *g, float dt) {
    Clock *r = e;
    SYSTEMTIME s;
    if (dt > 0.1f) dt = 0.1f;           /* avoids jumps after a pause */
    r->animTime += dt;
    GetLocalTime(&s);
    const int sec = s.wSecond > 59 ? 59 : s.wSecond;
    if (sec != r->lastSecond) {
        r->lastSecond = sec;
        setTime(r, g, &s, 0);
        r->spark = 0;
        writeDate(r, &s);
    }

    const float width = g->cols * CELL_W;
    for (int i = 0; i < r->nDust; i++) {
        Speck *p = &r->dust[i];
        p->x += p->v * dt * r->breeze;
        if (p->x < 0) p->x += width; else if (p->x > width) p->x -= width;
        const float y = p->y + sinf(r->animTime * 0.3f + p->f) * 1.5f;
        const int c = (int)floorf(p->x / CELL_W), f = (int)floorf(y);
        if (c >= 0 && c < g->cols && f >= 0 && f < g->rows && g->cells[f * g->cols + c] < 0) put(g, p->x, y, r->gFlying[0][2]);    /* not over the rain */
    }

    /* Now and then a grain breaks loose */
    if (randf(0, 1) < r->cfg.looseGrains * dt) {
        Slot *h = &r->slots[randomInt(5)];
        Grain *a = h->n ? &h->g[randomInt(h->n)] : NULL;
        if (a && a->e == RESTING) { a->e = LOOSE; a->t = randf(0.3f, 0.8f); a->vx = r->breeze * randf(1, 6); a->vy = randf(-4, 0); }
    }

    const float sweep = (fmodf(r->animTime * 0.11f, 1.5f) - 0.25f) * width;
    for (int i = 0; i < 5; i++) {
        Slot *h = &r->slots[i];
        const float pulse = h->symbol == 10 && sec % 2 ? 0.55f : 1;
        int n = 0;
        for (int j = 0; j < h->n; j++) {
            Grain *a = &h->g[j];
            /* Two passes per frame: smoother springs */
            if (!moveGrain(r, g, a, dt / 2) || !moveGrain(r, g, a, dt / 2)) continue;
            if (n != j) h->g[n] = *a;
            a = &h->g[n++];
            if (a->e == RESTING || a->e == WAITING) {
                /* Brighter at the top, plus a glint that crosses the digits */
                float height = clampf((a->y - r->y0) / r->digitH, 0, 1), b = (a->x + a->y * 0.5f - sweep) / 5;
                int c = (int)clampf((0.86f - 0.42f * height + (b * b < 20 ? 0.3f * expf(-b * b) : 0)) * pulse * NC, 0, NC - 1);
                if (randf(0, 1) < dt * 0.12f) a->l = (uint8_t)randomInt(NL);
                int q = (int)(a->v / 0.85f * NL);
                put(g, a->x, a->y, a->v > 0.85f ? r->gSolid[a->l][c] : r->gEdge[q < NL ? q : NL - 1][c]);
            } else {
                float v = sqrtf(a->vx * a->vx + a->vy * a->vy);
                int c = (int)clampf((0.5f + v * 0.012f) * (a->light > 0.2f ? a->light : 0.2f) * NC, 0, NC - 1);
                put(g, a->x, a->y, r->gFlying[(int)clampf(4.6f - v * 0.09f, 0, NV - 1)][c]);
            }
        }
        h->n = n;
    }

    const int dateRow = dateGap(r), base = secondsRow(r, g), middle = (int)(g->cols * r->cfg.centerX + 0.5f);
    if (r->cfg.seconds) drawSeconds(r, g, base, middle, sec, dt);
    if (base + dateRow >= 0 && base + dateRow < g->rows) {
        const int n = (int)wcslen(r->text), step = r->cfg.textWidth && n * 2 > r->cfg.textWidth ? 1 : 2;
        int c = middle - n * step / 2 + (step == 2);  /* spaced letters, if they fit */
        for (const wchar_t *l = r->text; *l; l++, c += step) {
            if (c < 0 || c >= g->cols) continue;
            if (*l != L' ') g->cells[(base + dateRow) * g->cols + c] = (int16_t)glyph(*l, r->textColor);
        }
    }
}

static void *create(const Grid *g) {
    Clock *r = clockCreate(g, &clockCfg);
    if (r && (r->rain = rainCreate(g))) clockQuiet(r, g, r->rain);
    return r;
}
static void advance(void *e, Grid *g, float dt, double t) {
    (void)t;
    rainAdvance(((Clock *)e)->rain, g, dt);
    clockAdvance(e, g, dt);
}

const Wallpaper CLOCK = {"clock", L"Clock", SETTINGS, &clockCfg.fps, &clockCfg.rows, &clockCfg.background, NULL, create, advance, clockDestroy};
