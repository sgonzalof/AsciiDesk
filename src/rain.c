/* Code rain for the Matrix theme, or for any theme with "rain = 1": mirrored katakana in three sizes,
 * with glow and scan lines. All of that is painted once per letter, in the atlas; each frame only
 * says which cells change, as in the rest of the wallpapers */
#include "core.h"

/* Half-width katakana and some digits. Every letter must exist in both lists */
#define N_LETTERS 40
#define N_BIG 24                        /* the largest size uses only the first ones: each takes nine cells */
static const wchar_t KANA[] = L"\xFF8A\xFF90\xFF8B\xFF70\xFF73\xFF7C\xFF85\xFF93\xFF86\xFF7B\xFF9C\xFF82\xFF75\xFF98\xFF71\xFF8E"
                              L"\xFF83\xFF8F\xFF79\xFF92\xFF74\xFF76\xFF77\xFF91\xFF95\xFF97\xFF7E\xFF88\xFF7D\xFF80\xFF87\xFF8D" L"01234789";
static const wchar_t LATIN[] = L"Z3R7E9KF2X5N8H4TAP6JVL1YCU0S#%&$*+=<>?:-";    /* without a Japanese font */

/* ------------------------------- Letters ------------------------------- */

static HFONT newFont(int height, int width, int kana) {
    return CreateFontW(-height, width, 0, 0, FW_BOLD, 0, 0, 0, kana ? SHIFTJIS_CHARSET : DEFAULT_CHARSET, OUT_TT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, kana ? L"MS Gothic" : L"Consolas");
}

/* MS Gothic comes with Windows, but it can be removed */
static int hasKana(void) {
    static int known = -1;
    if (known >= 0) return known;
    WORD i[4] = {0xffff, 0xffff, 0xffff, 0xffff};
    HDC dc = CreateCompatibleDC(NULL);
    HFONT f = newFont(32, 0, 1);
    HGDIOBJ old = SelectObject(dc, f);
    known = GetGlyphIndicesW(dc, KANA, 4, i, GGI_MARK_NONEXISTING_GLYPHS) == 4;
    for (int k = 0; k < 4; k++) if (i[k] == 0xffff) known = 0;
    SelectObject(dc, old);
    DeleteObject(f);
    DeleteDC(dc);
    return known;
}

int filmLetters(void) { return katakana && hasKana(); }
wchar_t filmLetter(unsigned i) { return (hasKana() ? KANA : LATIN)[i % N_LETTERS]; }

/* The last letter painted: its colors and its parts are usually asked for one after another */
static struct { wchar_t letter; int w, h; float *shape, *glow; } last;

void filmForget(void) {
    free(last.shape);
    memset(&last, 0, sizeof last);
}

/* Averages each pixel with its neighbors, along one direction */
static void blur(const float *from, float *to, int n, int lines, int step, int lineStep, int radius) {
    for (int l = 0; l < lines; l++) {
        const float *a = from + (size_t)l * lineStep;
        float sum = 0;
        for (int i = 0; i < radius && i < n; i++) sum += a[i * step];
        for (int i = 0; i < n; i++) {
            if (i + radius < n) sum += a[(i + radius) * step];
            if (i - radius > 0) sum -= a[(i - radius - 1) * step];
            to[(size_t)l * lineStep + i * step] = sum / (2 * radius + 1);
        }
    }
}

