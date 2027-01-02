/* Clock with system data. Two layouts (column and dashboard) made of the same pieces:
 *   list in the .ini  ->  pieces (item + style)  ->  place  ->  paint */
#include "sysdata.h"
#include <wctype.h>

#define MAX_PIECES 16                   /* per zone */
#define NT 12                           /* tones of each color */
enum { F_GRAPH, F_LINE, F_BAR, F_NUMBER, F_TEXT, F_CORES, N_STYLES };
enum { Z_LEFT, Z_RIGHT, Z_BOTTOM, N_ZONES };
static const char *const STYLES[N_STYLES] = {"graph", "line", "bar", "number", "text", "cores"};

/* ------------------------------- Settings ------------------------------- */

static DataCfg dataCfg;
enum { C_CPU, C_GPU, C_TEMP, C_RAM, C_DOWNLOAD, C_UPLOAD, C_PING, C_DISK, C_BATTERY, C_UPTIME, C_WARNING, C_TEXT, N_COLORS };
static int colors[N_COLORS];

const Setting DATA_SETTINGS[] = {
    {"interval", 'f', &dataCfg.every, "1", 0.5f, 60},
    {"readWhenCovered", 'b', &dataCfg.whenCovered, "1", 0, 0},
    {"drive", 't', dataCfg.drive, "C", 0, 0},
    {"ping", 'a', dataCfg.ping, "1.1.1.1", 0, 0},
    {"warnUsage", 'f', &dataCfg.warnUsage, "95", 1, 101},
    {"warnTemp", 'f', &dataCfg.warnTemp, "80", 20, 200},
    {"warnBattery", 'f', &dataCfg.warnBattery, "15", 0, 100},
    {"colorCpu", 'c', &colors[C_CPU], "#ff9646", 0, 0},
    {"colorGpu", 'c', &colors[C_GPU], "#ba8cff", 0, 0},
    {"colorTemp", 'c', &colors[C_TEMP], "#ff6e8c", 0, 0},
    {"colorRam", 'c', &colors[C_RAM], "#60beff", 0, 0},
    {"colorDownload", 'c', &colors[C_DOWNLOAD], "#6eec96", 0, 0},
    {"colorUpload", 'c', &colors[C_UPLOAD], "#3cc8b4", 0, 0},
    {"colorPing", 'c', &colors[C_PING], "#a0dc5a", 0, 0},
    {"colorDisk", 'c', &colors[C_DISK], "#fad260", 0, 0},
    {"colorBattery", 'c', &colors[C_BATTERY], "#ff78c8", 0, 0},
    {"colorUptime", 'c', &colors[C_UPTIME], "#b4c8c8", 0, 0},
    {"colorWarning", 'c', &colors[C_WARNING], "#ff3228", 0, 0},
    {"colorText", 'c', &colors[C_TEXT], "#7c9090", 0, 0},
    {0}
};

static const struct { const char *id; int color, style; } ITEMS[N_ITEMS] = {
    [D_CPU] = {"cpu", C_CPU, F_GRAPH},
    [D_CORES] = {"cores", C_CPU, F_CORES},
    [D_RAM] = {"ram", C_RAM, F_BAR},
    [D_GPU] = {"gpu", C_GPU, F_GRAPH},
    [D_VRAM] = {"vram", C_GPU, F_BAR},
    [D_GPUTEMP] = {"gputemp", C_TEMP, F_LINE},
    [D_SENSOR] = {"sensor", C_TEMP, F_LINE},
    [D_DOWNLOAD] = {"download", C_DOWNLOAD, F_GRAPH},
    [D_UPLOAD] = {"upload", C_UPLOAD, F_GRAPH},
    [D_PING] = {"ping", C_PING, F_LINE},
    [D_DISK] = {"disk", C_DISK, F_BAR},
    [D_BATTERY] = {"battery", C_BATTERY, F_BAR},
    [D_UPTIME] = {"uptime", C_UPTIME, F_TEXT},
};

typedef struct {
    float fps, rows, width, graphHeight, margin, topMargin, bottomMargin;
    float secondsGap, dateGap, clockGap, itemGap, barGap, sideGap, bottomGap;   /* empty rows or columns between elements */
    int clock, background;
    wchar_t zones[N_ZONES][MAX_LIST + 1], side[MAX_TEXT + 1];
} LayoutCfg;

static LayoutCfg column, dashboard;

