/* Lo que comparten el núcleo y los fondos. Un fondo nuevo es un archivo .c que rellena un
 * "Fondo" y se añade a la lista FONDOS de nucleo.c. */
#ifndef NUCLEO_H
#define NUCLEO_H
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VUELTA 6.28318530718f
#define MAX_LETRAS 64
#define MAX_LISTA 256

/* Rejilla de letras. Cada celda guarda el número de un glifo, o -1 si está vacía.
 * Puede cubrir solo una región de la pantalla: c0 y f0 dicen dónde empieza. */
typedef struct {
    int W, H, cw, ch;                   /* pantalla y celda, en píxeles */
    int c0, f0, cols, filas;            /* región que se dibuja, en celdas */
    int16_t *celdas;
} Rejilla;

/* Una línea del .ini. Tipos: f número, b sí/no, c color, l letras ASCII, t texto, m texto largo */
typedef struct {
    const char *clave;
    char tipo;
    void *destino;                      /* float, int, int 0xRRGGBB, char[65], wchar_t[65] o wchar_t[257] */
    const char *defecto;
    float min, max;
} Ajuste;

typedef struct {
    const char *id;                     /* sección del .ini */
    const wchar_t *nombre;              /* texto del menú */
    const Ajuste *ajustes;              /* termina en {0} */
    const float *fps, *filas;
    const int *color;                   /* fondo de la pantalla */
    void (*region)(Rejilla *);          /* opcional: reduce c0, f0, cols y filas */
    void *(*crear)(const Rejilla *);    /* aquí se llama a glifo(); NULL si falla */
    void (*avanzar)(void *, Rejilla *, float dt, double t);
    void (*soltar)(void *);
} Fondo;

int glifo(wchar_t letra, int color);    /* número de una letra de un color; se puede pedir en cualquier momento */

static inline float limitar(float v, float a, float b) { return v < a ? a : v > b ? b : v; }

static inline int mezclar(int a, int b, float t) {
    int r = 0;
    for (int d = 16; d >= 0; d -= 8) {
        int x = a >> d & 255, y = b >> d & 255;
        r |= (int)(x + (y - x) * t + 0.5f) << d;
    }
    return r;
}

/* Color en la posición t (0-1) de una lista */
static inline int degradado(const int *c, int n, float t) {
    float p = limitar(t, 0, 1) * (n - 1);
    int i = (int)p;
    if (i > n - 2) i = n - 2;
    return mezclar(c[i], c[i + 1], p - i);
}

float azar(float a, float b);

/* El reloj de granos, para usarlo dentro de otros fondos */
typedef struct {
    float fps, filas, tamano, centroX, centroY, viento, sueltos;
    int h24, fecha, segundos, fondo, color[4];
    wchar_t idioma[MAX_LETRAS + 1], letra[MAX_LETRAS + 1];
    int anchoTexto, sepFecha;           /* en columnas y filas; 0 = automático */
    float sepSegundos;
} CfgReloj;
extern CfgReloj cfgReloj;               /* lo que diga la sección [reloj] */
void *relojCrear(const Rejilla *, const CfgReloj *);
void relojAvanzar(void *, Rejilla *, float dt);
void relojSoltar(void *);

extern const Ajuste AJUSTES_DATOS[];    /* sección [datos], común a las vistas con datos */
void diagnosticar(void);
extern int demo;                        /* datos inventados, para probar */
extern const Fondo DONUT, RELOJ, COLUMNA, CABINA;
#endif