static int drawShape(wchar_t letter, int w, int h) {
    if (last.shape && last.letter == letter && last.w == w && last.h == h) return 1;
    filmForget();
    /* Drawn larger and then reduced: at small sizes MS Gothic has no smooth edges */
    const int S = h < 48 ? 4 : 2, n = w * h;
    BITMAPINFO b = {0};
    b.bmiHeader.biSize = sizeof b.bmiHeader;
    b.bmiHeader.biWidth = w * S;
    b.bmiHeader.biHeight = -h * S;
    b.bmiHeader.biPlanes = 1;
    b.bmiHeader.biBitCount = 32;
    uint32_t *px = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bm = CreateDIBSection(dc, &b, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    float *shape = malloc(sizeof *shape * n * 3);
    if (bm && shape) {
        float *glow = shape + n, *temp = glow + n;
        HFONT f = newFont((int)(h * S * 0.92f), (int)(w * S * 0.86f), hasKana());
        HGDIOBJ oldB = SelectObject(dc, bm), oldF = SelectObject(dc, f);
        TEXTMETRICW tm;
        GetTextMetricsW(dc, &tm);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        SetTextAlign(dc, TA_CENTER | TA_TOP);
        memset(px, 0, sizeof *px * n * S * S);
        const int thick = h * S / 40;   /* slightly thicker strokes than the font, as in the film */
        for (int i = 0; i <= thick; i += 2) for (int j = 0; j <= thick; j += 2)
            TextOutW(dc, w * S / 2 + i - thick / 2, (h * S - tm.tmHeight) / 2 + j - thick / 2, &letter, 1);
        GdiFlush();
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            int sum = 0;
            for (int j = 0; j < S; j++) for (int i = 0; i < S; i++) sum += px[(y * S + j) * w * S + x * S + i] & 255;
            shape[y * w + w - 1 - x] = sum / (255.0f * S * S);      /* mirrored, as in the film */
        }
        const int radius = h / 9 > 1 ? h / 9 : 1;
        blur(shape, temp, w, h, 1, w, radius);
        blur(temp, glow, h, w, w, 1, radius);
        blur(glow, temp, w, h, 1, w, radius);
        blur(temp, glow, h, w, w, 1, radius);
        SelectObject(dc, oldF);
        SelectObject(dc, oldB);
        DeleteObject(f);
        last.letter = letter; last.w = w; last.h = h;
        last.shape = shape; last.glow = glow;
    } else free(shape);
    if (bm) DeleteObject(bm);
    DeleteDC(dc);
    return last.shape != NULL;
}

/* Paints one cell of a letter that may take several. "color" includes FILM */
void filmPaint(uint32_t *out, int stride, int cw, int ch, wchar_t letter, int color, int background) {
    const int size = color >> 25 & 7, part = (int)((unsigned)color >> 28), x0 = part % size * cw, y0 = part / size * ch;
    if (!drawShape(letter, size * cw, size * ch)) return;
    for (int y = 0; y < ch; y++) for (int x = 0; x < cw; x++) {
        const size_t i = (size_t)(y0 + y) * last.w + x0 + x;
        const float light = (last.shape[i] * 0.85f + last.glow[i]) * (y * 4 / ch % 2 ? 0.5f : 1);       /* two scan lines per cell */
        out[(size_t)y * stride + x] = (uint32_t)mix(background, color & 0xffffff, light < 1 ? light : 1);
    }
}

/* --------------------------------- Rain --------------------------------- */

#define N_SIZES 3
#define N_LEVELS 7                      /* brightness; the last one is the head */
#define FAR_LEVELS 4                    /* small letters look far away */

typedef struct { int column, size, length; float y, speed; unsigned id; } Drop;     /* y and length, in letters */

typedef struct {
    int n, sizes;
    Drop *drops;
    float t;
    int16_t cells[N_SIZES][N_LETTERS][N_LEVELS][N_SIZES * N_SIZES];
    uint8_t quiet[];
} Rain;

static unsigned scramble(unsigned x) { x ^= x >> 15; x *= 0x2c1b3c6d; x ^= x >> 12; x *= 0x297a2d39; return x ^ x >> 15; }

static void restart(Drop *d, const Grid *g, int first) {
    d->length = (int)randf(9, 30);
    d->speed = randf(5, 13);
    d->id = scramble(d->id + 77);
    d->y = first ? randf(-10, (float)g->rows / d->size + d->length) : randf(-8, 0);
}