static const Setting COLUMN_SETTINGS[] = {
    {"items", 'm', column.zones[Z_RIGHT], "cpu:graph, gpu:graph, download:graph, gputemp:bar, ram:bar, disk:bar, battery:bar", 0, 0},
    {"side", 't', column.side, "right", 0, 0},
    {"width", 'f', &column.width, "0.32", 0.15f, 1},
    {"clock", 'b', &column.clock, "1", 0, 0},
    {"graphHeight", 'f', &column.graphHeight, "7", 2, 40},
    {"margin", 'f', &column.margin, "5", 0, 200},
    {"topMargin", 'f', &column.topMargin, "3", 0, 60},
    {"bottomMargin", 'f', &column.bottomMargin, "5", 0, 60},
    {"secondsGap", 'f', &column.secondsGap, "2", 0, 30},
    {"dateGap", 'f', &column.dateGap, "1", 0, 30},
    {"clockGap", 'f', &column.clockGap, "2", 0, 60},
    {"itemGap", 'f', &column.itemGap, "2", 0, 30},
    {"barGap", 'f', &column.barGap, "1", 0, 30},
    {"rows", 'f', &column.rows, "70", 40, 200},
    {"fps", 'f', &column.fps, "24", 1, 60},
    {"background", 'c', &column.background, "#070b0c", 0, 0},
    {0}
};

static const Setting DASHBOARD_SETTINGS[] = {
    {"left", 'm', dashboard.zones[Z_LEFT], "cpu:graph, gpu:graph, ram:graph", 0, 0},
    {"right", 'm', dashboard.zones[Z_RIGHT], "download:graph, upload:graph, ping:text, sensor:line", 0, 0},
    {"bottom", 'm', dashboard.zones[Z_BOTTOM], "cores:cores, disk:bar, battery:bar", 0, 0},
    {"width", 'f', &dashboard.width, "0.21", 0.1f, 0.4f},
    {"clock", 'b', &dashboard.clock, "1", 0, 0},
    {"graphHeight", 'f', &dashboard.graphHeight, "10", 2, 40},
    {"margin", 'f', &dashboard.margin, "4", 0, 200},
    {"topMargin", 'f', &dashboard.topMargin, "3", 0, 60},
    {"bottomMargin", 'f', &dashboard.bottomMargin, "30", 0, 60},
    {"secondsGap", 'f', &dashboard.secondsGap, "2", 0, 30},
    {"dateGap", 'f', &dashboard.dateGap, "1", 0, 30},
    {"clockGap", 'f', &dashboard.clockGap, "2", 0, 60},
    {"itemGap", 'f', &dashboard.itemGap, "2", 0, 30},
    {"barGap", 'f', &dashboard.barGap, "1", 0, 30},
    {"sideGap", 'f', &dashboard.sideGap, "5", 0, 100},
    {"bottomGap", 'f', &dashboard.bottomGap, "4", 0, 100},
    {"rows", 'f', &dashboard.rows, "90", 40, 200},
    {"fps", 'f', &dashboard.fps, "24", 1, 60},
    {"background", 'c', &dashboard.background, "#070b0c", 0, 0},
    {0}
};

/* -------------------------------- Pieces -------------------------------- */

typedef struct {
    int item, style;                    /* item -1: unknown name */
    int c, f, w, h;                     /* position; h = height of the graph */
    int placed;
    float smooth, limit, peak, sinceChange;   /* sliding bar, scale, and time since the last change */
    wchar_t text[32], prev[32], bad[24];
} Piece;

typedef struct { int c, f, w, h; } Box;

typedef struct {
    const LayoutCfg *v;
    Grid *g;                            /* only during advance */
    void *clock, *rain;
    Piece p[N_ZONES][MAX_PIECES];
    int n[N_ZONES];
    Box boxes[N_ZONES];
    SysData d;
    float cores[MAX_CORES];             /* usage of each core, smoothed */
    int settled;                        /* start with the final values, without animation */
    unsigned available;                   /* which items were available when placing */
    int tone[N_COLORS][NT], axis, label;  /* label: width of the titles next to a bar */
    int kana;                           /* graphs made of katakana */
    float t;
} Panel;

static int isName(const wchar_t *w, const char *name) {
    char t[32];
    return WideCharToMultiByte(CP_UTF8, 0, w, -1, t, sizeof t, NULL, NULL) && !_stricmp(modernName(t), name);
}

