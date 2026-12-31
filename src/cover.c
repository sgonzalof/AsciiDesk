/* Which part of a monitor is still visible: starts with the whole area and takes windows away from it */
#include "cover.h"

void coverStart(Cover *c, RECT area) {
    c->part[0] = area;
    c->n = 1;
    c->total = coverVisible(c);
}

/* Splits each visible part around the window: above, below, left and right of it */
void coverSubtract(Cover *c, const RECT *w) {
    Cover o;
    o.n = 0;
    for (int i = 0; i < c->n; i++) {
        const RECT p = c->part[i];
        const RECT x = {p.left > w->left ? p.left : w->left, p.top > w->top ? p.top : w->top,
                        p.right < w->right ? p.right : w->right, p.bottom < w->bottom ? p.bottom : w->bottom};
        const int touches = x.left < x.right && x.top < x.bottom;
        if (o.n + (touches ? 4 : 1) > MAX_PARTS - (c->n - i - 1)) { o.part[o.n++] = p; continue; }   /* too many pieces: count it as visible */
        if (!touches) { o.part[o.n++] = p; continue; }
        if (p.top < x.top) o.part[o.n++] = (RECT){p.left, p.top, p.right, x.top};
        if (x.bottom < p.bottom) o.part[o.n++] = (RECT){p.left, x.bottom, p.right, p.bottom};
        if (p.left < x.left) o.part[o.n++] = (RECT){p.left, x.top, x.left, x.bottom};
        if (x.right < p.right) o.part[o.n++] = (RECT){x.right, x.top, p.right, x.bottom};
    }
    memcpy(c->part, o.part, sizeof *o.part * o.n);
    c->n = o.n;
}

long long coverVisible(const Cover *c) {
    long long a = 0;
    for (int i = 0; i < c->n; i++) a += (long long)(c->part[i].right - c->part[i].left) * (c->part[i].bottom - c->part[i].top);
    return a;
}

int coverIsCovered(const Cover *c) { return coverVisible(c) * 100 <= c->total; }