/* NULL if the theme has no rain. The other functions accept it */
void *rainCreate(const Grid *g) {
    if (!rain) return NULL;
    Rain *r = calloc(1, sizeof *r + (size_t)g->cols * g->rows);
    if (!r || !(r->drops = malloc(sizeof *r->drops * g->cols * N_SIZES))) { free(r); return NULL; }
    r->sizes = g->rows >= 60 ? 3 : g->rows >= 35 ? 2 : 1;       /* with few rows, a single cell is already large */

    const int *c = clockCfg.color, background = clockCfg.background;
    int tone[N_LEVELS];
    for (int i = 0; i < N_LEVELS - 1; i++) {
        const float t = (i + 1.0f) / (N_LEVELS - 1);
        tone[i] = mix(background, c[2], t * t * 0.9f);
    }
    tone[N_LEVELS - 1] = mix(c[2], c[3], 0.7f);
    for (int s = 1; s <= r->sizes; s++)
        for (int l = 0; l < (s == 3 ? N_BIG : N_LETTERS); l++)
            for (int v = 0; v < (s == 1 && r->sizes > 1 ? FAR_LEVELS : N_LEVELS); v++)
                for (int i = 0; i < s * s; i++) r->cells[s - 1][l][v][i] = (int16_t)glyph(filmLetter((unsigned)l), tone[v] | FILM(s, i));

    /* The far ones first, so that the near ones cover them */
    for (int s = 1; s <= r->sizes; s++)
        for (int x = (int)randf(0, 4); x + s <= g->cols; x += s + (int)(s == 3 ? randf(3, 16) : randf(0, 6))) {
            Drop *d = &r->drops[r->n++];
            *d = (Drop){.column = x, .size = s, .id = scramble((unsigned)(x * 31 + s))};
            restart(d, g, 1);
        }
    return r;
}

void rainDestroy(void *e) {
    Rain *r = e;
    if (!r) return;
    free(r->drops);
    free(r);
}

/* Keeps the rain dimmed (QUIET_DIM) or away (QUIET_EMPTY) in a box, so that what is there can be read */
void rainQuiet(void *e, const Grid *g, int c, int f, int w, int h, int how) {
    Rain *r = e;
    if (!r) return;
    for (int y = f < 0 ? 0 : f; y < f + h && y < g->rows; y++)
        for (int x = c < 0 ? 0 : c; x < c + w && x < g->cols; x++)
            if (r->quiet[y * g->cols + x] < how) r->quiet[y * g->cols + x] = (uint8_t)how;
}

void rainLoud(void *e, const Grid *g) { if (e) memset(((Rain *)e)->quiet, 0, (size_t)g->cols * g->rows); }

void rainAdvance(void *e, Grid *g, float dt) {
    Rain *r = e;
    if (!r) return;
    r->t += dt;
    for (int i = 0; i < r->n; i++) {
        Drop *d = &r->drops[i];
        const int s = d->size, top = s == 1 && r->sizes > 1 ? FAR_LEVELS - 1 : N_LEVELS - 1;
        d->y += d->speed * dt;
        const int head = (int)floorf(d->y);
        if ((head - d->length) * s > g->rows) { restart(d, g, 0); continue; }
        for (int j = 0; j < d->length; j++) {
            const int place = head - j;
            if (place < 0 || place * s >= g->rows) continue;
            int level = j ? (N_LEVELS - 1) * (d->length - j) / d->length : N_LEVELS - 1;
            if (level > top) level = top;
            unsigned h = scramble(d->id + (unsigned)place * 7919u);
            if (h % 6 == 0) h = scramble(h + (unsigned)(r->t * 3 + (h >> 8 & 7) * 0.13f));      /* some keep changing */
            const int16_t (*cells)[N_SIZES * N_SIZES] = r->cells[s - 1][(h >> 4) % (s == 3 ? N_BIG : N_LETTERS)];
            for (int k = 0; k < s * s; k++) {
                const int c = d->column + k % s, f = place * s + k / s;
                if (f >= g->rows) break;
                const int at = f * g->cols + c, quiet = r->quiet[at];
                if (quiet != QUIET_EMPTY) g->cells[at] = cells[quiet ? level * 2 / (N_LEVELS - 1) : level][k];
            }
        }
    }
}
