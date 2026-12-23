// Random input for the three parsers of data that comes from elsewhere: the kernel's replies,
// the stored settings and the paths of programs. Every input has a block of its own of
// exactly its size, so that the address sanitizer sees any step past the end.
#include "config.h"
#include "fuzz.h"
#include "ioreg.h"
#include "processes.h"

// ---- Replies of the kernel -------------------------------------------------------------
// Builds a valid reply at random and works out on the way what the parser should find.
enum { DICT = 1, ARRAY = 2, SET = 3, NUMBER = 4, SYMBOL = 8, STRING = 9, DATA = 10, BOOL = 11, OBJECT = 12 };
#define KEYS 6
static const char *const kName[KEYS] = {"use", "memory", "a", "In use system memory", "used", "us"};
static const ioreg_key_t kKey[2] = {IOREG_KEY("use"), IOREG_KEY("memory")};

static struct {
    uint32_t w[4096];
    size_t n;
    uint32_t objects, first[KEYS];  // where a key first occurred, 0: not yet
    int64_t top[2], sum[2];         // the answers: at the top level, and at any depth
    int top_found, sum_found;
} R;

static void word(uint32_t type, uint32_t len, int last) { R.w[R.n++] = (last ? 1u << 31 : 0) | type << 24 | len; }

static void bytes(uint32_t type, const char *s, uint32_t len, int last) {
    word(type, len, last);
    memcpy(&R.w[R.n], s, len);
    R.n += (len + 3) / 4;
    R.objects++;
}

static void key(int k) {  // the same key again is a reference to the first one
    if (R.first[k]) { word(OBJECT, R.first[k], 0); return; }
    R.first[k] = R.objects;
    bytes(SYMBOL, kName[k], (uint32_t)strlen(kName[k]) + 1, 0);
}

static void value(int depth, int k, int last) {  // depth: of the collection it is in; k: its key, -1: none
    uint32_t kind = dice(R.n > 3000 || depth > 20 ? 5 : 9);
    if (kind < 2) {
        int64_t v = dice(4) ? (int64_t)dice(1000) : (int64_t)((uint64_t)dice(1 << 30) << 24);
        word(NUMBER, 64, last);
        R.w[R.n++] = (uint32_t)v;
        R.w[R.n++] = (uint32_t)((uint64_t)v >> 32);
        R.objects++;
        if (k < 0 || k > 1) return;
        R.sum[k] += v, R.sum_found++;
        if (depth == 1) R.top[k] = v, R.top_found++;
    } else if (kind == 2) {
        const char *s = kName[dice(KEYS)];  // text that looks like a key
        bytes(STRING, s, (uint32_t)strlen(s), last);
    } else if (kind == 3) {
        bytes(DATA, "\xff\x00\x01\x02\x03\x04\x05", dice(8), last);
    } else if (kind == 4) {
        word(BOOL, dice(2), last);
        R.objects++;
    } else {
        uint32_t n = dice(6);
        word(kind < 7 ? DICT : kind == 7 ? ARRAY : SET, n, last);
        R.objects++;
        int from = (int)dice(KEYS);  // no key twice in a dictionary
        for (uint32_t i = 0; i < n; i++) {
            int name = kind < 7 ? (from + (int)i) % KEYS : -1;
            if (name >= 0) key(name);
            value(depth + 1, name, i == n - 1);
        }
    }
}

static void reply(void) {
    memset(&R, 0, sizeof R);
    R.w[R.n++] = 0xd3;
    uint32_t n = 1 + dice(6);
    word(DICT, n, 1);
    R.objects++;
    int from = (int)dice(KEYS);
    for (uint32_t i = 0; i < n; i++) key((from + (int)i) % KEYS), value(1, (from + (int)i) % KEYS, i == n - 1);
}

static int scan(const uint32_t *w, size_t n, int anywhere, int64_t out[2]) {
    uint32_t *exact = malloc(n * 4 + !n);
    memcpy(exact, w, n * 4);
    out[0] = out[1] = 0;
    int found = ioreg_scan(exact, n, kKey, 2, anywhere, out);
    free(exact);
    return found;
}

