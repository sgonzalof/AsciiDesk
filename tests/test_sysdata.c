/* The history of the graphs, and what the reading thread does when nobody is looking */
#include "../src/sysdata.c"
#include "test.h"

static void testHistory(void) {
    static SysData o;
    Reading *g = &o.d[D_GPU], *c = &o.d[D_CPU];
    const unsigned items = 1u << D_GPU | 1u << D_CPU;
    itemsNow(&o, items, 0, 1);
    record(g, 1);
    record(c, 1);
    for (int i = 1; i < 5; i++) {       /* covered: the GPU waits, and then its value takes the five columns */
        CHECK(itemsNow(&o, items, 1, 1) == 1u << D_CPU);
        record(c, 2);
    }
    CHECK(itemsNow(&o, items, 1, 1) == items && g->n == 1 && g->owed == 4);
    record(g, 3);
    record(c, 2);
    CHECK(g->n == 6 && g->total == 6 && g->n == c->n && g->owed == 0 && g->history[0] == 1);
    for (int i = 1; i < 6; i++) CHECK(g->history[i] == 3);
    /* back before its turn: it is read at once */
    itemsNow(&o, items, 1, 1);
    CHECK(itemsNow(&o, items, 0, 1) == items && g->owed == 1);
    /* a sensor that does not answer leaves a gap as long as the time it covers */
    g->available = 1; g->fresh = 0;
    dropStale(&o, items);
    CHECK(g->n == 8 && g->history[6] == -1 && g->history[7] == -1);
    /* with slow intervals, every item is always read */
    CHECK(itemsNow(&o, items, 1, 10) == items);
    /* the history never overflows */
    g->owed = 3 * HISTORY;
    record(g, 7);
    CHECK(g->n == HISTORY && g->history[0] == 7 && g->history[HISTORY - 1] == 7);
    record(g, 8);
    CHECK(g->n == HISTORY && g->history[HISTORY - 2] == 7 && g->history[HISTORY - 1] == 8);
    leaveGap(&o);
    CHECK(g->history[HISTORY - 1] == -1 && c->history[c->n - 1] == -1 && o.d[D_RAM].n == 0);
}

static Reading memory(void) {
    EnterCriticalSection(&lock);
    Reading r = sysData.d[D_RAM];
    LeaveCriticalSection(&lock);
    return r;
}

static int gaps(const Reading *r) { int n = 0; for (int i = 0; i < r->n; i++) n += r->history[i] < 0; return n; }

static void during(int ms, int how) {
    static SysData copy;
    for (int i = 0; i < ms; i += 20) {
        if (how == WATCHED) sysCopy(&copy);
        if (how == COVERED) sysCovered();
        Sleep(20);
    }
}

static void testThread(void) {
    DataCfg c = {.items = 1u << D_RAM, .whenCovered = 1, .every = 0.05f, .warnUsage = 101, .drive = L"C"};
    patience = 200;
    sysUse(&c);
    during(600, WATCHED);
    Reading a = memory();
    CHECK(a.n > 2 && gaps(&a) == 0);
    during(1000, COVERED);              /* windows on top: it goes on, with no gaps */
    Reading b = memory();
    CHECK(b.n > a.n + 6 && gaps(&b) == 0);
    during(600, NOBODY);                /* paused or locked: it stops... */
    a = memory();
    during(400, NOBODY);
    b = memory();
    CHECK(a.total == b.total);
    during(400, COVERED);               /* ...and returns with a gap, even if it is still covered */
    b = memory();
    CHECK(b.total > a.total + 2 && gaps(&b) == 1);
    c.whenCovered = 0;                  /* the setting is off: it stops here too */
    sysUse(&c);
    during(600, COVERED);
    a = memory();
    during(400, COVERED);
    b = memory();
    CHECK(a.total == b.total);
    during(400, WATCHED);
    b = memory();
    CHECK(b.total > a.total + 2 && gaps(&b) == 2);
}

void testData(void) {
    testHistory();
    testThread();
}
