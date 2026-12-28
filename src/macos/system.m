/* Time, language, files and the reading thread */
#import "mac.h"
#include <pthread.h>
#include <sys/stat.h>
#include <time.h>

/* ------------------------------ Time and language ------------------------------ */

double seconds(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1e9; }

void timeNow(TimeOfDay *t) {
    const time_t now = time(NULL);
    struct tm s;
    localtime_r(&now, &s);
    *t = (TimeOfDay){s.tm_hour, s.tm_min, s.tm_sec};
}

void dateToday(wchar_t *t, int n, const wchar_t *locale) {
    @autoreleasepool {
        char id[MAX_LOCALE * 4];
        *t = 0;
        if (!toUtf8(id, sizeof id, locale)) return;
        NSLocale *l = [NSLocale localeWithLocaleIdentifier:@(id)];
        NSDateFormatter *f = [NSDateFormatter new];
        f.locale = l;
        f.dateFormat = @"EEEE";
        NSString *day = [f stringFromDate:NSDate.date];
        f.dateFormat = [NSDateFormatter dateFormatFromTemplate:@"MMMMd" options:0 locale:l];
        NSString *text = [[NSString stringWithFormat:@"%@, %@", day, [f stringFromDate:NSDate.date]] uppercaseStringWithLocale:l];
        toWide(t, n, text.UTF8String);
    }
}

const wchar_t *const AUTOMATIC_LANGUAGE = L"Automatic (same as macOS)";

int systemLocale(wchar_t locale[MAX_LOCALE]) {
    @autoreleasepool {
        NSString *l = NSLocale.preferredLanguages.firstObject;
        return l && toWide(locale, MAX_LOCALE, l.UTF8String);
    }
}

int isLocale(const wchar_t *l) {
    @autoreleasepool {
        char id[MAX_TEXT * 4 + 1];
        if (!toUtf8(id, sizeof id, l)) return 0;
        NSString *language = [NSLocale componentsFromLocaleIdentifier:@(id)][NSLocaleLanguageCode];
        return language && [NSLocale.ISOLanguageCodes containsObject:language];
    }
}

int toWide(wchar_t *t, int n, const char *utf8) {
    @autoreleasepool {
        NSData *d = [@(utf8) dataUsingEncoding:NSUTF32LittleEndianStringEncoding];
        const int length = (int)(d.length / sizeof *t);
        if (!d || length >= n) return 0;
        memcpy(t, d.bytes, d.length);
        t[length] = 0;
        return length + 1;
    }
}

int toUtf8(char *t, int n, const wchar_t *wide) {
    @autoreleasepool {
        NSString *s = [[NSString alloc] initWithBytes:wide length:wcslen(wide) * sizeof *wide encoding:NSUTF32LittleEndianStringEncoding];
        return s && [s getCString:t maxLength:n encoding:NSUTF8StringEncoding] ? (int)strlen(t) + 1 : 0;
    }
}

/* -------------------------------- Files -------------------------------- */

/* Not next to the program, like on Windows: writing inside a signed app breaks its signature */
NSURL *iniURL(void) {
    static NSURL *u;
    if (!u) {
        NSURL *folder = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject;
        u = [folder URLByAppendingPathComponent:@"AsciiDesk/asciidesk.ini"];
    }
    return u;
}

static NSURL *tempURL(void) { return [iniURL() URLByAppendingPathExtension:@"tmp"]; }

FILE *settingsOpen(void) { return fopen(iniURL().fileSystemRepresentation, "rb"); }

void settingsCreate(void) {
    NSURL *original = [NSBundle.mainBundle URLForResource:@"asciidesk" withExtension:@"ini"];
    NSData *d = original ? [NSData dataWithContentsOfURL:original] : nil;
    [NSFileManager.defaultManager createDirectoryAtURL:iniURL().URLByDeletingLastPathComponent withIntermediateDirectories:YES attributes:nil error:nil];
    [d writeToURL:iniURL() options:NSDataWritingWithoutOverwriting error:nil];
}

int settingsChanged(void) {
    static struct timespec prev;
    struct stat s;
    if (stat(iniURL().fileSystemRepresentation, &s)) return 0;
    if (s.st_mtimespec.tv_sec == prev.tv_sec && s.st_mtimespec.tv_nsec == prev.tv_nsec) return 0;
    prev = s.st_mtimespec;
    return 1;
}

FILE *settingsRewrite(void) { return fopen(tempURL().fileSystemRepresentation, "wb"); }

int settingsReplace(int okay) {
    okay = okay && !rename(tempURL().fileSystemRepresentation, iniURL().fileSystemRepresentation);
    if (!okay) unlink(tempURL().fileSystemRepresentation);
    return okay;
}

static NSURL *reportURL(void) { return [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:@"asciidesk-diagnostics.txt"]]; }

FILE *reportOpen(void) { @autoreleasepool { return fopen(reportURL().fileSystemRepresentation, "wb"); } }

void reportShow(void) { dispatch_async(dispatch_get_main_queue(), ^{ [NSWorkspace.sharedWorkspace openURL:reportURL()]; }); }

/* ----------------------------- Reading thread ----------------------------- */

static pthread_mutex_t data = PTHREAD_MUTEX_INITIALIZER, wake = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t called = PTHREAD_COND_INITIALIZER;
static int calls;

static void *run(void *work) {
    ((void (*)(void))work)();
    return NULL;
}

void threadStart(void (*work)(void)) {
    pthread_t t;
    if (!pthread_create(&t, NULL, run, (void *)work)) pthread_detach(t);
}

void dataLock(void) { pthread_mutex_lock(&data); }
void dataUnlock(void) { pthread_mutex_unlock(&data); }

void threadWake(void) {
    pthread_mutex_lock(&wake);
    calls = 1;
    pthread_cond_signal(&called);
    pthread_mutex_unlock(&wake);
}

void threadSleep(double s) {
    const double until = seconds() + s;
    pthread_mutex_lock(&wake);
    while (!calls) {
        const double left = until - seconds();
        if (s < 0) pthread_cond_wait(&called, &wake);
        else if (left <= 0) break;
        else {
            const struct timespec t = {(time_t)left, (long)((left - floor(left)) * 1e9)};
            pthread_cond_timedwait_relative_np(&called, &wake, &t);
        }
    }
    calls = 0;
    pthread_mutex_unlock(&wake);
}