static void readList(Panel *p, int z) {
    wchar_t t[MAX_LIST + 2] = {0};      /* with two zeros at the end */
    wchar_t *o = t;
    for (const wchar_t *l = p->v->zones[z]; *l; l++) {      /* "cpu : graph" is the same as "cpu:graph" */
        if (*l == L':') while (o > t && wcschr(L" \t", o[-1])) o--;
        if (o > t && o[-1] == L':' && wcschr(L" \t", *l)) continue;
        *o++ = *l;
    }
    *o = 0;
    for (wchar_t *k = t + wcsspn(t, L", \t"), *next; *k && p->n[z] < MAX_PIECES; k = next + wcsspn(next, L", \t")) {
        next = k + wcscspn(k, L", \t");
        *next++ = 0;
        Piece *q = &p->p[z][p->n[z]++];
        wchar_t *style = wcschr(k, L':');
        if (style) *style++ = 0;
        q->item = -1;
        q->sinceChange = 9;
        for (int i = 0; i < N_ITEMS; i++) if (isName(k, ITEMS[i].id)) { q->item = i; q->style = ITEMS[i].style; }
        if (q->item < 0) { swprintf(q->bad, 24, L"%.20ls", k); q->style = F_TEXT; continue; }
        if (style && *style) {
            int which = -1;
            for (int i = 0; i < N_STYLES; i++) if (isName(style, STYLES[i])) which = i;
            if (which < 0) { q->item = -1; q->style = F_TEXT; swprintf(q->bad, 24, L"%.20ls", style); continue; }
            q->style = which;
        }
        if (q->style == F_CORES && q->item != D_CORES) q->style = F_GRAPH;
        if (q->item == D_UPTIME && q->style != F_NUMBER) q->style = F_TEXT;  /* it has no scale */
    }
}

static int isFlexible(const Piece *q) { return q->style == F_GRAPH || q->style == F_LINE || q->style == F_CORES; }
static int fixedHeight(const Piece *q, int w) {
    switch (q->style) {
    case F_TEXT: return 1;
    case F_BAR: return w >= 50 ? 1 : 2;
    case F_NUMBER: return 8;
    }
    return 3;                           /* title, axis and details; the graph is counted apart */
}
static int gapAfter(const LayoutCfg *v, const Piece *q) { return (int)(q->style == F_TEXT || q->style == F_BAR ? v->barGap : v->itemGap); }

/* Stacks the pieces of a zone. Graphs share the space left; if not everything fits, the last ones are dropped */
static void stack(Panel *p, int z) {
    const Box k = p->boxes[z];
    Piece *q = p->p[z];
    int n = p->n[z], flex, fixed, h = 0;
    for (int i = 0; i < n; i++) q[i].placed = 0;
    for (; n > 0; n--) {
        flex = fixed = 0;
        for (int i = 0, last = -1; i < n; i++) {
            if (q[i].item >= 0 && !p->d.d[q[i].item].available) continue;
            if (last >= 0) fixed += gapAfter(p->v, &q[last]);
            fixed += fixedHeight(&q[i], k.w);
            flex += isFlexible(&q[i]);
            last = i;
        }
        h = flex ? (k.h - fixed) / flex : 0;
        if (flex ? h >= 2 : fixed <= k.h) break;
    }
    if (h > (int)p->v->graphHeight) h = (int)p->v->graphHeight;
    int f = k.f;
    for (int i = 0; i < n; i++) {
        if (q[i].item >= 0 && !p->d.d[q[i].item].available) continue;
        q[i].placed = 1;
        q[i].c = k.c; q[i].f = f; q[i].w = k.w; q[i].h = h;
        f += fixedHeight(&q[i], k.w) + (isFlexible(&q[i]) ? h : 0) + gapAfter(p->v, &q[i]);
    }
}

/* The same, but side by side */
static void layRow(Panel *p, int z) {
    const Box k = p->boxes[z];
    const int gap = (int)p->v->bottomGap;
    int n = 0, i = 0, fits = (k.w + gap) / (22 + gap);
    for (int j = 0; j < p->n[z]; j++) {
        Piece *q = &p->p[z][j];
        q->placed = (q->item < 0 || p->d.d[q->item].available) && n < fits;
        n += q->placed;
    }
    if (!n) return;
    const int w = (k.w - gap * (n - 1)) / n;
    for (int j = 0; j < p->n[z]; j++) {
        Piece *q = &p->p[z][j];
        if (!q->placed) continue;
        q->c = k.c + i++ * (w + gap);
        q->w = w;
        q->h = k.h - 3;
        q->f = k.f + (isFlexible(q) ? 0 : (k.h - fixedHeight(q, w)) / 2);
    }
}

static void place(Panel *p) {
    p->available = 0;
    for (int i = 0; i < N_ITEMS; i++) if (p->d.d[i].available) p->available |= 1u << i;
    stack(p, Z_LEFT);
    stack(p, Z_RIGHT);
    layRow(p, Z_BOTTOM);
}

