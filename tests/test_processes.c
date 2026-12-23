#include "processes.h"
#include "test.h"

#include <unistd.h>

static void names_from_paths(void) {
    static const struct { const char *path, *name; path_kind_t kind; } c[] = {
        {"/Applications/Safari.app/Contents/MacOS/Safari", "Safari", PATH_APP},
        {"/Applications/Google Chrome.app/Contents/Frameworks/X.framework/Helpers/Google Chrome Helper.app/Contents/MacOS/Google Chrome Helper", "Google Chrome", PATH_APP_HELPER},
        {"/Applications/Xcode.app/Contents/Developer/usr/bin/make", "Xcode", PATH_APP_HELPER},
        {"/usr/sbin/cfprefsd", "cfprefsd", PATH_COMMAND},
        {"/usr/libexec/com.apple.hiservices", "hiservices", PATH_COMMAND},
        {"/opt/tool/versions/2.1.357", "tool", PATH_COMMAND},
        {"/opt/node/current/bin/v18.2", "node", PATH_COMMAND},
        {"/System/Library/X.framework/XPCServices/com.apple.WebKit.GPU.xpc/Contents/MacOS/com.apple.WebKit.GPU", "WebKit.GPU", PATH_SERVICE},
        {"/", "", PATH_COMMAND},
        {"", "", PATH_COMMAND},
        {"1.2", "1.2", PATH_COMMAND},
    };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
        char name[64];
        CHECK(name_from_path(c[i].path, name, sizeof name) == c[i].kind);
        CHECK_STR(name, c[i].name);
    }
}

static void the_outermost_app_is_the_one(void) {
    static const struct { const char *path, *app; } c[] = {
        {"/Applications/Safari.app/Contents/MacOS/Safari", "/Applications/Safari.app"},
        {"/Applications/Xcode.app/Contents/Developer/Applications/Simulator.app/Contents/MacOS/Simulator", "/Applications/Xcode.app"},
        {"/Applications/My.apple.app/Contents/MacOS/x", "/Applications/My.apple.app"},
        {"/usr/bin/true", ""}, {"/tmp/x.app", ""}, {"", ""},
    };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
        size_t n = app_in_path(c[i].path);
        CHECK(n == strlen(c[i].app) && !strncmp(c[i].path, c[i].app, n));
    }
}

static void characters_are_not_cut_in_two(void) {
    char name[8];
    name_from_path("/Applications/\xc3\xbc\xc3\xbc\xc3\xbc\xc3\xbc.app/Contents/MacOS/x", name, sizeof name);
    CHECK_STR(name, "\xc3\xbc\xc3\xbc\xc3\xbc");
}

static void versions(void) {
    CHECK(looks_like_version("2.1.357") && looks_like_version("v18.2") && looks_like_version("3"));
    CHECK(!looks_like_version("") && !looks_like_version("v") && !looks_like_version("vim") && !looks_like_version("7zip"));
}

static void this_process(void) {
    static pid_t pid[20000];
    int n = processes_list(pid, 20000), me = 0;
    for (int i = 0; i < n; i++) {
        me |= pid[i] == getpid();
        CHECK(!i || pid[i] > pid[i - 1]);
    }
    CHECK(me);
    use_t u = {0};
    char name[48];
    CHECK(process_job(getpid()) == JOB_OWN);
    CHECK(process_use(getpid(), JOB_OWN, 1, &u) && u.cpu > 0 && u.memory > 1e6);
    CHECK(!process_use(99998, JOB_NONE, 0, &u));
    CHECK(!process_name(getpid(), name, sizeof name));
    CHECK_STR(name, "test_processes");
    process_name(0, name, sizeof name);
    CHECK_STR(name, "kernel_task");
}

int main(void) {
    RUN(names_from_paths);
    RUN(the_outermost_app_is_the_one);
    RUN(characters_are_not_cut_in_two);
    RUN(versions);
    RUN(this_process);
    return report();
}
