/* Visible area of a monitor, as rectangles that do not overlap */
#ifndef COVER_H
#define COVER_H
#include "core.h"

#define MAX_PARTS 64

typedef struct {
    RECT part[MAX_PARTS];
    int n;
    long long total;                    /* area at the start */
} Cover;

void coverStart(Cover *, RECT area);
void coverSubtract(Cover *, const RECT *window);
long long coverVisible(const Cover *);
int coverIsCovered(const Cover *);      /* 1 % or less is left, such as the gap between two snapped windows */
#endif
