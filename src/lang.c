/* Language of the text shown on the wallpapers. The menu, the settings and the code are in English.
 * To add a language: a row in LANGUAGES and a column of TEXT. Consolas must have its letters. */
#include "core.h"

#define N_LANGUAGES 2
static const struct { const wchar_t *id, *name, *locale; wchar_t decimal; } LANGUAGES[N_LANGUAGES] = {
    {L"en", L"English", L"en-US", L'.'},
    {L"es", L"Español", L"es-ES", L','},
};

/* Same order as LANGUAGES. Keep the % codes, in the same order. Titles: 10 letters at most */
static const wchar_t *const TEXT[N_TEXTS][N_LANGUAGES] = {
    [T_CPU] = {L"CPU", L"CPU"},
    [T_CORES] = {L"CORES", L"NÚCLEOS"},
    [T_RAM] = {L"RAM", L"RAM"},
    [T_GPU] = {L"GPU", L"GPU"},
    [T_VRAM] = {L"VRAM", L"VRAM"},
    [T_GPUTEMP] = {L"GPU TEMP", L"TEMP GPU"},
    [T_SENSOR] = {L"SENSOR", L"SENSOR"},
    [T_DOWNLOAD] = {L"DOWNLOAD", L"BAJADA"},
    [T_UPLOAD] = {L"UPLOAD", L"SUBIDA"},
    [T_PING] = {L"PING", L"PING"},
    [T_DISK] = {L"DISK", L"DISCO"},
    [T_BATTERY] = {L"BATTERY", L"BATERÍA"},
    [T_UPTIME] = {L"UPTIME", L"ENCENDIDO"},
    [T_PROCESSES] = {L"%u PROCESSES  %u THREADS", L"%u PROCESOS  %u HILOS"},
    [T_BUSIEST] = {L"BUSIEST: %d %%", L"EL MÁS OCUPADO: %d %%"},
    [T_ASLEEP] = {L"ASLEEP", L"DORMIDA"},
    [T_WIRED] = {L"WIRED", L"CABLE"},
    [T_CONNECTED] = {L"CONNECTED", L"CONECTADO"},
    [T_RECEIVED] = {L"RECEIVED: %ls", L"RECIBIDO: %ls"},
    [T_OFFLINE] = {L"OFFLINE", L"SIN CONEXIÓN"},
    [T_NOREPLY] = {L"NO REPLY", L"SIN RESPUESTA"},
    [T_MSTO] = {L"MS TO %.30ls", L"MS HASTA %.30ls"},
    [T_FREE] = {L"%ls FREE", L"%ls LIBRES"},
    [T_PLUGGED] = {L"PLUGGED IN", L"ENCHUFADO"},
    [T_CHARGING] = {L"CHARGING", L"CARGANDO"},
    [T_UNPLUGGED] = {L"ON BATTERY", L"SIN ENCHUFAR"},
    [T_HOURMIN] = {L"%u H %02u MIN", L"%u H %02u MIN"},
    [T_DAYHOUR] = {L"%u D %u H", L"%u D %u H"},
    [T_HOURSON] = {L"HOURS ON", L"HORAS ENCENDIDO"},
    [T_PEAK] = {L"PEAK %ls/s", L"TOPE %ls/s"},
    [T_SAMPLE] = {L"SAMPLE GPU", L"GRÁFICA DE EJEMPLO"},
};

wchar_t language[MAX_TEXT + 1], oldLocale[MAX_TEXT + 1];
static wchar_t locale[LOCALE_NAME_MAX_LENGTH];
static volatile LONG current;           /* the reading thread uses it too */

static int find(const wchar_t *l) {
    for (int i = 0; i < N_LANGUAGES; i++) if (!_wcsnicmp(l, LANGUAGES[i].id, 2) && (!l[2] || l[2] == L'-')) return i;
    return -1;
}

/* Decides the language from the settings: "auto", "es", or with a region, "en-GB" */
void languageApply(void) {
    const wchar_t *l = *language ? language : *oldLocale ? oldLocale : L"auto";
    if (!_wcsicmp(l, L"auto") || !IsValidLocaleName(l)) {
        if (!GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH)) wcscpy(locale, L"en-US");
    } else if (!l[2] && find(l) >= 0) wcscpy(locale, LANGUAGES[find(l)].locale);
    else swprintf(locale, LOCALE_NAME_MAX_LENGTH, L"%.80ls", l);
    int i = find(locale);
    if (i < 0) wcscpy(locale, LANGUAGES[i = 0].locale);     /* Windows in another language: everything in English */
    InterlockedExchange(&current, i);
}

const wchar_t *tr(int id) { return TEXT[id][current]; }
wchar_t decimalMark(void) { return LANGUAGES[current].decimal; }
const wchar_t *dateLocale(void) { return locale; }

/* For the menu: 0 is automatic, then the languages. NULL after the last one */
const wchar_t *languageName(int i) { return !i ? L"Automatic (same as Windows)" : i <= N_LANGUAGES ? LANGUAGES[i - 1].name : NULL; }
const wchar_t *languageId(int i) { return i ? LANGUAGES[i - 1].id : L"auto"; }
int languageIsKnown(const wchar_t *l) { return !_wcsicmp(l, L"auto") || (find(l) >= 0 && IsValidLocaleName(l)); }

int languageChosen(void) {
    const wchar_t *l = *language ? language : *oldLocale ? oldLocale : L"auto";
    return !_wcsicmp(l, L"auto") || !IsValidLocaleName(l) ? 0 : find(l) + 1 ? find(l) + 1 : -1;
}
