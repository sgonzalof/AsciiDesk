/* What the common code offers to the program of each system, which owns the window, the menu and the loop */
#ifndef APP_H
#define APP_H
#include "platform.h"

/* ------------------------------ Settings (settings.c) ------------------------------ */

extern const Wallpaper *const WALLPAPERS[];
extern const int N_WALLPAPERS;
extern const Wallpaper *wallpaper;      /* the current one. Free the views before changing it */
extern int allMonitors, pauseOnBattery;

const Wallpaper *findWallpaper(const char *id);             /* NULL if there is none */
void readSettings(void);
int writeGeneral(const char *key, const char *value);       /* one setting of [general]; the rest of the file stays as it is */

/* ------------------------------ Drawing (render.c) ------------------------------ */

#define MAX_VIEWS 8
#define MAX_FRAMES 3

/* A picture of the wallpaper, and which letters it shows */
typedef struct { Canvas canvas; int16_t *cells; } Frame;

/* One per monitor. Empty when it is all zeros */
typedef struct {
    Grid r;
    Frame frames[MAX_FRAMES];
    Canvas atlas;
    int painted;                        /* glyphs already in the atlas */
    void *state;                        /* whatever the wallpaper needs to remember */
} View;

int viewPrepare(View *, int W, int H, int nFrames);         /* also to start again with another size or other settings */
void viewFree(View *);
void viewAdvance(View *, float dt);                         /* decides the letters of the next frame */

/* Brings one of the frames up to date. "changed", if any, gets each area it touched, in pixels of the canvas */
void viewPaint(View *, int frame, void (*changed)(void *, int x, int y, int w, int h), void *);
void forgetGlyphs(void);                                    /* only with no view prepared, or right before preparing them all */

/* Frames per second, from the times given by seconds() */
void paceReset(double now);                                 /* at the start, and while nothing is visible */
int paceDue(double now, float *dt);                         /* is it time for a frame? */
double paceWait(double now);
#endif