/* -------------------------------- Painting -------------------------------- */

static void put(Panel *p, int c, int f, wchar_t l, int color) {
    Grid *g = p->g;
    if (c >= 0 && c < g->cols && f >= 0 && f < g->rows) g->cells[f * g->cols + c] = (int16_t)glyph(l, color);
}

static int toneOf(const Panel *p, int color, float t) { return p->tone[color][(int)(clampf(t, 0, 1) * (NT - 1) + 0.5f)]; }

static unsigned scramble(unsigned x) { x ^= x >> 15; x *= 0x2c1b3c6d; x ^= x >> 12; x *= 0x297a2d39; return x ^ x >> 15; }

static int drawText(Panel *p, int c, int f, int max, const wchar_t *s, int color) {
    int n = 0;
    for (; s[n] && n < max; n++) if (s[n] != L' ') put(p, c + n, f, s[n], color);
    return n;
}

/* Digits that change flicker through random characters for a moment */
static void drawValue(Panel *p, const Piece *q, int right, int f, int max, int color) {
    const int n = (int)wcslen(q->text), m = (int)wcslen(q->prev);
    for (int i = 0; i < n && i < max; i++) {
        wchar_t l = q->text[n - 1 - i];
        int differs = i >= m || q->prev[m - 1 - i] != l;
        if (l == L' ') continue;
        if (differs && q->sinceChange < 0.12f + 0.05f * i) l = L"0123456789#%&*"[scramble((unsigned)(p->t * 24) * 31 + (unsigned)(i + f * 64)) % 14];
        put(p, right - 1 - i, f, l, color);
    }
}

static void drawTitle(Panel *p, const Piece *q, int color, int withValue) {
    wchar_t t[32];
    swprintf(t, 32, q->item == D_DISK ? L"%ls %lc" : L"%ls", tr(q->item), towupper(dataCfg.drive[0]));
    int n = drawText(p, q->c, q->f, q->w, t, toneOf(p, color, 1)), v = withValue ? (int)wcslen(q->text) : 0;
    if (v > q->w - n - 1) v = q->w - n - 1;
    if (v > 0) drawValue(p, q, q->c + q->w, q->f, v, toneOf(p, color, 1));
    for (int c = q->c + n + 1; c < q->c + q->w - v - (v > 0); c++) put(p, c, q->f, L'.', p->axis);
}

/* Height (0-1) of a reading: for network and ping the scale adapts to what is visible */
static float toScale(const Piece *q, float v) {
    switch (q->item) {
    case D_GPUTEMP: case D_SENSOR: return clampf((v - 20) / 80, 0, 1);
    case D_DOWNLOAD: case D_UPLOAD: case D_PING: return clampf(v / q->limit, 0, 1);
    }
    return clampf(v, 0, 1);
}

static void updateScale(const Panel *p, Piece *q, int w, float dt) {
    const Reading *d = &p->d.d[q->item];
    float max = q->item == D_PING ? 40 : 100 * 1024.0f;
    q->peak = 0;
    for (int i = d->n > w ? d->n - w : 0; i < d->n; i++) if (d->history[i] > q->peak) q->peak = d->history[i];
    if (q->peak > max) max = q->peak;
    max *= 1.1f;
    q->limit = q->limit <= 0 ? max : q->limit + (max - q->limit) * clampf(dt * 5, 0, 1);
}

static void fillGraph(Panel *p, const Piece *q, int c0, int f0, int w, int h, int color) {
    static const wchar_t FILL[] = L":=+*", CREST[] = L"#%8@", TIP[] = L".-=+*";
    const Reading *d = &p->d.d[q->item];
    for (int i = 0; i < w; i++) {
        const int j = d->n - w + i;     /* the latest reading, on the right edge */
        if (j < 0 || d->history[j] < 0) continue;
        const float a = toScale(q, d->history[j]) * h;
        const unsigned columnId = (unsigned)(d->total - w + i);  /* each column keeps its letters while it scrolls */
        for (int y = 0; y < h; y++) {
            const float rest = a - y, light = 0.12f + 0.55f * y / h;
            if (rest >= 1) {
                int crest = rest < 2.2f;
                if (p->kana) put(p, c0 + i, f0 + h - 1 - y, filmLetter(scramble(columnId * 57 + y) % 12), toneOf(p, color, light + (crest ? 0.33f : 0)) | FILM(1, 0));
                else put(p, c0 + i, f0 + h - 1 - y, crest ? CREST[scramble(columnId * 57 + y) & 3] : FILL[(int)clampf(4.0f * y / h, 0, 3)],
                    toneOf(p, color, light + (crest ? 0.33f : 0)));
            } else if (rest > 0.05f || !y) put(p, c0 + i, f0 + h - 1 - y, TIP[(int)clampf(rest * 5, 0, 4)], toneOf(p, color, 0.9f));
        }
    }
}

