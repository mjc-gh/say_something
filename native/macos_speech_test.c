#define _DARWIN_C_SOURCE 1
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

int32_t say_something_macsay_test_start(const char *, const uint8_t *, size_t, uint64_t *);
int32_t say_something_macsay_test_pid(uint64_t);
int32_t say_something_macsay_test_sent(uint64_t);
uint64_t say_something_macsay_test_signal_calls(void);
uint64_t say_something_macsay_test_wait_calls(void);
int32_t say_something_macsay_test_orphan_count(void);
void say_something_macsay_test_sweep(void);
void say_something_macsay_test_fail_next_signal(int32_t);
void say_something_macsay_test_fail_next_wait(int32_t);
void say_something_macsay_test_force_wait_running(bool);
void say_something_macsay_test_force_send_epipe_after_child_exit(void);
int32_t say_something_macsay_poll(uint64_t);
int32_t say_something_macsay_finish(uint64_t);
int32_t say_something_macsay_cancel(uint64_t, uint64_t);

#define TEXT_SIZE 16710u

static volatile sig_atomic_t timeout_requested;
static uint64_t active_token;
static uint64_t now_ns(void);
static void pause_ms(long milliseconds);
static bool cleanup_test_children(void);

static uint64_t cleanup_now_ns(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
}

static void test_timeout_signal(int signal_number) {
    (void)signal_number;
    timeout_requested = 1;
}

static void test_failure(int line, int status) {
    bool children_clean = cleanup_test_children();
    if (!children_clean) {
        fprintf(stderr, "native speech test cleanup failed: %d orphaned child handle(s) remain\n",
                (int)say_something_macsay_test_orphan_count());
    }
    fprintf(stderr, "native speech test failed at line %d\n", line);
    exit(status);
}

#undef assert
#define assert(condition) do { \
    if (timeout_requested) test_failure(__LINE__, 124); \
    if (!(condition)) test_failure(__LINE__, 1); \
} while (0)

static uint64_t now_ns(void) {
    struct timespec now;
    assert(clock_gettime(CLOCK_MONOTONIC, &now) == 0);
    return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
}

static int start_fake(const char *program, const uint8_t *text, size_t length, uint64_t *token) {
    int result = say_something_macsay_test_start(program, text, length, token);
    if (result == 0) active_token = *token;
    return result;
}

static void start_cleanup_child(const char *program) {
    assert(setenv("OPENROUTER_API_KEY", "synthetic-openrouter-key", 1) == 0);
    assert(setenv("ANTHROPIC_API_KEY", "synthetic-anthropic-key", 1) == 0);
    assert(setenv("SAY_TEST_ALLOWED", "preserve-me", 1) == 0);
    assert(setenv("SAY_TEST_MODE", "sleep-no-reader", 1) == 0);
    const uint8_t synthetic[] = {'x'};
    uint64_t token = 0;
    assert(start_fake(program, synthetic, sizeof(synthetic), &token) == 0);
    int32_t pid = say_something_macsay_test_pid(token);
    assert(pid > 0);
    FILE *pid_file = fopen(getenv("SAY_TEST_CHILD_PID_FILE"), "wb");
    assert(pid_file != NULL);
    assert(fprintf(pid_file, "%d\n", pid) > 0);
    assert(fclose(pid_file) == 0);
}

static bool cleanup_test_children(void) {
    say_something_macsay_test_force_wait_running(false);
    say_something_macsay_test_fail_next_wait(0);
    say_something_macsay_test_fail_next_signal(0);
    if (active_token != 0) {
        (void)say_something_macsay_cancel(active_token, 1000000000ull);
        active_token = 0;
    }
    uint64_t now = cleanup_now_ns();
    uint64_t deadline = UINT64_MAX - now < 2000000000ull ? UINT64_MAX : now + 2000000000ull;
    while (say_something_macsay_test_orphan_count() != 0 && cleanup_now_ns() < deadline) {
        say_something_macsay_test_sweep();
        pause_ms(1);
    }
    return say_something_macsay_test_orphan_count() == 0;
}

static void pause_ms(long milliseconds) {
    struct timespec delay = {milliseconds / 1000, (milliseconds % 1000) * 1000000L};
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR) {}
}

static void assert_child_reaped(int32_t pid) {
    int status = 0;
    errno = 0;
    assert(waitpid((pid_t)pid, &status, WNOHANG) == -1);
    assert(errno == ECHILD);
}

