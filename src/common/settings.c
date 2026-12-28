/* Reads and changes asciidesk.ini. Whatever is missing there keeps its built-in value */
#include "app.h"

const Wallpaper *const WALLPAPERS[] = {&DONUT, &CLOCK, &COLUMN, &DASHBOARD};
const int N_WALLPAPERS = sizeof WALLPAPERS / sizeof *WALLPAPERS;
const Wallpaper *wallpaper;
int demo;

int allMonitors, pauseOnBattery;
static const Setting GENERAL[] = {
    {"allMonitors", 'b', &allMonitors, "1", 0, 0},
    {"pauseOnBattery", 'b', &pauseOnBattery, "0", 0, 0},
    {"language", 't', language, "", 0, 0},
    {0}
};

/* If a value makes no sense, the previous one stays */
static void assign(const Setting *a, const char *v) {
    char t[MAX_TEXT + 1], *end;
    int n = 0;
    switch (a->type) {
    case 'f': case 'b': {
        snprintf(t, sizeof t, "%s", v);
        for (char *p = t; *p; p++) if (*p == ',') *p = '.';  /* accepts a decimal comma or point */
        float x = strtof(t, &end);
        if (a->type == 'f') { if (end != t) *(float *)a->target = clampf(x, a->min, a->max); }
        else if (end != t) *(int *)a->target = x != 0;
        else if (sameText(t, "true") || sameText(t, "si")) *(int *)a->target = 1;
        else if (sameText(t, "false") || sameText(t, "no")) *(int *)a->target = 0;
        break;
    }
    case 'c': {
        if (*v == '#') v++;
        long x = strtol(v, &end, 16);
        if (end - v == 6) *(int *)a->target = (int)x;
        break;
    }
    case 'l':                           /* printable ASCII only */
        for (; *v && n < MAX_TEXT; v++) if (*v >= 32 && *v < 127) t[n++] = *v;
        t[n] = 0;
        if (n) memcpy(a->target, t, n + 1);
        break;
    case 't': {
        wchar_t w[MAX_TEXT + 1];
        if (*v && toWide(w, MAX_TEXT + 1, v)) wcscpy(a->target, w);
        break;
    }
    case 'm':
        if (!toWide(a->target, MAX_LIST + 1, v)) *(wchar_t *)a->target = 0;
        break;
    }
}

static const Setting *section(const char *id) {
    if (!strcmp(id, "general")) return GENERAL;
    if (!strcmp(id, "data")) return DATA_SETTINGS;
    for (int i = 0; i < N_WALLPAPERS; i++) if (!strcmp(id, WALLPAPERS[i]->id)) return WALLPAPERS[i]->settings;
    return NULL;
}

static void readFile(void) {
    char l[512];
    const Setting *s = NULL;
    language[0] = oldLocale[0] = 0;
    for (const Setting *a = GENERAL; a->key; a++) assign(a, a->fallback);
    for (const Setting *a = DATA_SETTINGS; a->key; a++) assign(a, a->fallback);
    for (int i = 0; i < N_WALLPAPERS; i++) for (const Setting *a = WALLPAPERS[i]->settings; a->key; a++) assign(a, a->fallback);
    FILE *f = settingsOpen();
    if (!f) return;
    while (fgets(l, sizeof l, f)) {
        char *k = l, *v, *end;
        if (!strncmp(k, "\xEF\xBB\xBF", 3)) k += 3;
        while (*k == ' ' || *k == '\t') k++;
        if (*k == '[') {
            if ((end = strchr(k, ']'))) { *end = 0; s = section(modernName(k + 1)); }
            continue;
        }
        v = strchr(k, '=');
        if (!s || !v || *k == ';' || *k == '#') continue;
        for (end = v; end > k && (end[-1] == ' ' || end[-1] == '\t'); end--) {}
        *end = 0;
        for (v++; *v == ' ' || *v == '\t'; v++) {}
        if (*v == '"') {                /* anything goes between quotes, even ; */
            end = strchr(++v, '"');
            if (!end) continue;
        } else {
            end = v + strcspn(v, ";\r\n");
            while (end > v && (end[-1] == ' ' || end[-1] == '\t')) end--;
        }
        *end = 0;
        const char *name = modernName(k);
        for (const Setting *a = s; a->key; a++) if (!strcmp(a->key, name)) assign(a, v);
    }
    fclose(f);
}

void readSettings(void) { readFile(); languageApply(); }

/* Changes one setting of [general] in asciidesk.ini and leaves the rest of the file as it is */
int writeGeneral(const char *key, const char *value) {
    char *b = NULL;
    long n = 0;
    int okay = 0;
    settingsCreate();
    FILE *f = settingsOpen();
    if (!f) return 0;
    if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) >= 0 && n < 1 << 20 && (b = calloc(n + 1, 1))) {
        rewind(f);
        okay = fread(b, 1, n, f) == (size_t)n;
    }
    fclose(f);
    /* Find the section, and the old value inside it: [from, to) is what gets replaced */
    char *section = NULL, *from = NULL, *to = NULL;
    for (char *l = b; okay && *l; ) {
        char *end = l + strcspn(l, "\n"), *k = l;
        if (!strncmp(k, "\xEF\xBB\xBF", 3)) k += 3;
        k += strspn(k, " \t");
        if (*k == '[') {
            if (section) break;
            if (!strncmp(k, "[general]", 9)) section = *end ? end + 1 : end;
        } else if (section && !strncmp(k, key, strlen(key)) && k[strlen(key) + strspn(k + strlen(key), " \t")] == '=') {
            from = strchr(k, '=') + 1;
            from += strspn(from, " \t");
            to = from + strcspn(from, ";\r\n");
            while (to > from && (to[-1] == ' ' || to[-1] == '\t')) to--;
            break;
        }
        l = *end ? end + 1 : end;
    }
    if (okay && (f = settingsRewrite())) {
        if (from) {
            fwrite(b, 1, from - b, f);
            fputs(value, f);
            /* keep the comment in its column */
            int extra = (int)strlen(value) - (int)(to - from), pad = (int)strspn(to, " ");
            for (int i = extra; i < 0; i++) if (to[pad] == ';') fputc(' ', f);
            if (extra > 0 && to[pad] == ';') to += extra < pad - 1 ? extra : pad > 1 ? pad - 1 : 0;
            fwrite(to, 1, b + n - to, f);
        } else if (section) {
            fwrite(b, 1, section - b, f);
            fprintf(f, "%s = %s\r\n", key, value);
            fwrite(section, 1, b + n - section, f);
        } else {
            fprintf(f, "[general]\r\n%s = %s\r\n\r\n", key, value);
            char *start = !strncmp(b, "\xEF\xBB\xBF", 3) ? b + 3 : b;
            fwrite(start, 1, b + n - start, f);
        }
        okay = !ferror(f);
        okay = !fclose(f) && okay;
        okay = settingsReplace(okay);
    } else okay = 0;
    free(b);
    return okay;
}

const Wallpaper *findWallpaper(const char *id) {
    for (int i = 0; i < N_WALLPAPERS; i++) if (sameText(modernName(id), WALLPAPERS[i]->id)) return WALLPAPERS[i];
    return NULL;
}