static void lineGraph(Panel *p, const Piece *q, int c0, int f0, int w, int h, int color) {
    const Reading *d = &p->d.d[q->item];
    int prev = -1;
    for (int i = 0; i < w; i++) {
        const int j = d->n - w + i;
        if (j < 0 || d->history[j] < 0) { prev = -1; continue; }
        const int y = (int)((1 - toScale(q, d->history[j])) * (h - 1) + 0.5f);
        if (prev >= 0) for (int k = (prev < y ? prev : y) + 1; k < (prev > y ? prev : y); k++) put(p, c0 + i, f0 + k, L'|', toneOf(p, color, 0.5f));
        for (int k = y + 1; k < h; k++) if ((k + d->total + i) % 3 == 0 && k > prev) put(p, c0 + i, f0 + k, L'.', toneOf(p, color, 0.12f));
        put(p, c0 + i, f0 + y, i == w - 1 ? L'@' : prev < 0 || prev == y ? L'=' : L'*', toneOf(p, color, 0.55f + 0.45f * i / w));
        prev = y;
    }
}

static void drawAxis(Panel *p, int c, int f, int w) {
    for (int i = 0; i < w; i++) put(p, c + i, f, (w - 1 - i) % 10 ? L'-' : L'+', p->axis);
}

static void drawBar(Panel *p, int c, int f, int w, float v, int color) {
    if (w < 4) return;
    put(p, c, f, L'[', p->tone[C_TEXT][NT - 1]);
    put(p, c + w - 1, f, L']', p->tone[C_TEXT][NT - 1]);
    const float filled = v * (w - 2);
    for (int i = 0; i < w - 2; i++) {
        const float x = filled - i;
        if (x > 0.15f) put(p, c + 1 + i, f, x >= 1 ? L'#' : L"-=+*"[(int)clampf(x * 4, 0, 3)], toneOf(p, color, 0.3f + 0.7f * i / (w - 2)));
        else put(p, c + 1 + i, f, L'.', p->axis);
    }
}

/* Digits of 3x5 dots; each dot is two letters wide */
static int dotPattern(wchar_t l, uint16_t *q) {
    static const struct { wchar_t l; uint16_t q; int w; } P[] = {
        {L'0', 075557, 3}, {L'1', 026227, 3}, {L'2', 071747, 3}, {L'3', 071717, 3}, {L'4', 055711, 3}, {L'5', 074717, 3},
        {L'6', 074757, 3}, {L'7', 071122, 3}, {L'8', 075757, 3}, {L'9', 075717, 3}, {L'%', 051245, 3}, {L'-', 000700, 3},
        {L'\u00B0', 075700, 3}, {L',', 000024, 2}, {L'.', 000004, 1},
    };
    for (size_t i = 0; i < sizeof P / sizeof *P; i++) if (P[i].l == l) { *q = P[i].q; return P[i].w; }
    *q = 0;
    return 1;
}

static int drawNumber(Panel *p, const Piece *q, int max, const wchar_t *s, int color) {
    int c = q->c;
    for (int i = 0; s[i]; i++) {
        uint16_t b;
        const int w = dotPattern(s[i], &b);
        if (c + w * 2 > q->c + max) break;
        for (int y = 0; y < 5; y++) for (int x = 0; x < w * 2; x++) {
            if (!(b >> ((4 - y) * 3 + 2 - x / 2) & 1)) continue;
            unsigned r = scramble((unsigned)(c + x + y * 200) + (q->sinceChange < 0.25f ? (unsigned)(p->t * 20) * 977 : 0));
            if (q->sinceChange < 0.25f && r % 3 == 0) put(p, c + x, q->f + 2 + y, L".:*o"[r >> 8 & 3], toneOf(p, color, 0.5f));
            else put(p, c + x, q->f + 2 + y, L"#%@8"[r >> 4 & 3], toneOf(p, color, 1 - 0.12f * y));
        }
        c += w * 2 + 2;
    }
    return c - q->c;
}

