/* The first versions, fondos.exe, had Spanish setting names. Those files still work: each old name
 * (section, setting, item, style or wallpaper) is read as its new one. */
#include "core.h"

static const char *const NAMES[][2] = {
    /* sections and wallpapers */
    {"reloj", "clock"}, {"columna", "column"}, {"cabina", "dashboard"}, {"datos", "data"},
    /* settings */
    {"todosLosMonitores", "allMonitors"}, {"pausarConBateria", "pauseOnBattery"}, {"idioma", "locale"},
    {"tamano", "size"}, {"centroX", "centerX"}, {"centroY", "centerY"}, {"filas", "rows"}, {"giroX", "spinX"}, {"giroZ", "spinZ"},
    {"caracteres", "characters"}, {"fondo", "background"}, {"colorSombra", "colorShadow"}, {"colorMedio", "colorMid"}, {"colorLuz", "colorLight"},
    {"formato24", "hours24"}, {"fecha", "date"}, {"segundos", "seconds"}, {"viento", "wind"}, {"granosSueltos", "looseGrains"}, {"letra", "font"},
    {"piezas", "items"}, {"lado", "side"}, {"ancho", "width"}, {"altoGrafica", "graphHeight"}, {"margen", "margin"}, {"margenAbajo", "bottomMargin"},
    {"izquierda", "left"}, {"derecha", "right"}, {"abajo", "bottom"}, {"cada", "interval"}, {"unidad", "drive"},
    {"avisoUso", "warnUsage"}, {"avisoTemp", "warnTemp"}, {"avisoBateria", "warnBattery"},
    {"colorBajada", "colorDownload"}, {"colorSubida", "colorUpload"}, {"colorDisco", "colorDisk"}, {"colorBateria", "colorBattery"},
    {"colorEncendido", "colorUptime"}, {"colorAviso", "colorWarning"}, {"colorTexto", "colorText"},
    /* items and styles */
    {"nucleos", "cores"}, {"tempgpu", "gputemp"}, {"bajada", "download"}, {"subida", "upload"}, {"disco", "disk"}, {"bateria", "battery"},
    {"encendido", "uptime"}, {"grafica", "graph"}, {"linea", "line"}, {"barra", "bar"}, {"cifra", "number"}, {"texto", "text"},
};

const char *modernName(const char *name) {
    for (size_t i = 0; i < sizeof NAMES / sizeof *NAMES; i++) if (!_stricmp(name, NAMES[i][0])) return NAMES[i][1];
    return name;
}
