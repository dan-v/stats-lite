// What becomes of a notification that is sent while macOS still asks whether the app may send any?
#import <AppKit/AppKit.h>
#import <UserNotifications/UserNotifications.h>
static NSDate *g_start;
static NSString *g_log;
static void say(NSString *s) {
    @synchronized(NSApp) {
        NSString *line = [NSString stringWithFormat:@"%5.1f s  %@\n", -g_start.timeIntervalSinceNow, s];
        FILE *f = fopen(g_log.UTF8String, "a"); fputs(line.UTF8String, f); fclose(f);
    }
}
@interface D : NSObject <NSApplicationDelegate, UNUserNotificationCenterDelegate> @end
@implementation D
- (void)userNotificationCenter:(UNUserNotificationCenter *)c willPresentNotification:(UNNotification *)n withCompletionHandler:(void (^)(UNNotificationPresentationOptions))done {
    say([NSString stringWithFormat:@"shown: %@", n.request.identifier]);
    done(UNNotificationPresentationOptionBanner | UNNotificationPresentationOptionList);
}
@end
static void add(NSString *name) {
    UNMutableNotificationContent *c = [UNMutableNotificationContent new];
    c.title = name; c.body = @"text";
    [UNUserNotificationCenter.currentNotificationCenter addNotificationRequest:[UNNotificationRequest requestWithIdentifier:name content:c trigger:nil]
        withCompletionHandler:^(NSError *e) { say([NSString stringWithFormat:@"add %@: %@", name, e ? [NSString stringWithFormat:@"%@ %ld %@", e.domain, (long)e.code, e.localizedDescription] : @"no error"]); }];
}
static void look(void) {
    UNUserNotificationCenter *c = UNUserNotificationCenter.currentNotificationCenter;
    [c getNotificationSettingsWithCompletionHandler:^(UNNotificationSettings *s) { say([NSString stringWithFormat:@"status %ld", (long)s.authorizationStatus]); }];
    [c getDeliveredNotificationsWithCompletionHandler:^(NSArray<UNNotification *> *all) {
        NSMutableArray *names = [NSMutableArray array]; for (UNNotification *n in all) [names addObject:n.request.identifier];
        say([NSString stringWithFormat:@"delivered: %@", [names componentsJoinedByString:@", "]]); }];
}
static void ask(NSString *name, BOOL then) {
    say([NSString stringWithFormat:@"asks: %@", name]);
    [UNUserNotificationCenter.currentNotificationCenter requestAuthorizationWithOptions:UNAuthorizationOptionAlert | UNAuthorizationOptionSound completionHandler:^(BOOL granted, NSError *e) {
        say([NSString stringWithFormat:@"answer to %@: %d %@", name, granted, e.localizedDescription ?: @""]);
        if (granted && then) add([name stringByAppendingString:@"-after"]);
    }];
}
static void at(double s, void (^what)(void)) { dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(s * 1e9)), dispatch_get_main_queue(), what); }
int main(int argc, char **argv) {
    @autoreleasepool {
        g_start = [NSDate date];
        [NSApplication sharedApplication];
        g_log = @(argv[1]);
        D *d = [D new];
        NSApp.delegate = d; NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
        UNUserNotificationCenter.currentNotificationCenter.delegate = d;
        look();
        at(1, ^{ ask(@"question", NO); });
        at(1.5, ^{ add(@"Sent while macOS asks"); });
        if (argc > 2) at(30, ^{ add(@"Sent after the answer"); });
        for (int i = 0; i < 4; i++) at(15 + i * 10, ^{ look(); });
        at(58, ^{ [NSApp terminate:nil]; });
        [NSApp run];
    }
}
