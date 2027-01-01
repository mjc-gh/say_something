/* Observation only: never enables delivery or decides that a session is safe. */
#include <CoreGraphics/CoreGraphics.h>
#include <SystemConfiguration/SystemConfiguration.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

static const char *boolean_field(CFDictionaryRef session, CFStringRef key) {
    if (session == NULL) return "unknown";
    CFTypeRef value = CFDictionaryGetValue(session, key);
    if (value == NULL) return "absent";
    if (CFGetTypeID(value) != CFBooleanGetTypeID()) return "invalid";
    return CFBooleanGetValue((CFBooleanRef)value) ? "true" : "false";
}

static const char *session_user_matches(CFDictionaryRef session) {
    if (session == NULL) return "unknown";
    CFTypeRef value = CFDictionaryGetValue(session, kCGSessionUserIDKey);
    if (value == NULL || CFGetTypeID(value) != CFNumberGetTypeID()) return "unknown";
    int64_t uid;
    if (!CFNumberGetValue((CFNumberRef)value, kCFNumberSInt64Type, &uid) || uid < 0) {
        return "unknown";
    }
    return (uint64_t)uid == (uint64_t)geteuid() ? "yes" : "no";
}

static const char *console_user_matches(void) {
    uid_t uid;
    gid_t gid;
    CFStringRef user = SCDynamicStoreCopyConsoleUser(NULL, &uid, &gid);
    if (user == NULL) return "unknown";
    bool loginwindow = CFEqual(user, CFSTR("loginwindow"));
    CFRelease(user);
    if (loginwindow) return "unknown";
    return uid == geteuid() ? "yes" : "no";
}

static const char *idle_bucket(void) {
    double seconds = CGEventSourceSecondsSinceLastEventType(
        kCGEventSourceStateCombinedSessionState, kCGAnyInputEventType);
    if (!isfinite(seconds) || seconds < 0) return "unknown";
    return seconds < 120.0 ? "under_2m" : "at_least_2m";
}

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    puts("Observation only; absent lock key does not mean unlocked. Ctrl-C to stop.");
    puts("sample session console_user on_console login_done lock_key idle");
    for (unsigned sample = 0; sample < 60; sample++) {
        CFDictionaryRef session = CGSessionCopyCurrentDictionary();
        /* This key is undocumented. Its absence is printed, not interpreted. */
        printf("%u %s %s %s %s %s %s\n", sample,
               session_user_matches(session), console_user_matches(),
               boolean_field(session, kCGSessionOnConsoleKey),
               boolean_field(session, kCGSessionLoginDoneKey),
               boolean_field(session, CFSTR("CGSSessionScreenIsLocked")),
               idle_bucket());
        if (session != NULL) CFRelease(session);
        sleep(2);
    }
    return 0;
}
