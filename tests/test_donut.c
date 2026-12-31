/* The donut fills its place without gaps or writing outside the grid */
#include "../src/core.h"
#include "test.h"

void testDonut(void) {
    Grid g = {.W = 1280, .H = 720, .cw = 6, .ch = 10};
    g.cols = 214;
    g.rows = 72;
    DONUT.region(&g);
    const int n = g.cols * g.rows;
    int16_t *cells = malloc(sizeof *cells * (n + 2 * g.cols));
    void *d = DONUT.create(&g);
    CHECK(cells && d);
    if (!cells || !d) return;
    g.cells = cells + g.cols;
    for (int k = 0; k < 40; k++) {
        int drawn = 0, holes = 0;
        for (int i = 0; i < n + 2 * g.cols; i++) cells[i] = i < g.cols || i >= n + g.cols ? 777 : -1;
        DONUT.advance(d, &g, 0.04f, k * 0.7);
        for (int i = 0; i < g.cols; i++) CHECK(cells[i] == 777 && cells[n + g.cols + i] == 777);
        for (int i = g.cols + 1; i < n - g.cols - 1; i++) {
            const int16_t *c = &g.cells[i];
            drawn += *c >= 0;
            holes += *c < 0 && c[-1] >= 0 && c[1] >= 0 && c[-g.cols] >= 0 && c[g.cols] >= 0;
        }
        CHECK(drawn > n / 5);
        CHECK(holes <= 4);              /* its own hole gets this small when seen from the side */
    }
    DONUT.destroy(d);
    free(cells);
}
