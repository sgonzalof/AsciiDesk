/* Language of the text shown on the wallpapers. The menu, the settings and the code are in English.
 * To add a language: a row in LANGUAGES and a column of TEXT. Consolas and Menlo must have its letters. */
#include "platform.h"
#include <stdatomic.h>

#define N_LANGUAGES 7
static const struct { const wchar_t *id, *name, *locale; wchar_t decimal; } LANGUAGES[N_LANGUAGES] = {
    {L"en", L"English", L"en-US", L'.'},
    {L"es", L"Español", L"es-ES", L','},
    {L"fr", L"Français", L"fr-FR", L','},
    {L"de", L"Deutsch", L"de-DE", L','},
    {L"it", L"Italiano", L"it-IT", L','},
    {L"pt", L"Português", L"pt-PT", L','},
    {L"ca", L"Català", L"ca-ES", L','},
};

/* Same order as LANGUAGES. Keep the % codes, in the same order. Titles: 10 letters at most */
static const wchar_t *const TEXT[N_TEXTS][N_LANGUAGES] = {
    [T_CPU] = {L"CPU", L"CPU", L"CPU", L"CPU", L"CPU", L"CPU", L"CPU"},
    [T_CORES] = {L"CORES", L"NÚCLEOS", L"CŒURS", L"KERNE", L"CORE", L"NÚCLEOS", L"NUCLIS"},
    [T_RAM] = {L"RAM", L"RAM", L"RAM", L"RAM", L"RAM", L"RAM", L"RAM"},
    [T_GPU] = {L"GPU", L"GPU", L"GPU", L"GPU", L"GPU", L"GPU", L"GPU"},
    [T_VRAM] = {L"VRAM", L"VRAM", L"VRAM", L"VRAM", L"VRAM", L"VRAM", L"VRAM"},
    [T_GPUTEMP] = {L"GPU TEMP", L"TEMP GPU", L"TEMP GPU", L"GPU-TEMP", L"TEMP GPU", L"TEMP GPU", L"TEMP GPU"},
    [T_SENSOR] = {L"SENSOR", L"SENSOR", L"CAPTEUR", L"SENSOR", L"SENSORE", L"SENSOR", L"SENSOR"},
    [T_DOWNLOAD] = {L"DOWNLOAD", L"BAJADA", L"RÉCEPTION", L"DOWNLOAD", L"DOWNLOAD", L"DOWNLOAD", L"BAIXADA"},
    [T_UPLOAD] = {L"UPLOAD", L"SUBIDA", L"ENVOI", L"UPLOAD", L"UPLOAD", L"UPLOAD", L"PUJADA"},
    [T_PING] = {L"PING", L"PING", L"PING", L"PING", L"PING", L"PING", L"PING"},
    [T_DISK] = {L"DISK", L"DISCO", L"DISQUE", L"DISK", L"DISCO", L"DISCO", L"DISC"},
    [T_BATTERY] = {L"BATTERY", L"BATERÍA", L"BATTERIE", L"AKKU", L"BATTERIA", L"BATERIA", L"BATERIA"},
    [T_UPTIME] = {L"UPTIME", L"ENCENDIDO", L"ALLUMÉ", L"LAUFZEIT", L"ACCESO DA", L"LIGADO HÁ", L"ENCÈS"},
    [T_PROCESSES] = {L"%u PROCESSES  %u THREADS", L"%u PROCESOS  %u HILOS", L"%u PROCESSUS  %u THREADS", L"%u PROZESSE  %u THREADS",
                     L"%u PROCESSI  %u THREAD", L"%u PROCESSOS  %u THREADS", L"%u PROCESSOS  %u FILS"},
    [T_BUSIEST] = {L"BUSIEST: %d %%", L"EL MÁS OCUPADO: %d %%", L"LE PLUS CHARGÉ : %d %%", L"HÖCHSTE LAST: %d %%",
                   L"IL PIÙ OCCUPATO: %d %%", L"O MAIS OCUPADO: %d %%", L"EL MÉS OCUPAT: %d %%"},
    [T_ASLEEP] = {L"ASLEEP", L"DORMIDA", L"EN VEILLE", L"INAKTIV", L"INATTIVA", L"INATIVA", L"INACTIVA"},
    [T_WIRED] = {L"WIRED", L"CABLE", L"CÂBLE", L"KABEL", L"CAVO", L"CABO", L"CABLE"},
    [T_CONNECTED] = {L"CONNECTED", L"CONECTADO", L"CONNECTÉ", L"VERBUNDEN", L"CONNESSO", L"LIGADO", L"CONNECTAT"},
    [T_RECEIVED] = {L"RECEIVED: %ls", L"RECIBIDO: %ls", L"REÇU : %ls", L"EMPFANGEN: %ls", L"RICEVUTI: %ls", L"RECEBIDO: %ls", L"REBUT: %ls"},
    [T_OFFLINE] = {L"OFFLINE", L"SIN CONEXIÓN", L"HORS LIGNE", L"OFFLINE", L"OFFLINE", L"SEM LIGAÇÃO", L"SENSE CONNEXIÓ"},
    [T_NOREPLY] = {L"NO REPLY", L"SIN RESPUESTA", L"PAS DE RÉPONSE", L"KEINE ANTWORT", L"NESSUNA RISPOSTA", L"SEM RESPOSTA", L"SENSE RESPOSTA"},
    [T_MSTO] = {L"MS TO %.30ls", L"MS HASTA %.30ls", L"MS VERS %.30ls", L"MS BIS %.30ls", L"MS VERSO %.30ls", L"MS ATÉ %.30ls", L"MS FINS A %.30ls"},
    [T_FREE] = {L"%ls FREE", L"%ls LIBRES", L"%ls LIBRES", L"%ls FREI", L"%ls LIBERI", L"%ls LIVRES", L"%ls LLIURES"},
    [T_PLUGGED] = {L"PLUGGED IN", L"ENCHUFADO", L"SUR SECTEUR", L"NETZBETRIEB", L"COLLEGATO", L"LIGADO À CORRENTE", L"ENDOLLAT"},
    [T_CHARGING] = {L"CHARGING", L"CARGANDO", L"EN CHARGE", L"LÄDT", L"IN CARICA", L"A CARREGAR", L"CARREGANT"},
    [T_UNPLUGGED] = {L"ON BATTERY", L"SIN ENCHUFAR", L"SUR BATTERIE", L"AKKUBETRIEB", L"A BATTERIA", L"A BATERIA", L"AMB BATERIA"},
    [T_HOURMIN] = {L"%u H %02u MIN", L"%u H %02u MIN", L"%u H %02u MIN", L"%u H %02u MIN", L"%u H %02u MIN", L"%u H %02u MIN", L"%u H %02u MIN"},
    [T_DAYHOUR] = {L"%u D %u H", L"%u D %u H", L"%u J %u H", L"%u T %u H", L"%u G %u H", L"%u D %u H", L"%u D %u H"},
    [T_HOURSON] = {L"HOURS ON", L"HORAS ENCENDIDO", L"HEURES ALLUMÉ", L"STUNDEN AN", L"ORE ACCESO", L"HORAS LIGADO", L"HORES ENCÈS"},
    [T_PEAK] = {L"PEAK %ls/s", L"TOPE %ls/s", L"MAX %ls/s", L"MAX %ls/s", L"MAX %ls/s", L"MÁX %ls/s", L"MÀX %ls/s"},
    [T_SAMPLE] = {L"SAMPLE GPU", L"GRÁFICA DE EJEMPLO", L"GPU D'EXEMPLE", L"BEISPIEL-GPU", L"GPU DI ESEMPIO", L"GPU DE EXEMPLO", L"GPU D'EXEMPLE"},
};

