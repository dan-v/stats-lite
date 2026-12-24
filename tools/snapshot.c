// The pictures in the README, drawn by the app's own code from invented data (demo.c), so
// they never show anything about the machine they were made on.
//
//   snapshot <directory>
//   snapshot --all <directory>   every page and tile in many states, one picture each, for `make looks`
#include "demo.h"
#include "history.h"
#include "panel.h"
#include "strip.h"
#include "theme.h"

#include <ImageIO/ImageIO.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCALE 2
#define GAP 14  // points

static state_t g_state;

static canvas_t blank(float w, float h) {
    int pw = (int)ceilf(w * SCALE), ph = (int)ceilf(h * SCALE);
    return (canvas_t){calloc((size_t)pw * (size_t)ph, 4), pw, pw, ph, SCALE};
}

static void put(const canvas_t *to, const uint32_t *px, int stride, int w, int h, int x, int y) {  // premultiplied, over what is there
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            uint32_t s = px[j * stride + i], *d = &to->px[(y + j) * to->stride + x + i], left = 255 - (s >> 24), r = 0;
            for (int k = 0; k < 32; k += 8) r |= ((s >> k & 255) + ((*d >> k & 255) * left + 127) / 255) << k;
            *d = r;
        }
    }
}

static int save(const canvas_t *c, const char *directory, const char *name, int look) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s-%s.png", directory, name, look & LOOK_DARK ? "dark" : "light");
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef context = CGBitmapContextCreate(c->px, (size_t)c->w, (size_t)c->h, 8, (size_t)c->stride * 4, space,
                                                 (uint32_t)kCGImageAlphaPremultipliedFirst | (uint32_t)kCGBitmapByteOrder32Little);
    CGImageRef image = CGBitmapContextCreateImage(context);
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
    CGImageDestinationRef file = CGImageDestinationCreateWithURL(url, CFSTR("public.png"), 1, NULL);
    int ok = 0;
    if (file) {
        CGImageDestinationAddImage(file, image, NULL);
        ok = CGImageDestinationFinalize(file);
        CFRelease(file);
    }
    CFRelease(url);
    CGImageRelease(image);
    CGContextRelease(context);
    CGColorSpaceRelease(space);
    free(c->px);
    if (!ok) fprintf(stderr, "cannot write %s\n", path);
    return ok;
}

static color_t backdrop(int look) { return look & LOOK_DARK ? 0xff1f2024 : 0xfff3f3f5; }

// The mouse is on the chart of the network page, to show what that does.
static int panels(const char *directory, const char *name, const int *page, int pages, int look) {
    canvas_t all = blank((PANEL_WIDTH + GAP) * (float)pages - GAP, PANEL_HEIGHT);
    for (int i = 0; i < pages; i++) {
        region_t region[MAX_REGIONS];
        canvas_t one = blank(PANEL_WIDTH, PANEL_HEIGHT);
        float x = (PANEL_WIDTH + GAP) * (float)i;
        g_state.page = page[i];
        g_state.apps = demo_apps((usage_t)page[i], g_state.app, APP_ROWS);
        g_state.apps_ready = 1;
        view_t v = {.page = page[i], .look = look};
        if (page[i] == M_NETWORK) v.hover = R_CHART, v.hover_x = 129;
        panel_draw(&one, &v, &g_state, region, NULL, NULL, NULL);
        gfx_round(&all, x, 0, PANEL_WIDTH, PANEL_HEIGHT, 18, backdrop(look));
        put(&all, one.px, one.stride, one.w, one.h, (int)(x * SCALE), 0);
        free(one.px);
    }
    return save(&all, directory, name, look);
}

static int strips(const char *directory, const char *name, const char *const *tiles, int rows, int look) {
    float w = 0, row = STRIP_HEIGHT + 8;
    strip_layout_t layout;
    for (int i = 0; i < rows; i++) {
        config_parse_tiles(&g_state.config, tiles[i]);
        strip_layout(&g_state.config, &g_state.snapshot, &layout);
        w = fmaxf(w, layout.width + 12);
    }
    canvas_t all = blank(w, (row + 6) * (float)rows - 6);
    for (int i = 0; i < rows; i++) {
        sheet_t sheet = {0};
        float y = (row + 6) * (float)i;
        config_parse_tiles(&g_state.config, tiles[i]);
        strip_layout(&g_state.config, &g_state.snapshot, &layout);
        strip_reset(&sheet, &layout, SCALE);
        strip_draw(&sheet, &layout, &g_state.config, &g_state.snapshot, g_state.now, look);
        gfx_round(&all, 0, y, layout.width + 12, row, 7, backdrop(look));
        IOSurfaceLock(sheet.surface, kIOSurfaceLockReadOnly, NULL);
        int stride = (int)(IOSurfaceGetBytesPerRow(sheet.surface) / 4);
        int x = (int)lround(sheet_front(&sheet).origin.x * (double)IOSurfaceGetWidth(sheet.surface));
        put(&all, (const uint32_t *)IOSurfaceGetBaseAddress(sheet.surface) + x, stride, sheet.w, sheet.h, 6 * SCALE, (int)((y + 4) * SCALE));
        IOSurfaceUnlock(sheet.surface, kIOSurfaceLockReadOnly, NULL);
        sheet_free(&sheet);
    }
    return save(&all, directory, name, look);
}

