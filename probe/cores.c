// cores: the CPU page as it looks on Macs with other processors than the one in the README.
//   cores <directory>
#include "demo.h"
#include "history.h"
#include "panel.h"
#include "theme.h"
#include <ImageIO/ImageIO.h>
#include <stdlib.h>
static state_t g_state;
static void save(const canvas_t *c, const char *path) {
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef x = CGBitmapContextCreate(c->px, (size_t)c->w, (size_t)c->h, 8, (size_t)c->stride * 4, space, (uint32_t)kCGImageAlphaPremultipliedFirst | (uint32_t)kCGBitmapByteOrder32Little);
    CGImageRef i = CGBitmapContextCreateImage(x);
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
    CGImageDestinationRef f = CGImageDestinationCreateWithURL(url, CFSTR("public.png"), 1, NULL);
    CGImageDestinationAddImage(f, i, NULL); CGImageDestinationFinalize(f);
}
int main(int argc, char **argv) {
    static const struct { const char *name; int n[3]; const char *group[3]; } mac[] = {
        {"4+4", {4, 4}, {"Performance", "Efficiency"}}, {"2+6", {2, 6}, {"Super", "Efficiency"}}, {"8+2", {8, 2}, {"Performance", "Efficiency"}}, {"6+12", {6, 12}, {"Super", "Performance"}},
        {"16+4", {16, 4}, {"Performance", "Efficiency"}}, {"20+8", {20, 8}, {"Performance", "Efficiency"}}, {"24+8", {24, 8}, {"Performance", "Efficiency"}}, {"4+4+4", {4, 4, 4}, {"Super", "Performance", "Efficiency"}},
        {"12+24", {12, 24}, {"Super", "Performance"}}, {"5+1", {5, 1}, {"Performance", "Efficiency"}},
    };
    config_default(&g_state.config);
    demo_snapshot(&g_state.snapshot);
    demo_history();
    g_state.now = DEMO_NOW, g_state.unix_now = DEMO_UNIX;
    g_state.page = M_CPU, g_state.apps = demo_apps((usage_t)M_CPU, g_state.app, APP_ROWS), g_state.apps_ready = 1;
    for (int m = 0; m < (int)(sizeof mac / sizeof *mac); m++) {
        snapshot_t *s = &g_state.snapshot;
        s->cores = s->clusters = 0;
        for (int k = 0; k < 3 && mac[m].n[k]; k++, s->clusters++) {
            snprintf(s->cluster_name[k], sizeof s->cluster_name[0], "%s", mac[m].group[k]);
            for (int i = 0; i < mac[m].n[k] && s->cores < MAX_CORES; i++) s->core[s->cores] = (float)((s->cores * 37) % 100) / 100, s->cluster[s->cores++] = k;
        }
        canvas_t c = {calloc((size_t)(PANEL_WIDTH * 2) * (size_t)(PANEL_HEIGHT * 2), 4), PANEL_WIDTH * 2, PANEL_WIDTH * 2, PANEL_HEIGHT * 2, 2};
        for (int i = 0; i < c.w * c.h; i++) c.px[i] = 0xfff3f3f5;
        region_t region[MAX_REGIONS];
        view_t v = {.page = M_CPU};
        panel_draw(&c, &v, &g_state, region, NULL, NULL, NULL);
        for (int i = 0; i < c.w * c.h; i++) if (!(c.px[i] >> 24)) c.px[i] = 0xfff3f3f5;
        char path[600];
        snprintf(path, sizeof path, "%s/%s.png", argv[1], mac[m].name);
        save(&c, path);
        printf("%s: %d cores in %d groups\n", mac[m].name, s->cores, s->clusters);
    }
    return 0;
}
