#include <stdint.h>

enum {
    SAY_PRESENCE_UNKNOWN = 0,
    SAY_PRESENCE_AWAY = 1
};

/* Tri-state facts use -1 for unavailable, 0 for false, and 1 for true. */
static int valid_fact(int value) {
    return value >= -1 && value <= 1;
}

static int valid_idle_sample(int available, double seconds) {
    return valid_fact(available) && (available != 1 || (seconds >= 0.0 && seconds < 1.0e12));
}

int say_something_macos_presence_evaluate(
    int session_user_matches,
    int console_user_matches,
    int on_console,
    int login_done,
    int explicit_locked,
    int idle_available,
    double idle_seconds,
    uint64_t threshold_seconds) {
    if (!valid_fact(session_user_matches) || !valid_fact(console_user_matches) ||
        !valid_fact(on_console) || !valid_fact(login_done) || !valid_fact(explicit_locked) ||
        !valid_idle_sample(idle_available, idle_seconds) ||
        threshold_seconds < 60 || threshold_seconds > 900 || threshold_seconds % 60 != 0) {
        return SAY_PRESENCE_UNKNOWN;
    }

    if (session_user_matches >= 0 && console_user_matches >= 0 &&
        session_user_matches != console_user_matches) {
        return SAY_PRESENCE_UNKNOWN;
    }

    /* Positive negative evidence is useful even though it cannot prove presence. */
    if (explicit_locked == 1 || session_user_matches == 0 || console_user_matches == 0 ||
        on_console == 0 || login_done == 0 ||
        (idle_available == 1 && idle_seconds >= (double)threshold_seconds)) {
        return SAY_PRESENCE_AWAY;
    }

    /* No public signal here proves the screen is unlocked. Never claim Present. */
    return SAY_PRESENCE_UNKNOWN;
}

#if defined(__APPLE__)
#include <CoreGraphics/CoreGraphics.h>
#include <CoreFoundation/CoreFoundation.h>
#include <SystemConfiguration/SystemConfiguration.h>
#include <math.h>
#include <unistd.h>

static int number_matches_euid(CFDictionaryRef session) {
    if (session == NULL) return -1;
    CFTypeRef value = CFDictionaryGetValue(session, kCGSessionUserIDKey);
    if (value == NULL) return -1;
    if (CFGetTypeID(value) != CFNumberGetTypeID()) return -2;
    int64_t uid = -1;
    if (!CFNumberGetValue((CFNumberRef)value, kCFNumberSInt64Type, &uid) || uid < 0) return -2;
    return (uint64_t)uid == (uint64_t)geteuid() ? 1 : 0;
}

static int console_user_matches_euid(void) {
    uid_t uid;
    gid_t gid;
    CFStringRef user = SCDynamicStoreCopyConsoleUser(NULL, &uid, &gid);
    if (user == NULL) return -1;
    int is_loginwindow = CFEqual(user, CFSTR("loginwindow"));
    CFRelease(user);
    if (is_loginwindow) return 0;
    return uid == geteuid() ? 1 : 0;
}

static int boolean_fact(CFDictionaryRef session, CFStringRef key) {
    if (session == NULL) return -1;
    CFTypeRef value = CFDictionaryGetValue(session, key);
    if (value == NULL) return -1;
    if (CFGetTypeID(value) != CFBooleanGetTypeID()) return -2;
    return CFBooleanGetValue((CFBooleanRef)value) ? 1 : 0;
}

static int explicit_lock_fact(CFDictionaryRef session) {
    if (session == NULL) return -1;
    /* This private key is only accepted as affirmative locked evidence. */
    CFTypeRef value = CFDictionaryGetValue(session, CFSTR("CGSSessionScreenIsLocked"));
    if (value == NULL) return -1;
    if (CFGetTypeID(value) != CFBooleanGetTypeID()) return -2;
    return CFBooleanGetValue((CFBooleanRef)value) ? 1 : 0;
}

uint8_t say_something_macos_presence_probe(uint64_t threshold_seconds) {
    if (threshold_seconds < 60 || threshold_seconds > 900 || threshold_seconds % 60 != 0) {
        return SAY_PRESENCE_UNKNOWN;
    }
    CFDictionaryRef session = CGSessionCopyCurrentDictionary();
    int session_match = number_matches_euid(session);
    int console_match = console_user_matches_euid();
    int on_console = boolean_fact(session, kCGSessionOnConsoleKey);
    int login_done = boolean_fact(session, kCGSessionLoginDoneKey);
    int locked = explicit_lock_fact(session);
    double idle = CGEventSourceSecondsSinceLastEventType(
        kCGEventSourceStateCombinedSessionState, kCGAnyInputEventType);
    int idle_available = !isfinite(idle) ? -1 : (idle >= 0.0 && idle < 1.0e12 ? 1 : -2);
    int result = say_something_macos_presence_evaluate(
        session_match, console_match, on_console, login_done, locked,
        idle_available, idle, threshold_seconds);
    if (session != NULL) CFRelease(session);
    return (uint8_t)result;
}
#else
uint8_t say_something_macos_presence_probe(uint64_t threshold_seconds) {
    (void)threshold_seconds;
    return SAY_PRESENCE_UNKNOWN;
}
#endif