wchar_t language[MAX_TEXT + 1], oldLocale[MAX_TEXT + 1];
static wchar_t locale[MAX_LOCALE];
static atomic_int current;              /* the reading thread uses it too */

static wchar_t lower(wchar_t l) { return l >= L'A' && l <= L'Z' ? l + 32 : l; }
static int isAuto(const wchar_t *l) { return lower(l[0]) == L'a' && lower(l[1]) == L'u' && lower(l[2]) == L't' && lower(l[3]) == L'o' && !l[4]; }

static int find(const wchar_t *l) {
    for (int i = 0; i < N_LANGUAGES; i++) if (lower(l[0]) == LANGUAGES[i].id[0] && lower(l[1]) == LANGUAGES[i].id[1] && (!l[2] || l[2] == L'-')) return i;
    return -1;
}

/* Decides the language from the settings: "auto", "es", or with a region, "en-GB" */
void languageApply(void) {
    const wchar_t *l = *language ? language : *oldLocale ? oldLocale : L"auto";
    if (isAuto(l) || !isLocale(l)) {
        if (!systemLocale(locale)) wcscpy(locale, L"en-US");
    } else if (!l[2] && find(l) >= 0) wcscpy(locale, LANGUAGES[find(l)].locale);
    else swprintf(locale, MAX_LOCALE, L"%.80ls", l);
    int i = find(locale);
    current = i < 0 ? 0 : i;  /* no translation: English, but the date stays in its language */
}

const wchar_t *tr(int id) { return TEXT[id][current]; }
wchar_t decimalMark(void) { return LANGUAGES[current].decimal; }
const wchar_t *dateLocale(void) { return locale; }

/* For the menu: 0 is automatic, then the languages. NULL after the last one */
const wchar_t *languageName(int i) { return !i ? AUTOMATIC_LANGUAGE : i <= N_LANGUAGES ? LANGUAGES[i - 1].name : NULL; }
const wchar_t *languageId(int i) { return i ? LANGUAGES[i - 1].id : L"auto"; }
int languageChosen(void) {
    const wchar_t *l = *language ? language : *oldLocale ? oldLocale : L"auto";
    return isAuto(l) || !isLocale(l) ? 0 : find(l) + 1 ? find(l) + 1 : -1;
}