// ---- Everything, to compare one version of the code with another ------------------------
static int one_panel(const char *directory, const char *state, view_t v, float height) {
    region_t region[MAX_REGIONS];
    canvas_t c = blank(PANEL_WIDTH, height);
    char name[96];
    g_state.page = v.page;
    g_state.apps = demo_apps((usage_t)v.page, g_state.app, APP_ROWS);
    g_state.apps_ready = 1;
    if (v.hover == R_APP) v.hover_index = g_state.app[0].pid;
    if (v.focus == R_APP) v.focus_index = g_state.app[1].pid;
    panel_draw(&c, &v, &g_state, region, NULL, NULL, NULL);
    snprintf(name, sizeof name, "%s-%s%s", metric_name((metric_t)v.page), state, v.look & LOOK_CONTRAST ? "-contrast" : "");
    return save(&c, directory, name, v.look);
}

static int everything(const char *directory) {
    static const char *const range[] = {"5m", "1h", "24h", "7d"}, *const style[] = {"", "number", "graph", "both"};
    static const char *const part[] = {[R_TILE] = "tile", [R_RANGE] = "range", [R_CHART] = "chart", [R_APP] = "app",
                                       [R_ACTIVITY_MONITOR] = "activity-monitor", [R_SETTINGS] = "settings"};
    static const int page[] = {M_CPU, M_GPU, M_MEMORY, M_NETWORK, M_DISK, M_POWER};
    static const char *const tiles[] = {
        "none", "cpu:number,gpu:number,memory:number,network:number,disk:number,power:number,temperature:number,battery:number",
        "cpu:graph,gpu:graph,memory:graph,network:graph,disk:graph,power:graph,temperature:graph,battery:graph",
        "cpu:both,gpu:both,memory:both,network:both,disk:both,power:both,temperature:both,battery:both",
    };
    char name[96];
    int ok = 1;
    for (int look = 0; look <= (LOOK_DARK | LOOK_CONTRAST); look++) {
        for (int p = 0; p < 6; p++) ok &= one_panel(directory, "5m", (view_t){.page = page[p], .look = look}, PANEL_HEIGHT);
        for (int s = 1; s < 4; s++) {
            snprintf(name, sizeof name, "menubar-%s%s", style[s], look & LOOK_CONTRAST ? "-contrast" : "");
            ok &= strips(directory, name, &tiles[s], 1, look);
        }
    }
    for (int look = 0; look <= LOOK_DARK; look++) {
        for (int p = 0; p < 6; p++) {
            for (int r = RANGE_HOUR; r < RANGE_COUNT; r++) {
                snprintf(name, sizeof name, "%s-pointed-at", range[r]);
                ok &= one_panel(directory, name, (view_t){.page = page[p], .look = look, .range = (range_t)r, .hover = R_CHART, .hover_x = 129}, PANEL_HEIGHT);
            }
            ok &= one_panel(directory, "small-screen", (view_t){.page = page[p], .look = look, .clock_12h = 1}, PANEL_MIN_HEIGHT);
        }
        for (int k = R_TILE; k < R_TEXT; k++) {
            snprintf(name, sizeof name, "mouse-on-%s", part[k]);
            ok &= one_panel(directory, name, (view_t){.page = M_CPU, .look = look, .hover = (region_kind_t)k, .hover_index = 1}, PANEL_HEIGHT);
            snprintf(name, sizeof name, "keyboard-on-%s", part[k]);
            ok &= one_panel(directory, name, (view_t){.page = M_CPU, .look = look, .focus = (region_kind_t)k, .focus_index = 1}, PANEL_HEIGHT);
        }
        ok &= strips(directory, "menubar-none", tiles, 1, look);
    }
    // A Mac in trouble, and bars without colors.
    snapshot_t *s = &g_state.snapshot;
    s->mem_pressure = 4;
    s->battery = 0.05f;
    s->plugged_in = 0;
    s->disk_free /= 20;
    s->disk_purgeable = 0;
    for (int look = 0; look <= LOOK_DARK; look++) {
        for (int p = 0; p < 6; p++) ok &= one_panel(directory, "trouble", (view_t){.page = page[p], .look = look}, PANEL_HEIGHT);
        g_state.config.monochrome = 0;
        ok &= strips(directory, "menubar-trouble", &tiles[3], 1, look);
        g_state.config.monochrome = 1;
        ok &= strips(directory, "menubar-trouble-plain", &tiles[3], 1, look);
    }
    return ok;
}

int main(int argc, char **argv) {
    int all = argc == 3 && !strcmp(argv[1], "--all");
    if (argc != 2 && !all) return fprintf(stderr, "usage: snapshot [--all] <directory>\n"), 2;
    config_default(&g_state.config);
    demo_snapshot(&g_state.snapshot);
    demo_history();
    g_state.now = DEMO_NOW;
    g_state.unix_now = DEMO_UNIX;
    if (all) return !everything(argv[2]);
    static const char *const tiles[] = {"cpu:both,gpu:both,memory:both,disk:both", "cpu:number,gpu:number,memory:number,network:number,temperature:number",
                                        "network:both,power:both,temperature:both,battery:both"};
    static const int front[] = {M_CPU, M_MEMORY, M_NETWORK}, rest[] = {M_GPU, M_DISK, M_POWER};
    int ok = 1;
    for (int look = 0; look <= LOOK_DARK; look++) {
        ok &= strips(argv[1], "menubar", tiles, 3, look);
        ok &= panels(argv[1], "panel", front, 3, look);
        ok &= panels(argv[1], "panel-more", rest, 3, look);
    }
    return !ok;
}
