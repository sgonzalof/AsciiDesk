/* Bitmaps and text, with GDI */
#include "win.h"

typedef struct { HDC dc; HBITMAP bitmap; HGDIOBJ old; } Native;

HDC canvasDC(const Canvas *c) { return ((Native *)c->native)->dc; }

int canvasCreate(Canvas *c, int w, int h, int onScreen) {
    (void)onScreen;
    memset(c, 0, sizeof *c);
    Native *n = calloc(1, sizeof *n);
    if (!n) return 0;
    BITMAPINFO b = {0};
    b.bmiHeader.biSize = sizeof b.bmiHeader;
    b.bmiHeader.biWidth = w;
    b.bmiHeader.biHeight = -h;          /* negative: the first row is the top one */
    b.bmiHeader.biPlanes = 1;
    b.bmiHeader.biBitCount = 32;
    n->dc = CreateCompatibleDC(NULL);
    n->bitmap = CreateDIBSection(n->dc, &b, DIB_RGB_COLORS, (void **)&c->px, NULL, 0);
    if (!n->dc || !n->bitmap) {
        if (n->bitmap) DeleteObject(n->bitmap);
        if (n->dc) DeleteDC(n->dc);
        free(n);
        c->px = NULL;
        return 0;
    }
    n->old = SelectObject(n->dc, n->bitmap);
    c->w = c->stride = w;
    c->h = h;
    c->native = n;
    return 1;
}

void canvasDestroy(Canvas *c) {
    Native *n = c->native;
    if (n) {
        SelectObject(n->dc, n->old);
        DeleteDC(n->dc);
        DeleteObject(n->bitmap);
        free(n);
    }
    memset(c, 0, sizeof *c);
}

static COLORREF toRef(int c) { return RGB(c >> 16 & 255, c >> 8 & 255, c & 255); }

void canvasFill(Canvas *c, int color) {
    const RECT r = {0, 0, c->w, c->h};
    HBRUSH b = CreateSolidBrush(toRef(color));
    FillRect(canvasDC(c), &r, b);
    DeleteObject(b);
    GdiFlush();
}

static HDC target;
static HGDIOBJ oldFont;
static int cellW, cellH, textH;

void lettersBegin(Canvas *c, int cw, int ch) {
    TEXTMETRICW tm;
    target = canvasDC(c);
    cellW = cw; cellH = ch;
    oldFont = SelectObject(target, CreateFontW(-ch, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                                               CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas"));
    GetTextMetricsW(target, &tm);
    textH = tm.tmHeight;
    SetBkMode(target, TRANSPARENT);
    SetTextAlign(target, TA_CENTER | TA_TOP);
}

void letterDraw(int x, int y, wchar_t letter, int color) {
    const RECT c = {x, y, x + cellW, y + cellH};
    const int accented = letter >= 0xC0 && letter <= 0xDE;  /* À-Þ: lowered a little so that the accent fits */
    SetTextColor(target, toRef(color));
    ExtTextOutW(target, x + cellW / 2, y + (accented && textH > cellH ? 0 : (cellH - textH) / 2), ETO_CLIPPED, &c, &letter, 1, NULL);
}

void lettersEnd(void) {
    DeleteObject(SelectObject(target, oldFont));
    GdiFlush();
}

void drawDigit(Canvas *c, wchar_t symbol, int size, int baseline, const wchar_t *font) {
    HDC dc = canvasDC(c);
    HGDIOBJ old = SelectObject(dc, CreateFontW(-size, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                                               CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS, font));
    SetTextAlign(dc, TA_CENTER | TA_BASELINE);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    TextOutW(dc, c->w / 2, baseline, &symbol, 1);
    DeleteObject(SelectObject(dc, old));
    GdiFlush();
}
