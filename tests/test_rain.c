/* The rain of the Matrix theme */
#include "../src/core.h"
#include "test.h"

static void rainOn(int cols, int rows) {
    Grid g = {0};
    g.cols = cols;
    g.rows = rows;
    g.cells = malloc(sizeof(int16_t) * cols * rows);
    void *r = rainCreate(&g);
    CHECK(r != NULL);
    rainQuiet(r, &g, -5, 2, 25, 4, QUIET_EMPTY);
    rainQuiet(r, &g, cols - 3, rows - 2, 50, 50, QUIET_EMPTY);
    int drawn = 0, inside = 0, full = 0;
    for (int i = 0; i < 400; i++) {
        memset(g.cells, 255, sizeof(int16_t) * cols * rows);
        g.cells[0] = -7;
        rainAdvance(r, &g, 1 / 24.0f);
        for (int f = 0; f < rows; f++) for (int c = 0; c < cols; c++) {
            const int v = g.cells[f * cols + c], empty = (f >= 2 && f < 6 && c < 20) || (f >= rows - 2 && c >= cols - 3);
            if (v >= 0) { drawn++; inside += empty; }
            full += v < -1 && v != -7;
        }
    }
    CHECK(drawn > 400 && inside == 0 && full == 0);
    rainDestroy(r);
    free(g.cells);
}

/* The parts of a large letter, one next to another, are the whole letter */
static void paint(void) {
    enum { W = 9, H = 15 };
    static uint32_t px[H * 2][W * 2];
    const wchar_t l = filmLetter(0);
    int bright = 0, outside = 0;
    for (int i = 0; i < 4; i++) filmPaint(&px[i / 2 * H][i % 2 * W], W * 2, W, H, l, 0x00ff00 | FILM(2, i), 0x000000);
    for (int y = 0; y < H * 2; y++) for (int x = 0; x < W * 2; x++) { bright += px[y][x] > 0x8000; outside += (px[y][x] & 0xff00ff) != 0; }
    CHECK(bright > 20 && bright < W * H * 3 && outside == 0);
    filmForget();
}

void testRain(void) {
    rain = 0;
    CHECK(rainCreate(&(Grid){.cols = 10, .rows = 10}) == NULL);
    rainAdvance(NULL, NULL, 0);
    rainDestroy(NULL);
    rain = 1;
    rainOn(275, 90);
    rainOn(150, 40);
    rainOn(30, 20);
    rainOn(135, 200);
    paint();
    rain = 0;
}
