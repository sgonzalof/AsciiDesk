/* Bitmaps and text, with Core Graphics and Core Text */
#import "mac.h"
#import <CoreText/CoreText.h>
#import <CoreVideo/CoreVideo.h>

typedef struct { IOSurfaceRef surface; CGContextRef context; } Native;

static CGColorSpaceRef colors(void) {
    static CGColorSpaceRef s;
    if (!s) s = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    return s;
}

CGColorRef makeColor(int c) {
    const CGFloat v[] = {(c >> 16 & 255) / 255.0, (c >> 8 & 255) / 255.0, (c & 255) / 255.0, 1};
    return CGColorCreate(colors(), v);
}

IOSurfaceRef canvasSurface(const Canvas *c) { return c->native ? ((Native *)c->native)->surface : NULL; }

int canvasCreate(Canvas *c, int w, int h, int onScreen) {
    memset(c, 0, sizeof *c);
    Native *n = calloc(1, sizeof *n);
    if (!n) return 0;
    c->native = n;
    c->w = c->stride = w;
    c->h = h;
    if (onScreen) {                     /* memory that the screen can show without copying it again */
        n->surface = IOSurfaceCreate((__bridge CFDictionaryRef)@{
            (id)kIOSurfaceWidth: @(w), (id)kIOSurfaceHeight: @(h), (id)kIOSurfaceBytesPerElement: @4,
            (id)kIOSurfacePixelFormat: @(kCVPixelFormatType_32BGRA)});
        if (!n->surface) { canvasDestroy(c); return 0; }
        id space = CFBridgingRelease(CGColorSpaceCopyPropertyList(colors()));
        if (space) IOSurfaceSetValue(n->surface, kIOSurfaceColorSpace, (__bridge CFTypeRef)space);
        c->px = IOSurfaceGetBaseAddress(n->surface);
        c->stride = (int)(IOSurfaceGetBytesPerRow(n->surface) / 4);
        return 1;
    }
    c->px = calloc((size_t)w * h, 4);
    if (c->px) n->context = CGBitmapContextCreate(c->px, w, h, 8, (size_t)w * 4, colors(), (CGBitmapInfo)kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    if (!n->context) { canvasDestroy(c); return 0; }
    CGContextSetShouldSmoothFonts(n->context, false);
    return 1;
}

void canvasDestroy(Canvas *c) {
    Native *n = c->native;
    if (n) {
        if (n->surface) CFRelease(n->surface);
        else free(c->px);
        CGContextRelease(n->context);
        free(n);
    }
    memset(c, 0, sizeof *c);
}

void canvasFill(Canvas *c, int color) {
    const uint32_t opaque = 0xFF000000u | (uint32_t)color;
    IOSurfaceRef s = canvasSurface(c);
    if (s) IOSurfaceLock(s, 0, NULL);
    memset_pattern4(c->px, &opaque, (size_t)c->stride * c->h * 4);
    if (s) IOSurfaceUnlock(s, 0, NULL);
}

/* Centered on x, with the baseline that many pixels below the top of the canvas */
static void drawCentered(CGContextRef context, int canvasH, CTFontRef font, wchar_t letter, CGFloat x, CGFloat baseline) {
    UniChar u[2] = {(UniChar)letter};
    CGGlyph g[2] = {0};
    CGSize advance;
    CFIndex n = 1;
    if (letter > 0xFFFF) { n = 2; CFStringGetSurrogatePairForLongCharacter((UTF32Char)letter, u); }
    if (!CTFontGetGlyphsForCharacters(font, u, g, n)) {
        CFStringRef s = CFStringCreateWithCharacters(NULL, u, n);
        CTFontRef other = CTFontCreateForString(font, s, CFRangeMake(0, n));  /* a font that does have it */
        CFRelease(s);
        CTFontGetGlyphsForCharacters(other, u, g, n);
        font = other;
    } else CFRetain(font);
    CTFontGetAdvancesForGlyphs(font, kCTFontOrientationHorizontal, g, &advance, 1);
    const CGPoint p = {x - advance.width / 2, canvasH - baseline};
    CTFontDrawGlyphs(font, g, &p, 1, context);
    CFRelease(font);
}

static Canvas *target;
static CTFontRef letters;
static int cellW, cellH;

void lettersBegin(Canvas *c, int cw, int ch) {
    target = c;
    cellW = cw; cellH = ch;
    letters = CTFontCreateWithName(CFSTR("Menlo-Bold"), ch, NULL);
}

void letterDraw(int x, int y, wchar_t letter, int color) {
    CGContextRef context = ((Native *)target->native)->context;
    const CGFloat up = CTFontGetAscent(letters), textH = up + CTFontGetDescent(letters);
    const int accented = letter >= 0xC0 && letter <= 0xDE;  /* À-Þ: lowered a little so that the accent fits */
    CGColorRef c = makeColor(color);
    CGContextSaveGState(context);
    CGContextClipToRect(context, CGRectMake(x, target->h - y - cellH, cellW, cellH));
    CGContextSetFillColorWithColor(context, c);
    drawCentered(context, target->h, letters, letter, x + cellW / 2.0, round(y + (accented && textH > cellH ? 0 : (cellH - textH) / 2) + up));
    CGContextRestoreGState(context);
    CGColorRelease(c);
}

void lettersEnd(void) {
    CGContextFlush(((Native *)target->native)->context);
    CFRelease(letters);
    letters = NULL;
}

void drawDigit(Canvas *c, wchar_t symbol, int size, int baseline, const wchar_t *font) {
    @autoreleasepool {
        char name[MAX_TEXT * 4 + 1];
        NSFont *f = nil;
        if (toUtf8(name, sizeof name, font)) f = [NSFontManager.sharedFontManager fontWithFamily:@(name) traits:NSBoldFontMask weight:9 size:size];
        if (!f) f = [NSFont monospacedDigitSystemFontOfSize:size weight:NSFontWeightBold];
        CGContextRef context = ((Native *)c->native)->context;
        CGColorRef white = makeColor(0xFFFFFF);
        CGContextSetFillColorWithColor(context, white);
        drawCentered(context, c->h, (__bridge CTFontRef)f, symbol, c->w / 2.0, baseline);
        CGContextFlush(context);
        CGColorRelease(white);
    }
}
