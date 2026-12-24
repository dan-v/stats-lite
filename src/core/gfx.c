#include "gfx.h"

#include <CoreText/CoreText.h>
#include <IOSurface/IOSurface.h>
#include <arm_neon.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>

static inline int px(float points, float scale) { return (int)floorf(points * scale + 0.5f); }

// ---- Fingerprints -------------------------------------------------------------------
// With 64 bits a mix-up is out of the question. Every step can be undone, so two inputs that
// differ in one word never collide.
static inline uint64_t mix64(uint64_t h, uint64_t v) {
    h = (h ^ v) * 0x9e3779b97f4a7c15u;
    return h ^ h >> 32;
}

uint64_t gfx_mix(uint64_t h, const void *p, size_t n) {
    const uint8_t *b = p;
    for (; n >= 8; n -= 8, b += 8) { uint64_t v; memcpy(&v, b, 8); h = mix64(h, v); }
    uint64_t v = n;
    for (; n; n--) v = v << 8 | *b++;
    return mix64(h, v);
}

static void note(const canvas_t *c, int what, const float at[4], uint64_t more, color_t color) {
    uint64_t v[2];
    memcpy(v, at, sizeof v);
    *c->print = mix64(mix64(mix64(mix64(*c->print, v[0]), v[1]), more), (uint64_t)what << 32 | color);
}
#define AT(a, b, c, d) (const float[4]){a, b, c, d}

// ---- Pixels ------------------------------------------------------------------------
// Everything is drawn 16 pixels at a time, as planes of premultiplied b, g, r and a.
typedef uint8x16x4_t block_t;

static block_t solid(color_t c) {
    uint32_t a = c >> 24;
    block_t k = {{vdupq_n_u8((uint8_t)(((c & 255) * a + 127) / 255)), vdupq_n_u8((uint8_t)(((c >> 8 & 255) * a + 127) / 255)),
                  vdupq_n_u8((uint8_t)(((c >> 16 & 255) * a + 127) / 255)), vdupq_n_u8((uint8_t)a)}};
    return k;
}

static inline uint8x16_t mul255(uint8x16_t x, uint8x16_t y) {  // round(x * y / 255)
    uint16x8_t lo = vmull_u8(vget_low_u8(x), vget_low_u8(y)), hi = vmull_high_u8(x, y);
    return vraddhn_high_u16(vraddhn_u16(lo, vrshrq_n_u16(lo, 8)), hi, vrshrq_n_u16(hi, 8));
}

static inline void over16(uint8_t *d, block_t s) {  // s over d
    block_t under = vld4q_u8(d);
    if (vmaxvq_u8(under.val[3])) {  // skip the arithmetic on blank pixels
        uint8x16_t inv = vmvnq_u8(s.val[3]);
        for (int k = 0; k < 4; k++) s.val[k] = vaddq_u8(s.val[k], mul255(under.val[k], inv));
    }
    vst4q_u8(d, s);
}

// The first n <= 16 pixels. `room` is how many there are before the canvas ends: where a whole
// block fits, the rest of it is drawn with nothing, which leaves it as it is.
static inline void over(uint32_t *d, block_t s, int n, int room) {
    static const uint8_t keep[32] = {255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255};
    if (n >= 16) { over16((uint8_t *)d, s); return; }
    if (room >= 16) {
        uint8x16_t mask = vld1q_u8(keep + 16 - n);
        for (int k = 0; k < 4; k++) s.val[k] = vandq_u8(s.val[k], mask);
        over16((uint8_t *)d, s);
        return;
    }
    uint32_t tmp[16] = {0};
    memcpy(tmp, d, (size_t)n * 4);
    over16((uint8_t *)tmp, s);
    memcpy(d, tmp, (size_t)n * 4);
}

static inline void store(uint32_t *d, int n, block_t s) {  // n >= 4 pixels, whatever is there
    uint32x4_t p = vreinterpretq_u32_u8(vzip1q_u8(vzip1q_u8(s.val[0], s.val[2]), vzip1q_u8(s.val[1], s.val[3])));
    uint32x4x4_t four = {{p, p, p, p}};
    for (; n >= 16; n -= 16, d += 16) vst1q_u32_x4(d, four);
    if (n & 8) vst1q_u32(d, p), vst1q_u32(d + 4, p), d += 8;
    if (n & 4) vst1q_u32(d, p), d += 4;
    if (n & 3) vst1q_u32(d + (n & 3) - 4, p);  // the ends may overlap
}