static void sweep_until_clear(int32_t pid) {
    uint64_t deadline = now_ns() + 2000000000ull;
    while (say_something_macsay_test_orphan_count() != 0 && now_ns() < deadline) {
        say_something_macsay_test_sweep();
        pause_ms(1);
    }
    assert(say_something_macsay_test_orphan_count() == 0);
    assert_child_reaped(pid);
}

static int poll_to_exit(uint64_t token, uint64_t budget_ns) {
    uint64_t deadline = now_ns() + budget_ns;
    for (;;) {
        int result = say_something_macsay_poll(token);
        assert(!timeout_requested);
        if (result != 0) return result;
        if (now_ns() >= deadline) return 0;
        pause_ms(1);
    }
}

static int fake_child(int argc, char **argv) {
    const char *mode = getenv("SAY_TEST_MODE");
    if (mode == NULL) return -1;
    /* Test constructor shares production's fixed -f - argv builder. There is
     * no rate override and no utterance argument.
     */
    assert(argc == 3);
    assert(strcmp(argv[1], "-f") == 0 && strcmp(argv[2], "-") == 0);
    if (getenv("OPENROUTER_API_KEY") != NULL || getenv("ANTHROPIC_API_KEY") != NULL ||
        getenv("SAY_TEST_ALLOWED") == NULL || strcmp(getenv("SAY_TEST_ALLOWED"), "preserve-me") != 0) {
        return 94;
    }
    if (strcmp(mode, "cat") == 0 || strcmp(mode, "env-check") == 0 ||
        strcmp(mode, "stderr-check") == 0) {
        FILE *argc_file = fopen(getenv("SAY_TEST_ARGC"), "wb");
        assert(argc_file != NULL);
        assert(fputc((char)'0' + (argc - 3), argc_file) == '0');
        assert(fclose(argc_file) == 0);
        FILE *output = fopen(getenv("SAY_TEST_CAPTURE"), "wb");
        assert(output != NULL);
        uint8_t buffer[1024];
        for (;;) {
            ssize_t got = read(STDIN_FILENO, buffer, sizeof(buffer));
            if (got == 0) break;
            assert(got > 0);
            assert(fwrite(buffer, 1, (size_t)got, output) == (size_t)got);
        }
        assert(fclose(output) == 0);
        if (strcmp(mode, "stderr-check") == 0) {
            static const char marker[] = "SAY_TEST_CHILD_STDERR_SENTINEL\n";
            if (write(STDERR_FILENO, marker, sizeof(marker) - 1) != (ssize_t)(sizeof(marker) - 1)) return 96;
        }
        return 0;
    }
    if (strcmp(mode, "partial") == 0) {
        uint8_t byte;
        assert(read(STDIN_FILENO, &byte, 1) == 1);
        return 7;
    }
    if (strcmp(mode, "exit-fast") == 0) return 0;
    if (strcmp(mode, "close-stdin") == 0) assert(close(STDIN_FILENO) == 0);
    if (strcmp(mode, "sleep-no-reader") == 0 || strcmp(mode, "close-stdin") == 0) {
        pause_ms(30000);
        return 0;
    }
    return 95;
}

static void reset_child_term_action(void) {
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    (void)sigaction(SIGTERM, &action, NULL);
}

static void expect_rejected(const char *program, const uint8_t *text, size_t length) {
    uint64_t token = 0;
    assert(start_fake(program, text, length, &token) != 0);
    assert(token == 0);
}