static void drawCores(Panel *p, const Piece *q, int color) {
    const int n = p->d.nCores;
    if (!n) return;
    const int group = (n * 2 + q->w - 1) / q->w, m = (n + group - 1) / group, step = q->w / m;  /* if they do not fit, in groups */
    const int width = step > 2 ? step - 1 : 1, x0 = q->c + (q->w - step * m + step - width) / 2;
    for (int i = 0; i < m; i++) {
        float v = 0;
        for (int j = i * group; j < (i + 1) * group && j < n; j++) if (p->cores[j] > v) v = p->cores[j];
        const float a = v * q->h;
        for (int y = 0; y < q->h; y++) for (int x = 0; x < width; x++) {
            const float rest = a - y;
            if (rest >= 1) put(p, x0 + i * step + x, q->f + q->h - y, L'#', toneOf(p, color, 0.25f + 0.75f * y / q->h));
            else if (rest > 0.1f || !y) put(p, x0 + i * step + x, q->f + q->h - y, L".-=+*"[(int)clampf(rest * 5, 0, 4)], toneOf(p, color, 0.6f));
        }
    }
}

static void paintPiece(Panel *p, Piece *q, float dt) {
    if (q->item < 0) {
        wchar_t t[48];
        swprintf(t, 48, L"UNKNOWN: %ls", q->bad);
        drawText(p, q->c, q->f, q->w, t, toneOf(p, C_WARNING, 1));
        return;
    }
    const Reading *d = &p->d.d[q->item];
    const int color = d->warning ? C_WARNING : ITEMS[q->item].color, gray = p->tone[C_TEXT][NT - 1];
    const wchar_t *newText = d->text;
    if (wcscmp(q->text, newText)) { wcscpy(q->prev, q->text); wcscpy(q->text, newText); q->sinceChange = p->settled ? 9 : 0; }
    q->sinceChange += dt;
    q->smooth += ((d->value > 0 ? d->value : 0) - q->smooth) * (p->settled ? 1 : clampf(dt * 6, 0, 1));
    const int isNetwork = q->item == D_DOWNLOAD || q->item == D_UPLOAD;

    switch (q->style) {
    case F_TEXT: drawTitle(p, q, color, 1); return;
    case F_BAR: {
        float v = q->smooth;
        if (isNetwork) { updateScale(p, q, 60, dt); v = d->n ? toScale(q, d->history[d->n - 1]) : 0; }
        if (fixedHeight(q, q->w) == 2) { drawTitle(p, q, color, 1); drawBar(p, q->c, q->f + 1, q->w, v, color); return; }
        wchar_t t[32];
        swprintf(t, 32, q->item == D_DISK ? L"%ls %lc" : L"%ls", tr(q->item), towupper(dataCfg.drive[0]));
        drawText(p, q->c, q->f, p->label, t, toneOf(p, color, 1));
        /* On the right, the details if any: "11.4 / 16 GB" says more than a percentage */
        const wchar_t *s = q->item == D_RAM || q->item == D_VRAM || q->item == D_DISK ? d->extra : d->text;
        const int n = (int)wcslen(s) < 16 ? (int)wcslen(s) : 16;
        drawBar(p, q->c + p->label + 1, q->f, q->w - p->label - 18, v, color);
        drawText(p, q->c + q->w - n, q->f, 16, s, gray);
        return;
    }
    case F_NUMBER: {
        drawTitle(p, q, color, 0);
        const wchar_t *u = wcschr(d->text, L' ');
        if ((isNetwork || q->item == D_PING) && u) { int n = (int)wcslen(u); drawText(p, q->c + q->w - n, q->f, n, u, toneOf(p, color, 1)); }
        const int used = drawNumber(p, q, q->w, d->compact, color), freeSpace = q->w - used - 2;
        if (d->n && freeSpace >= 8) {   /* if there is room, its graph next to it */
            updateScale(p, q, freeSpace, dt);
            fillGraph(p, q, q->c + q->w - freeSpace, q->f + 2, freeSpace, 5, color);
        }
        drawText(p, q->c, q->f + 7, q->w, d->extra, gray);
        return;
    }
    }
    drawTitle(p, q, color, 1);
    if (q->style == F_CORES) drawCores(p, q, color);
    else {
        updateScale(p, q, q->w, dt);
        (q->style == F_LINE ? lineGraph : fillGraph)(p, q, q->c, q->f + 1, q->w, q->h, color);
    }
    drawAxis(p, q->c, q->f + q->h + 1, q->w);
    int n = drawText(p, q->c, q->f + q->h + 2, q->w, d->extra, gray);
    if (isNetwork) {                    /* what the top of the graph is worth */
        wchar_t t[24], s[40];
        formatSize(t, 24, q->peak);
        swprintf(s, 40, tr(T_PEAK), t);
        const int m = (int)wcslen(s);
        if (n + m + 2 <= q->w) drawText(p, q->c + q->w - m, q->f + q->h + 2, m, s, p->tone[C_TEXT][NT / 2]);
    }
}