static void span(uint32_t *d, int n, block_t s, int room) {
    if (n >= 4 && vgetq_lane_u8(s.val[3], 0) == 255) { store(d, n, s); return; }  // opaque: nothing to mix
    for (; n >= 64; n -= 64, d += 64, room -= 64) {  // four blocks with one look, and mostly at nothing
        uint8_t *p = (uint8_t *)d;
        uint8x16_t a = vorrq_u8(vld4q_u8(p).val[3], vld4q_u8(p + 64).val[3]), b = vorrq_u8(vld4q_u8(p + 128).val[3], vld4q_u8(p + 192).val[3]);
        int blank = !vmaxvq_u8(vorrq_u8(a, b));
        for (int i = 0; i < 4; i++)
            if (blank) vst4q_u8(p + 64 * i, s);
            else over16(p + 64 * i, s);
    }
    for (; n > 0; n -= 16, d += 16, room -= 16) over(d, s, n, room);
}

// n pixels of s, each scaled by its coverage. Reads cov in whole blocks. Text is gray, so its
// three colors are one multiplication.
static inline __attribute__((always_inline)) void cover(uint32_t *d, const uint8_t *cov, int n, block_t s, int gray, int room) {
    for (; n > 0; n -= 16, d += 16, cov += 16, room -= 16) {
        uint8x16_t c = vld1q_u8(cov);
        if (!vmaxvq_u8(c)) continue;
        block_t part;
        part.val[0] = mul255(s.val[0], c);
        part.val[1] = gray ? part.val[0] : mul255(s.val[1], c);
        part.val[2] = gray ? part.val[0] : mul255(s.val[2], c);
        part.val[3] = mul255(s.val[3], c);
        over(d, part, n, room);
    }
}

static inline int is_gray(color_t c) { return (c & 255) == (c >> 8 & 255) && (c & 255) == (c >> 16 & 255); }

// ---- Sheets ------------------------------------------------------------------------
#define GUTTER 2  // blank pixels between frames, so scaling can never bleed one into another

void sheet_free(sheet_t *s) {
    if (s->surface) CFRelease(s->surface);
    free(s->held);
    memset(s, 0, sizeof *s);
}

int sheet_resize(sheet_t *s, float w, float h, float scale, int frames) {
    int pw = (int)ceilf(w * scale), ph = (int)ceilf(h * scale);
    if (s->surface && s->w == pw && s->h == ph && s->scale == scale && s->frames == frames) return 0;
    sheet_free(s);
    int total = (pw + GUTTER) * frames, bytes = 4, format = 'BGRA';
    const void *keys[] = {kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerElement, kIOSurfacePixelFormat};
    const int *values[] = {&total, &ph, &bytes, &format};
    CFNumberRef numbers[4];
    for (int i = 0; i < 4; i++) numbers[i] = CFNumberCreate(NULL, kCFNumberIntType, values[i]);
    CFDictionaryRef props = CFDictionaryCreate(NULL, keys, (const void **)numbers, 4, &kCFTypeDictionaryKeyCallBacks,
                                               &kCFTypeDictionaryValueCallBacks);
    s->surface = IOSurfaceCreate(props);
    CFRelease(props);
    for (int i = 0; i < 4; i++) CFRelease(numbers[i]);
    if (!s->surface) return 0;
    // Without a color space the pixels would be taken as display-native and look
    // oversaturated on wide-gamut screens.
    CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CFPropertyListRef plist = CGColorSpaceCopyPropertyList(srgb);
    IOSurfaceSetValue(s->surface, kIOSurfaceColorSpace, plist);
    CFRelease(plist);
    CGColorSpaceRelease(srgb);
    s->w = pw;
    s->h = ph;
    s->frames = frames;
    s->scale = scale;
    return 1;
}

canvas_t sheet_begin(sheet_t *s) {
    if (!s->surface || IOSurfaceLock(s->surface, 0, NULL) != kIOReturnSuccess) return (canvas_t){0};
    int back = (s->front + 1) % s->frames;
    return (canvas_t){(uint32_t *)IOSurfaceGetBaseAddress(s->surface) + back * (s->w + GUTTER),
                      (int)(IOSurfaceGetBytesPerRow(s->surface) / 4), s->w, s->h, s->scale};
}

canvas_t sheet_shown(const sheet_t *s, const canvas_t *back) {
    canvas_t c = *back;
    c.px += (s->front - (s->front + 1) % s->frames) * (s->w + GUTTER);
    return c;
}

void sheet_end(sheet_t *s) {
    if (!s->surface) return;
    IOSurfaceUnlock(s->surface, 0, NULL);
    s->front = (s->front + 1) % s->frames;
}

CGRect sheet_front(const sheet_t *s) {
    double total = (s->w + GUTTER) * s->frames;
    return CGRectMake(s->front * (s->w + GUTTER) / total, 0, s->w / total, 1);
}