int main(int argc, char **argv) {
    if (getenv("SAY_TEST_MODE") != NULL) {
        reset_child_term_action();
        return fake_child(argc, argv);
    }
    bool assert_cleanup_mode = argc == 2 && strcmp(argv[1], "--assert-cleanup") == 0;
    bool timeout_cleanup_mode = argc == 2 && strcmp(argv[1], "--timeout-cleanup") == 0;
    bool ignore_term_cleanup_mode = argc == 2 && strcmp(argv[1], "--ignore-term-cleanup") == 0;
    assert(argc == 1 || assert_cleanup_mode || timeout_cleanup_mode || ignore_term_cleanup_mode);
    if (ignore_term_cleanup_mode) {
        start_cleanup_child(argv[0]);
        struct sigaction ignore_action;
        memset(&ignore_action, 0, sizeof(ignore_action));
        ignore_action.sa_handler = SIG_IGN;
        sigemptyset(&ignore_action.sa_mask);
        assert(sigaction(SIGTERM, &ignore_action, NULL) == 0);
        for (;;) pause_ms(20);
    }
    struct sigaction timeout_action;
    memset(&timeout_action, 0, sizeof(timeout_action));
    timeout_action.sa_handler = test_timeout_signal;
    sigemptyset(&timeout_action.sa_mask);
    assert(sigaction(SIGTERM, &timeout_action, NULL) == 0);
    if (assert_cleanup_mode || timeout_cleanup_mode) {
        start_cleanup_child(argv[0]);
        if (assert_cleanup_mode) test_failure(__LINE__, 1);
        for (;;) {
            pause_ms(20);
            assert(!timeout_requested);
        }
    }
    const char *fake = argv[0];

    uint8_t *text = malloc(TEXT_SIZE);
    assert(text != NULL);
    for (size_t i = 0; i < TEXT_SIZE; i++) text[i] = (uint8_t)('a' + (i % 23));
    assert(setenv("OPENROUTER_API_KEY", "synthetic-openrouter-key", 1) == 0);
    assert(setenv("ANTHROPIC_API_KEY", "synthetic-anthropic-key", 1) == 0);
    assert(setenv("SAY_TEST_ALLOWED", "preserve-me", 1) == 0);
    expect_rejected("/path/that/does/not/exist", text, TEXT_SIZE);
    expect_rejected(fake, text, TEXT_SIZE + 1);

    uint64_t token = 0;
    assert(setenv("SAY_TEST_MODE", "cat", 1) == 0);
    assert(start_fake(fake, text, TEXT_SIZE, &token) == 0);
    int32_t pid = say_something_macsay_test_pid(token);
    assert(pid > 0);
    assert(poll_to_exit(token, 5000000000ull) == 1);
    assert(say_something_macsay_finish(token) == 0);
    assert_child_reaped(pid);

    /* Make the child exit after the initial WNOHANG check but before send.
     * EPIPE must trigger an exact-child reap, not leave a false active handle.
     */
    token = 0;
    assert(setenv("SAY_TEST_MODE", "exit-fast", 1) == 0);
    assert(start_fake(fake, text, TEXT_SIZE, &token) == 0);
    pid = say_something_macsay_test_pid(token);
    assert(getpgid((pid_t)pid) == (pid_t)pid);
    uint64_t signals_before_send_race = say_something_macsay_test_signal_calls();
    say_something_macsay_test_force_send_epipe_after_child_exit();
    assert(say_something_macsay_poll(token) == 1);
    assert(say_something_macsay_finish(token) == 1);
    assert_child_reaped(pid);
    assert(say_something_macsay_test_signal_calls() == signals_before_send_race);
    uint64_t waits_after_normal_finish = say_something_macsay_test_wait_calls();
    assert(say_something_macsay_finish(token) == 2);
    assert(say_something_macsay_poll(token) == -1);
    assert(say_something_macsay_cancel(token, 1000000ull) == 0);
    assert(say_something_macsay_test_wait_calls() == waits_after_normal_finish);

    FILE *captured = fopen(getenv("SAY_TEST_CAPTURE"), "rb");
    assert(captured != NULL);
    uint8_t *readback = malloc(TEXT_SIZE);
    assert(readback != NULL);
    assert(fread(readback, 1, TEXT_SIZE, captured) == TEXT_SIZE);
    assert(fgetc(captured) == EOF);
    assert(fclose(captured) == 0);
    assert(memcmp(text, readback, TEXT_SIZE) == 0);
    free(readback);
    FILE *argc_file = fopen(getenv("SAY_TEST_ARGC"), "rb");
    assert(argc_file != NULL);
    assert(fgetc(argc_file) == '0');
    assert(fgetc(argc_file) == EOF);
    fclose(argc_file);

    /* Filter the two provider credentials from the child without changing
     * this process's environment; the child also checks a benign var passes.
     */
    token = 0;
    assert(setenv("SAY_TEST_MODE", "env-check", 1) == 0);
    assert(start_fake(fake, text, TEXT_SIZE, &token) == 0);
    assert(strcmp(getenv("OPENROUTER_API_KEY"), "synthetic-openrouter-key") == 0);
    assert(strcmp(getenv("ANTHROPIC_API_KEY"), "synthetic-anthropic-key") == 0);
    pid = say_something_macsay_test_pid(token);
    assert(poll_to_exit(token, 5000000000ull) == 1);
    assert(say_something_macsay_finish(token) == 0);
    assert_child_reaped(pid);

    /* The fake child's stderr is deliberately sensitive and must be discarded
     * by the native boundary rather than forwarded to the worker/test process.
     */
    token = 0;
    assert(setenv("SAY_TEST_MODE", "stderr-check", 1) == 0);
    assert(start_fake(fake, text, TEXT_SIZE, &token) == 0);
    pid = say_something_macsay_test_pid(token);
    assert(poll_to_exit(token, 5000000000ull) == 1);
    assert(say_something_macsay_finish(token) == 0);
    assert_child_reaped(pid);

    /* A child that consumes a prefix then exits nonzero cannot complete. */
    token = 0;
    assert(setenv("SAY_TEST_MODE", "partial", 1) == 0);
    assert(start_fake(fake, text, TEXT_SIZE, &token) == 0);
    pid = say_something_macsay_test_pid(token);
    assert(getpgid((pid_t)pid) == (pid_t)pid);
    int partial_state = poll_to_exit(token, 5000000000ull);
    if (partial_state == 0) {
        assert(say_something_macsay_cancel(token, 2000000000ull) == 1);
        assert_child_reaped(pid);
        assert(0 && "partial reader did not exit");
    }
    assert(partial_state == 1);
    assert(say_something_macsay_finish(token) != 0);
    assert_child_reaped(pid);

    /* Immediate exit before the parent can feed the complete text is failure. */
    token = 0;
    assert(setenv("SAY_TEST_MODE", "exit-fast", 1) == 0);
    assert(start_fake(fake, text, TEXT_SIZE, &token) == 0);
    pid = say_something_macsay_test_pid(token);
    int fast_state = poll_to_exit(token, 2000000000ull);
    if (fast_state == 0) {
        assert(say_something_macsay_cancel(token, 2000000000ull) == 1);
        assert_child_reaped(pid);
        assert(0 && "fast-exit child did not exit");
    }
    if (fast_state != 1) {
        siginfo_t info;
        memset(&info, 0, sizeof(info));
        errno = 0;
        int observed = waitid(P_PID, (id_t)pid, &info, WEXITED | WNOHANG | WNOWAIT);
        int waitid_errno = errno;
        errno = 0;
        int alive = kill((pid_t)pid, 0) == 0;
        int kill_errno = errno;
        fprintf(stderr,
            "fast-exit diagnostic: poll=%d sent=%d waitid=%d waitid_errno=%d si_pid=%d si_code=%d si_status=%d alive=%d kill_errno=%d pgid=%d\n",
            fast_state, say_something_macsay_test_sent(token), observed, waitid_errno,
            (int)info.si_pid, info.si_code, info.si_status, alive, kill_errno,
            (int)getpgid((pid_t)pid));
    }
    assert(fast_state == 1);
    assert(say_something_macsay_finish(token) != 0);
    assert_child_reaped(pid);

    /* A still-live process whose stdin was closed must report EPIPE as a
     * transport failure, not receive SIGPIPE in the worker or complete.
     */
    token = 0;
    assert(setenv("SAY_TEST_MODE", "close-stdin", 1) == 0);
    assert(start_fake(fake, text, TEXT_SIZE, &token) == 0);
    pid = say_something_macsay_test_pid(token);
    pause_ms(30);
    int broken_pipe = 0;
    for (unsigned i = 0; i < 100; i++) {
        int state = say_something_macsay_poll(token);
        if (state < 0) { broken_pipe = 1; break; }
        assert(state == 0);
    }
    assert(broken_pipe);
    assert(say_something_macsay_cancel(token, 2000000000ull) == 1);
    assert_child_reaped(pid);

    /* Repeated polls against a full, non-reading channel must remain nonblocking;
     * cancellation during this feed must kill the fresh group and reap the child.
     */
    token = 0;
    assert(setenv("SAY_TEST_MODE", "sleep-no-reader", 1) == 0);
    assert(start_fake(fake, text, TEXT_SIZE, &token) == 0);
    pid = say_something_macsay_test_pid(token);
    uint64_t began = now_ns();
    for (unsigned i = 0; i < 200; i++) assert(say_something_macsay_poll(token) == 0);
    uint64_t elapsed = now_ns() - began;
    assert(elapsed < 1000000000ull);
    int32_t sent = say_something_macsay_test_sent(token);
    assert(sent > 0 && (size_t)sent < TEXT_SIZE);
    began = now_ns();
    assert(say_something_macsay_cancel(token, 2000000000ull) == 1);
    elapsed = now_ns() - began;
    assert(elapsed < 2500000000ull);
    assert_child_reaped(pid);

    /* External reaping retires the active token without signaling a process
     * group that could now refer to a reused PID.
     */
    token = 0;
    assert(setenv("SAY_TEST_MODE", "exit-fast", 1) == 0);
    assert(start_fake(fake, text, TEXT_SIZE, &token) == 0);
    pid = say_something_macsay_test_pid(token);
    int external_status = 0;
    assert(waitpid((pid_t)pid, &external_status, 0) == (pid_t)pid);
    uint64_t signals_before_external_reap = say_something_macsay_test_signal_calls();
    assert(say_something_macsay_cancel(token, 100000000ull) == 0);
    assert(say_something_macsay_test_signal_calls() == signals_before_external_reap);
    uint64_t waits_after_external_reap = say_something_macsay_test_wait_calls();
    assert(say_something_macsay_finish(token) == 2);
    assert(say_something_macsay_cancel(token, 1000000ull) == 0);
    assert(say_something_macsay_test_wait_calls() == waits_after_external_reap);

    /* A failed signal is not reported as cleanup. The token is retired, and
     * the orphan registry retries a verified SIGKILL and exact-child reap.
     */
    token = 0;
    assert(setenv("SAY_TEST_MODE", "sleep-no-reader", 1) == 0);
    assert(start_fake(fake, text, TEXT_SIZE, &token) == 0);
    pid = say_something_macsay_test_pid(token);
    pause_ms(20);
    say_something_macsay_test_fail_next_signal(EPERM);
    assert(say_something_macsay_cancel(token, 50000000ull) == 0);
    assert(say_something_macsay_test_orphan_count() == 1);
    sweep_until_clear(pid);
    uint64_t signals_after_failed_cleanup = say_something_macsay_test_signal_calls();
    assert(say_something_macsay_poll(token) == -1);
    assert(say_something_macsay_finish(token) == 2);
    assert(say_something_macsay_cancel(token, 1000000ull) == 0);
    assert(say_something_macsay_test_signal_calls() == signals_after_failed_cleanup);

    /* A waitpid error cannot authorize process-group signaling. After the
     * injected error, a sweep confirms the child is still ours before KILL.
     */
    token = 0;
    assert(start_fake(fake, text, TEXT_SIZE, &token) == 0);
    pid = say_something_macsay_test_pid(token);
    pause_ms(20);
    uint64_t signals_before_wait_error = say_something_macsay_test_signal_calls();
    say_something_macsay_test_fail_next_wait(EIO);
    assert(say_something_macsay_cancel(token, 50000000ull) == 0);
    assert(say_something_macsay_test_signal_calls() == signals_before_wait_error);
    assert(say_something_macsay_test_orphan_count() == 1);
    sweep_until_clear(pid);

    /* Force WNOHANG to report running through the deadline. The adapter must
     * return failure, retire the token, and retain ownership for a later reap.
     */
    token = 0;
    assert(start_fake(fake, text, TEXT_SIZE, &token) == 0);
    pid = say_something_macsay_test_pid(token);
    say_something_macsay_test_force_wait_running(true);
    uint64_t signals_before_timeout = say_something_macsay_test_signal_calls();
    assert(say_something_macsay_cancel(token, 30000000ull) == 0);
    say_something_macsay_test_force_wait_running(false);
    assert(say_something_macsay_test_signal_calls() == signals_before_timeout + 2);
    assert(say_something_macsay_test_orphan_count() == 1);
    sweep_until_clear(pid);
    uint64_t waits_before_stale = say_something_macsay_test_wait_calls();
    assert(say_something_macsay_poll(token) == -1);
    assert(say_something_macsay_finish(token) == 2);
    assert(say_something_macsay_cancel(token, 1000000ull) == 0);
    assert(say_something_macsay_test_wait_calls() == waits_before_stale);

    free(text);
    puts("macOS native speech process boundary tests passed");
    return 0;
}
