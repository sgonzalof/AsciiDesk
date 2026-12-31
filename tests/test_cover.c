/* When the wallpaper is hidden by windows */
#include "../src/cover.h"
#include "test.h"

static int covered(const RECT *w, int n) {
    Cover c;
    coverStart(&c, (RECT){0, 0, 1920, 1040});
    for (int i = 0; i < n; i++) coverSubtract(&c, &w[i]);
    return coverIsCovered(&c);
}

/* Compares with a map of pixels */
static void testRandom(void) {
    static unsigned char seen[100][150];
    srand(7);
    for (int t = 0; t < 500; t++) {
        Cover c;
        memset(seen, 1, sizeof seen);
        coverStart(&c, (RECT){0, 0, 150, 100});
        for (int i = rand() % 8; i > 0; i--) {
            const int x = rand() % 170 - 10, y = rand() % 120 - 10;
            const RECT w = {x, y, x + rand() % 120, y + rand() % 90};
            coverSubtract(&c, &w);
            for (int b = 0; b < 100; b++) for (int a = 0; a < 150; a++) if (a >= w.left && a < w.right && b >= w.top && b < w.bottom) seen[b][a] = 0;
        }
        long long area = 0;
        for (int b = 0; b < 100; b++) for (int a = 0; a < 150; a++) area += seen[b][a];
        CHECK(coverVisible(&c) == area);
    }
}

void testCover(void) {
    CHECK(covered((RECT[]){{-8, -8, 1928, 1048}}, 1));
    CHECK(covered((RECT[]){{-7, 0, 967, 1047}, {953, 0, 1927, 1047}}, 2));
    CHECK(!covered((RECT[]){{-7, 0, 967, 1047}}, 1));
    CHECK(!covered((RECT[]){{1920, 0, 3840, 1040}}, 1));
    testRandom();
}