// ---- Fonts -------------------------------------------------------------------------
static const struct { float size, weight; } kFont[F_COUNT] = {
    [F_TILE_LABEL] = {8, 0.23f},   [F_TILE_VALUE] = {10.5f, 0.3f}, [F_TILE_NUMBER] = {12, 0.23f},
    [F_TILE_RATE] = {9, 0.3f},     [F_CAPTION] = {10, 0},          [F_BODY] = {11, 0},
    [F_BODY_STRONG] = {11, 0.23f}, [F_HERO] = {22, 0.3f},
};

static CTFontRef system_font(float size, float weight) {  // with digits of equal width
    CFNumberRef w = CFNumberCreate(NULL, kCFNumberFloatType, &weight);
    CFDictionaryRef traits = CFDictionaryCreate(NULL, (const void *[]){kCTFontWeightTrait}, (const void *[]){w}, 1,
                                                &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    int spacing = 6, monospaced = 0;  // kNumberSpacingType, kMonospacedNumbersSelector
    CFNumberRef type = CFNumberCreate(NULL, kCFNumberIntType, &spacing), sel = CFNumberCreate(NULL, kCFNumberIntType, &monospaced);
    CFDictionaryRef feature = CFDictionaryCreate(NULL, (const void *[]){kCTFontFeatureTypeIdentifierKey, kCTFontFeatureSelectorIdentifierKey},
                                                 (const void *[]){type, sel}, 2, &kCFTypeDictionaryKeyCallBacks,
                                                 &kCFTypeDictionaryValueCallBacks);
    CFArrayRef features = CFArrayCreate(NULL, (const void *[]){feature}, 1, &kCFTypeArrayCallBacks);
    CFDictionaryRef attrs = CFDictionaryCreate(NULL, (const void *[]){kCTFontTraitsAttribute, kCTFontFeatureSettingsAttribute},
                                               (const void *[]){traits, features}, 2, &kCFTypeDictionaryKeyCallBacks,
                                               &kCFTypeDictionaryValueCallBacks);
    CTFontDescriptorRef desc = CTFontDescriptorCreateWithAttributes(attrs);
    CTFontRef base = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, size, NULL);
    CTFontRef font = CTFontCreateCopyWithAttributes(base, size, NULL, desc);
    CFTypeRef done[] = {base, desc, attrs, features, feature, type, sel, traits, w};
    for (size_t i = 0; i < sizeof done / sizeof done[0]; i++) CFRelease(done[i]);
    return font;
}

static CTFontRef font_ref(font_t f) {
    static CTFontRef font[F_COUNT];
    if (!font[f]) font[f] = system_font(kFont[f].size, kFont[f].weight);
    return font[f];
}

// ---- Masks -------------------------------------------------------------------------
// Coverage of a piece of text. Rows are padded to a multiple of 16 pixels, so the
// compositor always works on whole vectors.
typedef struct {
    int16_t x, y;    // top left corner relative to the pen on the baseline
    uint16_t w, h;
    float advance;
    uint8_t cov[];
} mask_t;

static size_t g_bytes;

static size_t mask_size(const mask_t *m) { return sizeof *m + (size_t)m->w * m->h; }

static void mask_free(mask_t *m) {
    if (!m) return;
    g_bytes -= mask_size(m);
    free(m);
}