/* -------------------------------- Layouts -------------------------------- */

static void destroy(void *e) {
    Panel *p = e;
    if (!p) return;
    clockDestroy(p->clock);
    rainDestroy(p->rain);
    free(p);
}

/* Fits the clock in a box: digits, seconds and date. Returns the rows it takes */
static int placeClock(Panel *p, const Grid *g, Box k, int centered) {
    ClockCfg c = clockCfg;
    const int date = c.date || !c.h24;  /* AM and PM go on the same line */
    const int gap = (int)p->v->secondsGap, dateGap = (int)p->v->dateGap;
    const int footer = 1 + (c.seconds ? gap + 1 : 0) + (date ? (c.seconds ? dateGap : gap) + 1 : 0);
    float height = k.w * 0.6f * 0.92f / 2.86f * 0.72f;  /* what the width allows... */
    int limit = (centered ? k.h * 6 / 10 : k.h / 3) - 5;    /* wider gaps do not shrink the digits while there is room */
    if (limit > k.h - footer) limit = k.h - footer;
    if (height > limit) height = (float)limit;      /* ...and what the height allows */
    if (height < 4) height = 4;
    const float y0 = (float)(k.f + (centered ? (int)(k.h - height - footer) / 2 : 0));
    c.size = height / g->rows;
    c.centerX = (k.c + k.w / 2.0f) / g->cols;
    c.centerY = (y0 + height / 2) / g->rows;
    c.textWidth = k.w;
    c.secondsGap = ceilf(height) - height + 1 + gap - !c.seconds;       /* without seconds, the date takes their place */
    if (c.secondsGap <= 0) c.secondsGap = 0.01f;    /* 0 would mean automatic */
    c.dateGap = c.seconds ? dateGap + 1 : 1;
    p->clock = clockCreate(g, &c);
    return (int)ceilf(height) + footer;
}

static Panel *newPanel(const LayoutCfg *v) {
    Panel *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->v = v;
    p->settled = refreshing;
    p->kana = filmLetters();
    /* Highlights go towards white, or towards black if the background is light */
    const int light = (v->background >> 16 & 255) * 3 + (v->background >> 8 & 255) * 6 + (v->background & 255) > 1280 ? 0 : 0xffffff;
    for (int c = 0; c < N_COLORS; c++) for (int i = 0; i < NT; i++) {
        float t = (float)i / (NT - 1);
        p->tone[c][i] = t < 0.75f ? mix(v->background, colors[c], 0.22f + 0.78f * t / 0.75f) : mix(colors[c], light, (t - 0.75f) * (c == C_TEXT ? 0 : 1.2f));
    }
    p->axis = mix(v->background, colors[C_TEXT], 0.42f);
    for (int z = 0; z < N_ZONES; z++) readList(p, z);
    p->label = (int)wcslen(tr(T_DISK)) + 2;
    for (int i = 0; i < N_ITEMS; i++) if ((int)wcslen(tr(i)) > p->label) p->label = (int)wcslen(tr(i));
    dataCfg.items = 0;
    for (int z = 0; z < N_ZONES; z++) for (int i = 0; i < p->n[z]; i++) if (p->p[z][i].item >= 0) dataCfg.items |= 1u << p->p[z][i].item;
    sysUse(&dataCfg);
    return p;
}

/* The rain goes around the texts, and dimmed behind the graphs */
static void quietRain(Panel *p, const Grid *g) {
    if (!p->rain) return;
    rainLoud(p->rain, g);
    if (p->clock) clockQuiet(p->clock, g, p->rain);
    for (int z = 0; z < N_ZONES; z++) for (int i = 0; i < p->n[z]; i++) {
        const Piece *q = &p->p[z][i];
        if (!q->placed) continue;
        const int c = q->c - 2, w = q->w + 4, h = fixedHeight(q, q->w);
        if (isFlexible(q)) {
            rainQuiet(p->rain, g, c, q->f - 1, w, 2, QUIET_EMPTY);
            rainQuiet(p->rain, g, c, q->f + 1, w, q->h, QUIET_DIM);
            rainQuiet(p->rain, g, c, q->f + 1 + q->h, w, h, QUIET_EMPTY);
        } else rainQuiet(p->rain, g, c, q->f - 1, w, h + 2, QUIET_EMPTY);
    }
}

