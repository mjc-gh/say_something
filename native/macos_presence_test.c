#include <assert.h>
#include <stdint.h>

int say_something_macos_presence_evaluate(
    int session_user_matches,
    int console_user_matches,
    int on_console,
    int login_done,
    int explicit_locked,
    int idle_available,
    double idle_seconds,
    uint64_t threshold_seconds);

enum { UNKNOWN = 0, AWAY = 1 };

#define EVAL(session, console, on_console, login, lock, idle_ok, idle, threshold) \
    say_something_macos_presence_evaluate(session, console, on_console, login, lock, idle_ok, idle, threshold)

int main(void) {
    /* Active-looking signals are still unknown when no supported unlock proof exists. */
    assert(EVAL(1, 1, 1, 1, -1, 1, 4.0, 120) == UNKNOWN); /* absent lock key */
    assert(EVAL(1, 1, 1, 1, 0, 1, 4.0, 120) == UNKNOWN); /* private false is not proof */
    assert(EVAL(1, 1, 1, 1, -1, 1, 119.9, 120) == UNKNOWN); /* recent input */

    /* Definite negative facts block, including explicit lock and idle threshold. */
    assert(EVAL(1, 1, 1, 1, 1, 1, 1.0, 120) == AWAY);
    assert(EVAL(1, 1, 1, 1, -1, 1, 120.0, 120) == AWAY);
    assert(EVAL(0, 0, 1, 1, -1, 1, 1.0, 120) == AWAY);
    assert(EVAL(1, 1, 0, 1, -1, 1, 1.0, 120) == AWAY);
    assert(EVAL(1, 1, 1, 0, -1, 1, 1.0, 120) == AWAY);

    /* Missing, contradictory, malformed, and invalid-threshold inputs fail closed. */
    assert(EVAL(-1, 1, 1, 1, -1, 1, 1.0, 120) == UNKNOWN);
    assert(EVAL(1, -1, 1, 1, -1, 1, 1.0, 120) == UNKNOWN);
    assert(EVAL(1, 1, -1, 1, -1, 1, 1.0, 120) == UNKNOWN);
    assert(EVAL(1, 1, 1, 1, -1, -1, 0.0, 120) == UNKNOWN);
    assert(EVAL(1, 1, 1, 1, 2, 1, 1.0, 120) == UNKNOWN);
    assert(EVAL(1, 1, 1, 1, -1, 1, -1.0, 120) == UNKNOWN);
    assert(EVAL(1, 1, 1, 1, -1, 1, 1.0, 0) == UNKNOWN);
    assert(EVAL(1, 1, 1, 1, -1, 1, 1.0, 901) == UNKNOWN);
    assert(EVAL(1, 0, 1, 1, -1, 1, 1.0, 120) == UNKNOWN); /* conflicting identity */
    assert(EVAL(-2, 1, 1, 1, 1, 1, 1.0, 120) == UNKNOWN); /* malformed identity */
    assert(EVAL(1, 1, 1, 1, -2, 1, 1.0, 120) == UNKNOWN); /* malformed lock type */
    assert(EVAL(1, 1, 1, 1, -1, -2, 1.0, 120) == UNKNOWN); /* malformed idle */
    return 0;
}
