// tips: tooltips that are on screen right now, and whose. Prints a name only if it is ours or the menu bar's.
#include <ApplicationServices/ApplicationServices.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID);
    int help = CGWindowLevelForKey(kCGHelpWindowLevelKey), n = 0;
    for (CFIndex i = 0; i < CFArrayGetCount(list); i++) {
        CFDictionaryRef w = CFArrayGetValueAtIndex(list, i);
        int layer = 0;
        char owner[128] = "";
        CFNumberGetValue(CFDictionaryGetValue(w, kCGWindowLayer), kCFNumberIntType, &layer);
        CFStringRef o = CFDictionaryGetValue(w, kCGWindowOwnerName);
        if (o) CFStringGetCString(o, owner, sizeof owner, kCFStringEncodingUTF8);
        int ours = strstr(owner, "Stats") != NULL, bar = strstr(owner, "MenuBar") != NULL || !strcmp(owner, "Control Center");
        if (layer == help) n++, printf("  a tooltip of %s\n", ours || bar ? owner : "another app");
        else if (ours) printf("  a window of %s at level %d\n", owner, layer);
    }
    printf("%d tooltips on screen\n", n);
    return 0;
}