static void *createColumn(const Grid *g) {
    Panel *p = newPanel(&column);
    if (!p) return NULL;
    const int m = (int)column.margin;
    int w = (int)(g->cols * column.width);
    if (w < 60) w = 60;
    if (w > g->cols - m - 1) w = g->cols - m - 1;
    if (w < 20) w = 20;
    Box k = {!isName(column.side, "left") ? g->cols - m - w : m, (int)column.topMargin, w, g->rows - (int)column.topMargin - (int)column.bottomMargin};
    if (column.clock) {
        int n = placeClock(p, g, k, 0) + (int)column.clockGap;
        if (!p->clock) { destroy(p); return NULL; }
        k.f += n; k.h -= n;
    }
    p->boxes[Z_RIGHT] = k;
    p->rain = rainCreate(g);
    quietRain(p, g);
    return p;
}

static void *createDashboard(const Grid *g) {
    Panel *p = newPanel(&dashboard);
    if (!p) return NULL;
    const int m = (int)dashboard.margin, top = (int)dashboard.topMargin, height = g->rows - top - (int)dashboard.bottomMargin;
    const int side = (int)dashboard.sideGap, below = (int)dashboard.clockGap;
    int w = (int)(g->cols * dashboard.width);
    if (w < 28) w = 28;
    const int wi = p->n[Z_LEFT] ? w : 0, wd = p->n[Z_RIGHT] ? w : 0;
    Box center = {m + wi + (wi ? side : 0), top, 0, height};
    center.w = g->cols - m - wd - (wd ? side : 0) - center.c;
    /* The bottom zone: tall if it has any graph, short if there are only bars */
    int ha = 0;
    for (int i = 0; i < p->n[Z_BOTTOM]; i++) {
        const Piece *q = &p->p[Z_BOTTOM][i];
        int h = fixedHeight(q, 30) + (isFlexible(q) ? 5 : 0);
        if (h > ha) ha = h;
    }
    if (center.w >= 64) {
        p->boxes[Z_LEFT] = (Box){m, top, wi, height};
        p->boxes[Z_RIGHT] = (Box){g->cols - m - wd, top, wd, height};
        p->boxes[Z_BOTTOM] = (Box){center.c, top + height - ha, center.w, ha};
        center.h -= ha + (ha ? below : 0);
    } else {                            /* portrait screen: clock on top, side panels below */
        const int total = g->cols - 2 * m, half = wi && wd ? (total - side) / 2 : total, hr = dashboard.clock ? height / 3 : 0;
        center = (Box){m, top, total, hr};
        p->boxes[Z_BOTTOM] = (Box){m, top + height - ha, total, ha};
        const Box sidePanel = {m, top + hr, half, height - hr - ha - (ha ? below : 0)};
        p->boxes[Z_LEFT] = p->boxes[Z_RIGHT] = sidePanel;
        if (wi) p->boxes[Z_RIGHT].c = m + total - half;
    }
    if (dashboard.clock) {
        placeClock(p, g, center, 1);
        if (!p->clock) { destroy(p); return NULL; }
    }
    p->rain = rainCreate(g);
    quietRain(p, g);
    return p;
}

static void advance(void *e, Grid *g, float dt, double t) {
    Panel *p = e;
    unsigned available = 0;
    (void)t;
    p->g = g;
    p->t += dt;
    rainAdvance(p->rain, g, dt);
    if (p->clock) clockAdvance(p->clock, g, dt);
    sysCopy(&p->d);
    if (p->d.version < 2) return;       /* usage is measured between two readings */
    for (int i = 0; i < N_ITEMS; i++) if (p->d.d[i].available) available |= 1u << i;
    if (available != p->available) { place(p); quietRain(p, g); }
    for (int i = 0; i < p->d.nCores; i++) p->cores[i] += (p->d.cores[i] - p->cores[i]) * (p->settled ? 1 : clampf(dt * 5, 0, 1));
    for (int z = 0; z < N_ZONES; z++) for (int i = 0; i < p->n[z]; i++) if (p->p[z][i].placed) paintPiece(p, &p->p[z][i], dt);
    p->settled = 0;
}

const Wallpaper COLUMN = {"column", L"Data column", COLUMN_SETTINGS, &column.fps, &column.rows, &column.background, NULL, createColumn, advance, destroy};
const Wallpaper DASHBOARD = {"dashboard", L"Dashboard", DASHBOARD_SETTINGS, &dashboard.fps, &dashboard.rows, &dashboard.background, NULL, createDashboard, advance, destroy};

void runDiagnostics(void) { sysUse(&dataCfg); sysDiagnostics(settingsReport()); }
