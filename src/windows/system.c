/* Time, language, files and the reading thread */
#include "win.h"
#include <shellapi.h>

/* ------------------------------ Time and language ------------------------------ */

double seconds(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / f.QuadPart;
}

void timeNow(TimeOfDay *t) {
    SYSTEMTIME s;
    GetLocalTime(&s);
    *t = (TimeOfDay){s.wHour, s.wMinute, s.wSecond};
}

void dateToday(wchar_t *t, int n, const wchar_t *locale) {
    wchar_t day[48] = L"", month[48] = L"";
    SYSTEMTIME s;
    GetLocalTime(&s);
    GetDateFormatEx(locale, 0, &s, L"dddd", day, 48, NULL);
    if (!GetDateFormatEx(locale, DATE_MONTHDAY, &s, NULL, month, 48, NULL)) GetDateFormatEx(locale, 0, &s, L"d MMMM", month, 48, NULL);
    swprintf(t, n, L"%ls, %ls", day, month);
    CharUpperW(t);
}

const wchar_t *const AUTOMATIC_LANGUAGE = L"Automatic (same as Windows)";
int systemLocale(wchar_t locale[MAX_LOCALE]) { return GetUserDefaultLocaleName(locale, MAX_LOCALE); }
int isLocale(const wchar_t *l) { return IsValidLocaleName(l); }

int toWide(wchar_t *t, int n, const char *utf8) { return MultiByteToWideChar(CP_UTF8, 0, utf8, -1, t, n); }
int toUtf8(char *t, int n, const wchar_t *wide) { return WideCharToMultiByte(CP_UTF8, 0, wide, -1, t, n, NULL, NULL); }

/* -------------------------------- Files -------------------------------- */

void iniPath(wchar_t *r) {
    GetModuleFileNameW(NULL, r, MAX_PATH);
    wchar_t *b = wcsrchr(r, L'\\');
    wcscpy(b ? b + 1 : r, L"asciidesk.ini");
}

static void tempPath(wchar_t *r) { iniPath(r); wcscat(r, L".tmp"); }

FILE *settingsOpen(void) {
    wchar_t r[MAX_PATH + 16];
    iniPath(r);
    return _wfopen(r, L"rb");
}

/* From the copy embedded in the program */
void settingsCreate(void) {
    wchar_t r[MAX_PATH + 16];
    HRSRC h = FindResourceW(NULL, MAKEINTRESOURCEW(2), (LPCWSTR)RT_RCDATA);
    HGLOBAL g = h ? LoadResource(NULL, h) : NULL;
    iniPath(r);
    HANDLE f = g ? CreateFileW(r, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL) : INVALID_HANDLE_VALUE;
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD written;
    WriteFile(f, LockResource(g), SizeofResource(NULL, h), &written, NULL);
    CloseHandle(f);
}

int settingsChanged(void) {
    static FILETIME prev;
    WIN32_FILE_ATTRIBUTE_DATA d;
    wchar_t r[MAX_PATH + 16];
    iniPath(r);
    if (!GetFileAttributesExW(r, GetFileExInfoStandard, &d) || !CompareFileTime(&d.ftLastWriteTime, &prev)) return 0;
    prev = d.ftLastWriteTime;
    return 1;
}

FILE *settingsRewrite(void) {
    wchar_t r[MAX_PATH + 24];
    tempPath(r);
    return _wfopen(r, L"wb");
}

int settingsReplace(int okay) {
    wchar_t r[MAX_PATH + 16], temp[MAX_PATH + 24];
    iniPath(r);
    tempPath(temp);
    okay = okay && MoveFileExW(temp, r, MOVEFILE_REPLACE_EXISTING);
    if (!okay) DeleteFileW(temp);
    return okay;
}

static int reportPath(wchar_t *r) {
    DWORD n = GetTempPathW(MAX_PATH, r);
    if (!n || n > MAX_PATH) return 0;
    wcscat(r, L"asciidesk-diagnostics.txt");
    return 1;
}

FILE *reportOpen(void) {
    wchar_t r[MAX_PATH + 32];
    return reportPath(r) ? _wfopen(r, L"wb") : NULL;
}

void reportShow(void) {
    wchar_t r[MAX_PATH + 32];
    if (reportPath(r)) ShellExecuteW(NULL, L"open", L"notepad.exe", r, NULL, SW_SHOWNORMAL);
}

/* ----------------------------- Reading thread ----------------------------- */

static CRITICAL_SECTION lock;
static HANDLE wake;

static DWORD WINAPI run(void *work) {
    ((void (*)(void))work)();
    return 0;
}

void threadStart(void (*work)(void)) {
    InitializeCriticalSection(&lock);
    wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    CreateThread(NULL, 0, run, (void *)work, 0, NULL);
}

void dataLock(void) { EnterCriticalSection(&lock); }
void dataUnlock(void) { LeaveCriticalSection(&lock); }
void threadWake(void) { SetEvent(wake); }
void threadSleep(double s) { WaitForSingleObject(wake, s < 0 ? INFINITE : (DWORD)(s * 1000 + 0.5)); }
