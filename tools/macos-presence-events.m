/* Manual observation only. These events do not authorize speech. */
#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#include <stdio.h>

static NSTimeInterval started;

static void observe_event(NSNotificationCenter *center, NSString *name, const char *label,
                          NSMutableArray *registrations) {
    id token = [center addObserverForName:name object:nil queue:[NSOperationQueue mainQueue]
                              usingBlock:^(NSNotification *notification) {
        (void)notification;
        NSTimeInterval elapsed = [NSProcessInfo processInfo].systemUptime - started;
        printf("%.3f %s\n", elapsed, label);
        fflush(stdout);
    }];
    [registrations addObject:@[center, token]];
}

int main(void) {
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        started = [NSProcessInfo processInfo].systemUptime;
        NSMutableArray *registrations = [NSMutableArray array];
        NSNotificationCenter *distributed = [NSDistributedNotificationCenter defaultCenter];
        NSNotificationCenter *workspace = [[NSWorkspace sharedWorkspace] notificationCenter];

        /* These distributed notification names are undocumented; report only observations. */
        observe_event(distributed, @"com.apple.screenIsLocked", "screen_locked_notification", registrations);
        observe_event(distributed, @"com.apple.screenIsUnlocked", "screen_unlocked_notification", registrations);
        observe_event(workspace, NSWorkspaceSessionDidResignActiveNotification, "session_resigned_active", registrations);
        observe_event(workspace, NSWorkspaceSessionDidBecomeActiveNotification, "session_became_active", registrations);
        observe_event(workspace, NSWorkspaceWillSleepNotification, "system_will_sleep", registrations);
        observe_event(workspace, NSWorkspaceDidWakeNotification, "system_did_wake", registrations);
        observe_event(workspace, NSWorkspaceScreensDidSleepNotification, "screens_did_sleep", registrations);
        observe_event(workspace, NSWorkspaceScreensDidWakeNotification, "screens_did_wake", registrations);

        puts("Observation only; events can be delayed or missing. No presence decision is made.");
        puts("Running for up to two minutes; Ctrl-C stops the probe.");
        NSDate *end = [NSDate dateWithTimeIntervalSinceNow:120.0];
        while ([end timeIntervalSinceNow] > 0) {
            [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.5]];
        }
        for (NSArray *registration in registrations) {
            [registration[0] removeObserver:registration[1]];
        }
    }
    return 0;
}
