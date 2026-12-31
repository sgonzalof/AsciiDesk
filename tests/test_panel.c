/* Lists of items and where each piece goes */
#include "../src/panel.c"
#include "test.h"

static Panel *panelWith(LayoutCfg *v, const wchar_t *list) {
    Panel *p = calloc(1, sizeof *p);
    if (!p) exit(1);
    wcscpy(v->zones[Z_RIGHT], list);
    p->v = v;
    readList(p, Z_RIGHT);
    for (int i = 0; i < N_ITEMS; i++) p->d.d[i].available = 1;
    return p;
}

static void testList(void) {
    static LayoutCfg v;
    Panel *p = panelWith(&v, L"cpu, gpu : number ,RAM:barra, uptime:graph, what, disk:wrong");
    const Piece *q = p->p[Z_RIGHT];
    CHECK(p->n[Z_RIGHT] == 6);
    CHECK(q[0].item == D_CPU && q[0].style == F_GRAPH);
    CHECK(q[1].item == D_GPU && q[1].style == F_NUMBER);
    CHECK(q[2].item == D_RAM && q[2].style == F_BAR);
    CHECK(q[3].item == D_UPTIME && q[3].style == F_TEXT);   /* it has no scale */
    CHECK(q[4].item == -1 && !wcscmp(q[4].bad, L"what"));
    CHECK(q[5].item == -1 && !wcscmp(q[5].bad, L"wrong"));
    free(p);
}

/* Whatever the height, the pieces stay inside the box and do not overlap */
static void testStack(void) {
    static LayoutCfg v = {.graphHeight = 10, .itemGap = 2, .barGap = 1};
    Panel *p = panelWith(&v, L"cpu:graph, gpu:number, ram:bar, ping:line, uptime, cores, disk:bar");
    int all = 0;
    for (int h = 1; h < 90; h++) {
        p->boxes[Z_RIGHT] = (Box){0, 5, 60, h};
        stack(p, Z_RIGHT);
        int next = 5, placed = 0;
        for (int i = 0; i < p->n[Z_RIGHT]; i++) {
            const Piece *q = &p->p[Z_RIGHT][i];
            if (!q->placed) continue;
            placed++;
            CHECK(q->f >= next);
            next = q->f + fixedHeight(q, q->w) + (isFlexible(q) ? q->h : 0);
            CHECK(next <= 5 + h);
        }
        all |= placed == p->n[Z_RIGHT];
    }
    CHECK(all);                         /* with enough room, nothing is dropped */
    free(p);
}

static void testDigits(void) {
    uint16_t dots;
    for (const wchar_t *l = L"0123456789%-,.\u00B0"; *l; l++) { dotPattern(*l, &dots); CHECK(dots); }
}

void testPanel(void) {
    testList();
    testStack();
    testDigits();
}
