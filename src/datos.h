/* Datos del PC: los lee un hilo aparte, y solo mientras alguien los está mostrando */
#ifndef DATOS_H
#define DATOS_H
#include "nucleo.h"

#define HISTORIA 400
#define MAX_NUCLEOS 128
enum { D_CPU, D_NUCLEOS, D_RAM, D_GPU, D_VRAM, D_TEMPGPU, D_SENSOR, D_BAJADA, D_SUBIDA, D_PING, D_DISCO, D_BATERIA, D_ENCENDIDO, N_DATOS };

typedef struct {
    int hay;                            /* 0 = este PC no lo da */
    float valor;                        /* 0-1 para barras; -1 si no tiene sentido */
    wchar_t texto[32], corto[12], extra[48];        /* "34 %", "34%" y detalle */
    float historia[HISTORIA];           /* la más reciente, la última; en unidades del dato */
    int n;
    int aviso;                          /* pasa del límite fijado en [datos] */
} Dato;

typedef struct {
    int version;                        /* cambia con cada lectura */
    Dato d[N_DATOS];
    float nucleos[MAX_NUCLEOS];
    int nNucleos;
} Datos;

typedef struct { float cada, avisoUso, avisoTemp, avisoBateria; wchar_t ping[MAX_LISTA + 1], unidad[MAX_LETRAS + 1]; } CfgDatos;

void datosUsar(const CfgDatos *);       /* arranca el hilo o le cambia los ajustes */
void datosTamano(wchar_t *t, int n, double bytes);         /* "4,2 GB" */
int datosCopiar(Datos *);               /* copia lo último si es nuevo; llamarla mantiene despierto el hilo */
void datosDiagnostico(void);             /* abre en el Bloc de notas qué responde cada sensor */
#endif