// CoreGraphics thickens light text a little, so masks are made with the ink they serve.
static mask_t *mask_create(font_t f, CFStringRef text, float max_w, float scale, int light) {
    CFDictionaryRef attrs = CFDictionaryCreate(NULL, (const void *[]){kCTFontAttributeName, kCTForegroundColorFromContextAttributeName},
                                               (const void *[]){font_ref(f), kCFBooleanTrue}, 2, &kCFTypeDictionaryKeyCallBacks,
                                               &kCFTypeDictionaryValueCallBacks);
    CFAttributedStringRef string = CFAttributedStringCreate(NULL, text, attrs);
    CTLineRef line = CTLineCreateWithAttributedString(string);
    if (max_w > 0 && CTLineGetTypographicBounds(line, NULL, NULL, NULL) > max_w) {
        CFAttributedStringRef dots = CFAttributedStringCreate(NULL, CFSTR("\u2026"), attrs);
        CTLineRef token = CTLineCreateWithAttributedString(dots);
        CTLineRef cut = CTLineCreateTruncatedLine(line, max_w, kCTLineTruncationEnd, token);
        if (cut) { CFRelease(line); line = cut; }
        CFRelease(token);
        CFRelease(dots);
    }
    CGRect box = CTLineGetBoundsWithOptions(line, kCTLineBoundsUseGlyphPathBounds);
    int x0 = 0, y0 = 0, w = 0, h = 0;
    if (!CGRectIsEmpty(box)) {
        x0 = (int)floor(CGRectGetMinX(box) * scale) - 1;
        y0 = (int)floor(CGRectGetMinY(box) * scale) - 1;
        w = ((int)ceil(CGRectGetMaxX(box) * scale) + 1 - x0 + 15) & ~15;
        h = (int)ceil(CGRectGetMaxY(box) * scale) + 1 - y0;
    }
    mask_t *m = calloc(1, sizeof *m + (size_t)w * (size_t)h);
    *m = (mask_t){(int16_t)x0, (int16_t)-(y0 + h), (uint16_t)w, (uint16_t)h,
                  (float)CTLineGetTypographicBounds(line, NULL, NULL, NULL) * scale};
    if (w) {
        uint32_t *tmp = calloc((size_t)w * (size_t)h, 4);
        CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef ctx = CGBitmapContextCreate(tmp, (size_t)w, (size_t)h, 8, (size_t)w * 4, cs,
                                                 (CGBitmapInfo)kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
        CGContextSetRGBFillColor(ctx, light, light, light, 1);
        CGContextTranslateCTM(ctx, -x0, -y0);
        CGContextScaleCTM(ctx, scale, scale);
        CGContextSetTextPosition(ctx, 0, 0);
        CTLineDraw(line, ctx);
        CGContextRelease(ctx);
        CGColorSpaceRelease(cs);
        for (int i = 0; i < w * h; i++) m->cov[i] = (uint8_t)(tmp[i] >> 24);
        free(tmp);
    }
    CFRelease(line);
    CFRelease(string);
    CFRelease(attrs);
    g_bytes += mask_size(m);
    return m;
}

static void mask_draw(const canvas_t *c, const mask_t *m, float pen_x, int pen_y, color_t color) {
    int x = (int)floorf(pen_x + 0.5f) + m->x, y = pen_y + m->y;
    if (x < 0 || x >= c->w) return;
    block_t ink = solid(color);
    int w = m->w, room = c->w - x, n = MIN(w, room), stride = c->stride, first = MAX(0, c->top - y), end = MIN(m->h, c->h - y);
    uint32_t *d = c->px + (y + first) * stride + x;
    const uint8_t *cov = m->cov + first * w;
    if (is_gray(color)) for (int r = first; r < end; r++, d += stride, cov += w) cover(d, cov, n, ink, 1, room);
    else for (int r = first; r < end; r++, d += stride, cov += w) cover(d, cov, n, ink, 0, room);
}

// ---- Text --------------------------------------------------------------------------
#define LINE_SETS 64
#define LINE_WAYS 4

typedef struct {
    uint64_t hash;  // identifies the line; with 64 bits a mix-up is out of the question
    uint32_t used;
    mask_t *mask;
} line_t;

static mask_t *g_glyph[2][F_COUNT][128];  // [light ink]
static line_t g_line[LINE_SETS][LINE_WAYS];
static uint32_t g_clock;
static float g_scale;
static int g_light = 1;  // the ink of the last text: measuring makes a mask, and with the other ink that would serve nothing else

void gfx_drop_caches(void) {
    for (int i = 0; i < 2 * F_COUNT * 128; i++) mask_free(((mask_t **)g_glyph)[i]);
    for (int i = 0; i < LINE_SETS * LINE_WAYS; i++) mask_free(((line_t *)g_line)[i].mask);
    memset(g_glyph, 0, sizeof g_glyph);
    memset(g_line, 0, sizeof g_line);
}

size_t gfx_cache_bytes(void) { return g_bytes; }

static void use_scale(float scale) {
    if (g_scale == scale) return;
    gfx_drop_caches();
    g_scale = scale;
}

static inline int is_light(color_t c) { return (c >> 8 & 255) > 127; }

static mask_t *glyph(font_t f, unsigned char ch, int light) {
    mask_t **slot = &g_glyph[light][f][ch & 127];
    if (*slot) return *slot;
    UniChar u = ch == 1 ? 0x00b0 : ch == 2 ? 0x2191 : ch == 3 ? 0x2193 : ch < 32 ? ' ' : ch & 127;
    CFStringRef s = CFStringCreateWithCharacters(NULL, &u, 1);
    *slot = mask_create(f, s, 0, g_scale, light);
    CFRelease(s);
    return *slot;
}

static float number_width_px(font_t f, const char *s, int light) {  // both inks are equally wide
    float w = 0;
    for (; *s; s++) {
        const mask_t *other = g_glyph[!light][f][*s & 127];
        w += (other ? other : glyph(f, (unsigned char)*s, light))->advance;
    }
    return w;
}

float gfx_number_width(font_t f, float scale, const char *s) {
    use_scale(scale);
    return number_width_px(f, s, g_light) / scale;
}

void gfx_number(const canvas_t *c, font_t f, float x, float baseline, align_t a, const char *s, color_t color) {
    use_scale(c->scale);
    int light = g_light = is_light(color), y = px(baseline, c->scale);
    if (c->print) { note(c, 1 + (int)a, AT(x, baseline, (float)f, 0), gfx_mix(0, s, strlen(s)), color); return; }
    float pen = x * c->scale;
    if (a != ALIGN_LEFT) pen -= number_width_px(f, s, light) * (a == ALIGN_RIGHT ? 1 : 0.5f);
    for (; *s; s++) {
        const mask_t *m = glyph(f, (unsigned char)*s, light);
        mask_draw(c, m, pen, y, color);
        pen += m->advance;
    }
}

static const mask_t *line(font_t f, float scale, float max_w, const char *s, int light) {
    use_scale(scale);
    const uint64_t prime = 0x100000001b3;
    uint64_t hash = 0xcbf29ce484222325;  // FNV-1a over everything that shapes the line
    for (const char *p = s; *p; p++) hash = (hash ^ (uint8_t)*p) * prime;
    hash = (hash ^ (uint64_t)(f * 2 + light)) * prime;
    hash = (hash ^ (uint64_t)(max_w * 4)) * prime;
    line_t *set = g_line[hash % LINE_SETS], *e = NULL;
    for (int i = 0; i < LINE_WAYS && !e; i++)
        if (set[i].mask && set[i].hash == hash) e = &set[i];
    if (!e) {
        e = set;
        for (int i = 1; i < LINE_WAYS; i++)
            if (set[i].used < e->used) e = &set[i];
        mask_free(e->mask);
        CFStringRef text = CFStringCreateWithCString(NULL, s, kCFStringEncodingUTF8);
        if (!text) text = CFStringCreateWithCString(NULL, s, kCFStringEncodingISOLatin1);
        e->hash = hash;
        e->mask = mask_create(f, text, max_w, scale, light);
        CFRelease(text);
    }
    e->used = ++g_clock;
    return e->mask;
}

float gfx_text_width(font_t f, float scale, const char *s) { return line(f, scale, 0, s, g_light)->advance / scale; }

float gfx_text(const canvas_t *c, font_t f, float x, float baseline, align_t a, float max_w, const char *s, color_t color) {
    g_light = is_light(color);
    const mask_t *m = line(f, c->scale, max_w, s, g_light);
    float pen = x * c->scale - m->advance * (a == ALIGN_RIGHT ? 1 : a == ALIGN_CENTER ? 0.5f : 0);
    // The mask's address will not do: another line may get it later.
    if (c->print) { note(c, 4, AT(pen, baseline, (float)f, max_w), gfx_mix(0, s, strlen(s)), color); return m->advance / c->scale; }
    mask_draw(c, m, pen, px(baseline, c->scale), color);
    return m->advance / c->scale;
}

// ---- Shapes ------------------------------------------------------------------------
typedef struct { int x0, y0, x1, y1; } box_t;  // pixels, clipped to the canvas

static box_t clip(const canvas_t *c, float x, float y, float w, float h) {
    return (box_t){MAX(0, px(x, c->scale)), MAX(0, px(y, c->scale)), MIN(c->w, px(x + w, c->scale)), MIN(c->h, px(y + h, c->scale))};
}

canvas_t gfx_rows(const canvas_t *c, float y, float h) {
    canvas_t rows = *c;
    rows.top = MAX(0, px(y, c->scale));
    rows.h = MIN(c->h, px(y + h, c->scale));
    return rows;
}

void gfx_copy(const canvas_t *c, const canvas_t *from, float x, float y, float w, float h) {
    box_t b = clip(c, x, y, w, h);
    for (int r = b.y0; r < b.y1 && b.x1 > b.x0; r++)
        memcpy(c->px + r * c->stride + b.x0, from->px + r * from->stride + b.x0, (size_t)(b.x1 - b.x0) * 4);
}

void gfx_set(const canvas_t *c, float x, float y, float w, float h, color_t color) {
    box_t b = clip(c, x, y, w, h);
    block_t s = solid(color);
    int n = b.x1 - b.x0;
    if (n < 4) { gfx_clear(c, x, y, w, h); gfx_fill(c, x, y, w, h, color); return; }
    for (int r = b.y0; r < b.y1; r++) store(c->px + r * c->stride + b.x0, n, s);
}

void gfx_clear(const canvas_t *c, float x, float y, float w, float h) {
    if (c->print) { note(c, 10, AT(x, y, w, h), 0, 0); return; }
    box_t b = clip(c, x, y, w, h);
    for (int r = b.y0; r < b.y1 && b.x1 > b.x0; r++) memset(c->px + r * c->stride + b.x0, 0, (size_t)(b.x1 - b.x0) * 4);
}

void gfx_fill(const canvas_t *c, float x, float y, float w, float h, color_t color) {
    if (c->print) { note(c, 5, AT(x, y, w, h), 0, color); return; }
    box_t b = clip(c, x, y, w, h);
    block_t ink = solid(color);
    for (int r = b.y0; r < b.y1; r++) span(c->px + r * c->stride + b.x0, b.x1 - b.x0, ink, c->w - b.x0);
}

// Coverage of the left end of every row that a rounded corner touches. The panel draws
// many rectangles with the same few radii, so the last few corners are kept.
#define MAX_CORNER 32
typedef struct { float r; int n; uint8_t cov[MAX_CORNER][MAX_CORNER]; } corner_t;

static const corner_t *corner(float r) {
    static corner_t cache[8];
    static unsigned next;
    r = fminf(fmaxf(r, 0.5f), MAX_CORNER);
    for (int i = 0; i < 8; i++)
        if (cache[i].r == r) return &cache[i];
    corner_t *k = &cache[next++ % 8];
    k->r = r;
    k->n = (int)ceilf(r);
    for (int j = 0; j < k->n; j++)
        for (int i = 0; i < k->n; i++) {
            float dx = r - (i + 0.5f), dy = r - (j + 0.5f);
            float cov = dx <= 0 || dy <= 0 ? 1 : r + 0.5f - sqrtf(dx * dx + dy * dy);
            k->cov[j][i] = (uint8_t)(fminf(fmaxf(cov, 0), 1) * 255 + 0.5f);
        }
    return k;
}

#define MAX_ROUND_W 1024

static void rounded(const canvas_t *c, float x, float y, float w, float h, float radius, color_t color, int blank) {
    if (c->print) { note(c, 6, AT(x, y, w, h), (uint64_t)(radius * 1024), color); return; }
    int x0 = px(x, c->scale), y0 = px(y, c->scale), n = px(x + w, c->scale) - x0, rows = px(y + h, c->scale) - y0;
    if (x0 < 0 || y0 < 0 || n <= 0 || rows <= 0 || x0 + n > c->w || y0 + rows > c->h || n > MAX_ROUND_W) return;
    const corner_t *k = corner(fminf(radius * c->scale, (float)MIN(n, rows) / 2));
    block_t ink = solid(color);
    // The corners' pixels go through one or two blocks at either end, the rest is a span.
    int side = MIN((k->n + 15) & ~15, n), middle = n - 2 * side, room = c->w - x0;
    uint8_t cov[MAX_ROUND_W + 16];
    memset(cov, 255, middle > 0 ? (size_t)(2 * side) : (size_t)n);
    int width = middle > 0 ? 2 * side : n;
    for (int j = 0; j < rows; j++) {
        uint32_t *d = c->px + (y0 + j) * c->stride + x0;
        int edge = MIN(j, rows - 1 - j);
        if (edge >= k->n) {
            if (blank && n >= 4) store(d, n, ink);
            else span(d, n, ink, room);
            continue;
        }
        for (int i = 0; i < k->n; i++) cov[i] = cov[width - 1 - i] = k->cov[edge][i];
        if (middle <= 0) { cover(d, cov, n, ink, 0, room); continue; }
        cover(d, cov, side, ink, 0, room);
        span(d + side, middle, ink, room - side);
        cover(d + side + middle, cov + side, side, ink, 0, room - side - middle);
    }
}

void gfx_round(const canvas_t *c, float x, float y, float w, float h, float radius, color_t color) { rounded(c, x, y, w, h, radius, color, 0); }

void gfx_card(const canvas_t *c, float x, float y, float w, float h, float radius, color_t color) { rounded(c, x, y, w, h, radius, color, 1); }

void gfx_ring(const canvas_t *c, float x, float y, float w, float h, float radius, float width, color_t color) {
    if (c->print) { note(c, 9, AT(x, y, w, h), (uint64_t)(radius * 1024) << 32 | (uint64_t)(width * 1024), color); return; }
    int x0 = px(x, c->scale), y0 = px(y, c->scale), n = px(x + w, c->scale) - x0, rows = px(y + h, c->scale) - y0, t = MAX(1, px(width, c->scale));
    if (x0 < 0 || y0 < 0 || n <= 2 * t || rows <= 2 * t || x0 + n > c->w || y0 + rows > c->h || n > MAX_ROUND_W) return;
    float r = fminf(radius * c->scale, (float)MIN(n, rows) / 2);
    const corner_t outer = *corner(r), inner = *corner(r - (float)t);  // copies: the second may push out the first
    block_t ink = solid(color);
    uint8_t cov[MAX_ROUND_W + 16];
    for (int j = 0; j < rows; j++) {
        int edge = MIN(j, rows - 1 - j), in = edge - t;
        memset(cov, in < 0 ? 255 : 0, (size_t)n);
        for (int i = 0; i < MAX(outer.n, t + inner.n) && i < n - i; i++) {  // what the outer shape covers and the inner one does not
            int all = edge < outer.n && i < outer.n ? outer.cov[edge][i] : 255;
            int hole = in < 0 || i < t ? 0 : in < inner.n && i - t < inner.n ? inner.cov[in][i - t] : 255;
            cov[i] = cov[n - 1 - i] = (uint8_t)MAX(all - hole, 0);
        }
        cover(c->px + (y0 + j) * c->stride + x0, cov, n, ink, 0, c->w - x0);
    }
}

void gfx_round_corners(const canvas_t *c, float x, float y, float w, float h, float radius) {
    if (c->print) { note(c, 7, AT(x, y, w, h), (uint64_t)(radius * 1024), 0); return; }
    int x0 = px(x, c->scale), y0 = px(y, c->scale), x1 = px(x + w, c->scale), y1 = px(y + h, c->scale);
    if (x0 < 0 || y0 < 0 || x1 > c->w || y1 > c->h) return;
    const corner_t *k = corner(radius * c->scale);
    for (int j = 0; j < k->n; j++)
        for (int i = 0; i < k->n && k->cov[j][i] < 255; i++) {
            const int at[4] = {(y0 + j) * c->stride + x0 + i, (y0 + j) * c->stride + x1 - 1 - i,
                               (y1 - 1 - j) * c->stride + x0 + i, (y1 - 1 - j) * c->stride + x1 - 1 - i};
            for (int q = 0; q < 4; q++) {
                uint8_t *p = (uint8_t *)(c->px + at[q]);
                for (int b = 0; b < 4; b++) p[b] = (uint8_t)((p[b] * k->cov[j][i] + 127) / 255);
            }
        }
}

// ---- Graphs ------------------------------------------------------------------------
#define MAX_COLUMNS 1024

int gfx_columns(const canvas_t *c, float w) { return MIN(px(w, c->scale), MAX_COLUMNS); }

void gfx_levels(level_t *out, const float *v, int n, float full_scale) {
    float k = full_scale > 0 ? LEVEL_MAX / full_scale : 0;
    for (int i = 0; i < n; i++) {
        float x = v[i] * k;
        out[i] = isnan(v[i]) ? LEVEL_NONE : (level_t)(x < 0 ? 0 : x > LEVEL_MAX ? LEVEL_MAX : x);
    }
}

// Each column holds the stroke between two heights, `lo` and `hi`, above the base line. A
// pixel's share of the stroke is what it has below hi minus what it has below lo; the rest of
// it below lo is area. Heights count 1/256 pixel, or 1/128 where 16 bits would not suffice.
typedef struct { uint16_t lo[MAX_COLUMNS + 16], hi[MAX_COLUMNS + 16]; int top, bottom; } edges_t;

static void trace(edges_t *e, const level_t *v, int n, int height, uint16_t t) {
    uint16_t mid[MAX_COLUMNS + 2];
    uint32_t reach = (uint32_t)(((uint64_t)(uint32_t)(height - t) << 16) / LEVEL_MAX);
    mid[0] = mid[n + 1] = LEVEL_NONE;
    for (int i = 0; i < n; i++) mid[i + 1] = v[i] == LEVEL_NONE ? LEVEL_NONE : (uint16_t)(v[i] * reach >> 16);
    for (int i = 0; i < n; i++) {  // from halfway to the previous column to halfway to the next
        uint16_t before = mid[i], cur = mid[i + 1], after = mid[i + 2];
        uint16_t a = before == LEVEL_NONE ? cur : (uint16_t)((before + cur) >> 1);
        uint16_t b = after == LEVEL_NONE ? cur : (uint16_t)((after + cur) >> 1);
        uint16_t low = MIN(MIN(a, b), cur), high = (uint16_t)(MAX(MAX(a, b), cur) + t);
        e->lo[i] = cur == LEVEL_NONE ? 0 : low;
        e->hi[i] = cur == LEVEL_NONE ? 0 : high;
    }
    uint16_t top = 0, bottom = UINT16_MAX;
    for (int i = 0; i < n; i++) top = MAX(top, e->hi[i]);
    for (int i = 0; i < n; i++) bottom = MIN(bottom, e->lo[i]);
    e->top = top;
    e->bottom = bottom;
}

static inline uint8x16_t mix(uint16x8_t s0, uint16x8_t s1, uint8_t line, uint16x8_t a0, uint16x8_t a1, uint8_t fill) {
    uint16x8_t lo = vmlaq_n_u16(vmulq_n_u16(s0, line), a0, fill), hi = vmlaq_n_u16(vmulq_n_u16(s1, line), a1, fill);
    return vuzp2q_u8(vreinterpretq_u8_u16(lo), vreinterpretq_u8_u16(hi));  // >> 8
}

void gfx_graph(const canvas_t *c, float x, float y, float w, float h, const level_t *v, float width, color_t line, color_t fill) {
    if (c->print) { note(c, 8, AT(x, y, w, h), gfx_mix(fill, v, (size_t)gfx_columns(c, w) * sizeof *v) + (uint64_t)(width * 1024), line); return; }
    int x0 = px(x, c->scale), y0 = px(y, c->scale), n = gfx_columns(c, w), rows = px(y + h, c->scale) - y0;
    if (n <= 0 || rows <= 0 || rows > 511 || x0 < 0 || x0 + n > c->w || y0 < 0 || y0 + rows > c->h) return;
    int coarse = rows > 255, pixel = 256 >> coarse;
    edges_t e;
    trace(&e, v, n, rows * pixel, (uint16_t)(width * c->scale * (float)pixel));
    block_t kl = solid(line), kf = solid(fill);
    uint8_t l[4], f[4];
    for (int k = 0; k < 4; k++) l[k] = vgetq_lane_u8(kl.val[k], 0), f[k] = vgetq_lane_u8(kf.val[k], 0);
    const uint16x8_t one = vdupq_n_u16((uint16_t)pixel);
    const int16x8_t to_256 = vdupq_n_s16((int16_t)coarse);
    // Most blocks of 16 columns are clear of the line in most rows: above it there is nothing
    // to draw, below it only area.
    uint16_t high[MAX_COLUMNS / 16], low[MAX_COLUMNS / 16];
    for (int i = n; i < ((n + 15) & ~15); i++) e.hi[i] = 0, e.lo[i] = UINT16_MAX;
    for (int i = 0; i < n; i += 16) {
        high[i / 16] = vmaxvq_u16(vmaxq_u16(vld1q_u16(e.hi + i), vld1q_u16(e.hi + i + 8)));
        low[i / 16] = vminvq_u16(vminq_u16(vld1q_u16(e.lo + i), vld1q_u16(e.lo + i + 8)));
    }
    const int room = c->w - x0, area = f[3] != 0;
    for (int r = 0; r < rows; r++) {
        int from = (rows - 1 - r) * pixel;  // the row's lower edge
        uint32_t *d = c->px + (y0 + r) * c->stride + x0;
        if (from >= e.top) continue;                             // above the whole line
        if (from + pixel <= e.bottom) { if (area) span(d, n, kf, room); continue; }  // below all of it
        uint16x8_t base = vdupq_n_u16((uint16_t)from);
        for (int i = 0; i < n; i += 16) {
            if (from >= high[i / 16]) continue;
            if (from + pixel <= low[i / 16]) {
                int start = i;
                while (i + 16 < n && from + pixel <= low[i / 16 + 1]) i += 16;
                if (area) span(d + start, MIN(i + 16, n) - start, kf, room - start);
                continue;
            }
            uint16x8_t a0 = vminq_u16(vqsubq_u16(vld1q_u16(e.lo + i), base), one), a1 = vminq_u16(vqsubq_u16(vld1q_u16(e.lo + i + 8), base), one);
            uint16x8_t s0 = vsubq_u16(vminq_u16(vqsubq_u16(vld1q_u16(e.hi + i), base), one), a0);
            uint16x8_t s1 = vsubq_u16(vminq_u16(vqsubq_u16(vld1q_u16(e.hi + i + 8), base), one), a1);
            block_t s;
            s0 = vshlq_u16(s0, to_256), s1 = vshlq_u16(s1, to_256), a0 = vshlq_u16(a0, to_256), a1 = vshlq_u16(a1, to_256);
            for (int k = 0; k < 4; k++) s.val[k] = mix(s0, s1, l[k], a0, a1, f[k]);
            over(d + i, s, n - i, room - i);
        }
    }
}