static void kernel_replies(int count) {
    for (int i = 0; i < count; i++) {
        int64_t v[2];
        reply();
        CHECK(scan(R.w, R.n, 0, v) == R.top_found && v[0] == R.top[0] && v[1] == R.top[1]);
        CHECK(scan(R.w, R.n, 1, v) == R.sum_found && v[0] == R.sum[0] && v[1] == R.sum[1]);
        CHECK(scan(R.w, dice((uint32_t)R.n), (int)dice(2), v) == -1);  // cut short
        for (uint32_t k = 1 + dice(4); k; k--) {
            uint32_t at = 1 + dice((uint32_t)R.n - 1);
            R.w[at] = dice(3) ? R.w[at] ^ 1u << dice(32) : dice(2) ? 0xffffffff : R.w[1 + dice((uint32_t)R.n - 1)];
        }
        for (int anywhere = 0; anywhere < 2; anywhere++) CHECK(scan(R.w, R.n, anywhere, v) >= -1);
    }
}

// ---- Text ------------------------------------------------------------------------------
static char *pieces(const char *const piece[], uint32_t n, uint32_t most) {
    char text[2048] = "";
    for (uint32_t k = dice(most + 1); k; k--) {
        if (dice(8)) { strlcat(text, piece[dice(n)], sizeof text); continue; }
        char any[2] = {(char)(1 + dice(127)), 0};
        strlcat(text, any, sizeof text);
    }
    return strdup(text);
}

static void stored_tiles(int count) {
    static const char *const piece[] = {"cpu", "gpu", "memory", "mem", "net", "network", "disk", "power", "sensors", "temperature", "battery", "none",
                                        ":", ":", ":", ",", ",", ",", "number", "graph", "both", "text", "chart", "spark", ":both,", ":graph,"};
    for (int i = 0; i < count; i++) {
        char *text = pieces(piece, sizeof piece / sizeof piece[0], 30), out[256];
        config_t c, before, again;
        memset(&c, 0, sizeof c);
        config_default(&c);
        before = c;
        if (!config_parse_tiles(&c, text)) CHECK(!memcmp(&c, &before, sizeof c));
        unsigned seen = 0;
        CHECK(c.tiles >= 0 && c.tiles <= M_COUNT);
        for (int k = 0; k < c.tiles; k++) {
            CHECK(c.tile[k].metric < M_COUNT && !(seen & 1u << c.tile[k].metric) && c.tile[k].style >= STYLE_NUMBER && c.tile[k].style <= STYLE_BOTH);
            seen |= 1u << c.tile[k].metric;
        }
        config_format_tiles(&c, out, sizeof out);  // what is written is what will be read
        again = before;
        CHECK(config_parse_tiles(&again, out) && again.tiles == c.tiles && !memcmp(again.tile, c.tile, (size_t)c.tiles * sizeof c.tile[0]));
        free(text);
    }
}

static int is_utf8(const char *s) {
    while (*s) {
        unsigned char c = (unsigned char)*s++;
        int more = c < 0x80 ? 0 : c >> 5 == 6 ? 1 : c >> 4 == 14 ? 2 : c >> 3 == 30 ? 3 : -1;
        if (more < 0) return 0;
        while (more--)
            if (((unsigned char)*s++ & 0xc0) != 0x80) return 0;
    }
    return 1;
}

static void program_paths(int count) {
    static const char *const piece[] = {"/", "/", "/", "/Applications/", ".app/", ".app", "Contents/MacOS/", ".xpc/", ".appex/", "versions", "bin", "current",
                                        "2.1.357", "v18", "com.apple.", "A Name", "\xc3\xbc", "\xe6\x97\xa5\xe6\x9c\xac", "\xf0\x9f\x8d\x8e", "."};
    for (int i = 0; i < count; i++) {
        char *path = pieces(piece, sizeof piece / sizeof piece[0], 24);
        size_t cap = 1 + dice(64);
        char *name = malloc(cap);
        memset(name, 'x', cap);
        path_kind_t kind = name_from_path(path, name, cap);
        CHECK(kind >= PATH_COMMAND && kind <= PATH_APP);
        CHECK(memchr(name, 0, cap) && !strchr(name, '/') && is_utf8(name));
        looks_like_version(name);
        free(name);
        free(path);
    }
}

int main(int argc, char **argv) {
    int n = rounds(argc, argv, 50000);
    g_test = "kernel_replies", kernel_replies(n);
    g_test = "stored_tiles", stored_tiles(n);
    g_test = "program_paths", program_paths(n);
    return report();
}
