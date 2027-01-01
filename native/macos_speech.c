/*
 * Narrow, content-silent process boundary for macOS `say`.
 *
 * The child and its socket endpoint are owned here until waitpid reports that
 * exact child reaped.  The Blood worker only pumps a bounded nonblocking send
 * and checks this handle between presence polls.  A spawn syscall itself is
 * synchronous and has no strict latency bound.
 */
#define _DARWIN_C_SOURCE 1
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <spawn.h>

#ifndef SO_NOSIGPIPE
#define SO_NOSIGPIPE 0
#endif

extern char **environ;

#define SPEECH_TEXT_MAX 16710u
#define SPEECH_WRITE_MAX 2048u
#define SPEECH_REAP_SLICE_NS 5000000L

typedef struct SpeechChild {
    uint64_t token;
    pid_t pid;
    int input_fd;
    uint8_t *text;
    size_t length;
    size_t sent;
    int wait_status;
    bool reaped;
    bool send_failed;
    bool complete;
    bool cleanup_failed;
    bool orphaned;
    bool kill_pending;
    bool externally_reaped;
    struct SpeechChild *next;
} SpeechChild;

/* Handles are monotonically assigned IDs, never exposed addresses. C owns
 * active and orphaned children in one process-local registry. Calls are
 * serialized by the worker lifecycle; no process-wide signal or lock changes
 * are needed. Orphan tokens are retired immediately so stale Blood handles
 * can neither signal nor reap them a second time.
 */
static SpeechChild *children;
static uint64_t next_child_token = 1;

#ifdef SAY_SOMETHING_SPEECH_TESTING
static int test_wait_error;
static int test_force_wait_running;
static int test_signal_error;
static uint64_t test_signal_calls;
static uint64_t test_wait_calls;
static int test_force_send_epipe_after_child_exit;
#endif

static SpeechChild *find_child(uint64_t token, bool include_orphans) {
    for (SpeechChild *child = children; child != NULL; child = child->next) {
        if (child->token == token && (include_orphans || !child->orphaned)) return child;
    }
    return NULL;
}

static uint64_t allocate_child_token(void) {
    if (next_child_token == 0) return 0;
    uint64_t token = next_child_token;
    next_child_token = token == UINT64_MAX ? 0 : token + 1;
    return token;
}

static uint64_t monotonic_ns(void);

static void register_child(SpeechChild *child) {
    child->next = children;
    children = child;
}

static void free_child(SpeechChild *child);

static void retire_child(SpeechChild *child) {
    SpeechChild **cursor = &children;
    while (*cursor != NULL && *cursor != child) cursor = &(*cursor)->next;
    if (*cursor == child) *cursor = child->next;
    child->next = NULL;
}

static void retire_and_free(SpeechChild *child) {
    retire_child(child);
    free_child(child);
}

static int retire_cancelled(SpeechChild *child, uint64_t deadline) {
    uint64_t now = monotonic_ns();
    int cleaned = !child->cleanup_failed && now != 0 && now <= deadline;
    retire_and_free(child);
    return cleaned;
}

static bool close_input(SpeechChild *child) {
    if (child->input_fd >= 0) {
        int fd = child->input_fd;
        child->input_fd = -1;
        if (close(fd) == 0) return true;
        child->cleanup_failed = true;
        return false;
    }
    return true;
}

static void free_child(SpeechChild *child) {
    if (child == NULL) return;
    close_input(child);
    if (child->text != NULL) {
        memset(child->text, 0, child->length);
        free(child->text);
    }
    free(child);
}

static pid_t wait_child(pid_t pid, int *status) {
#ifdef SAY_SOMETHING_SPEECH_TESTING
    test_wait_calls++;
    if (test_wait_error != 0) {
        errno = test_wait_error;
        test_wait_error = 0;
        return -1;
    }
    if (test_force_wait_running) return 0;
#endif
    return waitpid(pid, status, WNOHANG);
}

static int reap_nonblocking(SpeechChild *child) {
    if (child->reaped) return child->externally_reaped ? 2 : 1;
    int status = 0;
    pid_t result;
    do {
        result = wait_child(child->pid, &status);
    } while (result < 0 && errno == EINTR);
    if (result == child->pid) {
        child->wait_status = status;
        child->reaped = true;
        if (!close_input(child)) child->send_failed = true;
        return 1; /* Reaped by this adapter; wait_status is authoritative. */
    }
    if (result == 0) return 0;
    /* ECHILD means another component reaped this exact child. Its outcome is
     * unknowable, so delivery must fail; there is no remaining zombie to own.
     */
    if (result < 0 && errno == ECHILD) {
        child->reaped = true;
        child->externally_reaped = true;
        child->send_failed = true;
        (void)close_input(child);
        return 2; /* Gone, but its status is unknown and it must not be signaled. */
    }
    return -1;
}

static int signal_group_if_owned(SpeechChild *child, int signal_number) {
    int ownership = reap_nonblocking(child);
    if (ownership != 0) return ownership;
#ifdef SAY_SOMETHING_SPEECH_TESTING
    test_signal_calls++;
    if (test_signal_error != 0) {
        errno = test_signal_error;
        test_signal_error = 0;
        return -1;
    }
#endif
    if (kill(-child->pid, signal_number) == 0) return 0;
    if (errno == ESRCH) {
        int after = reap_nonblocking(child);
        return after == 0 ? -1 : after;
    }
    return -1;
}

static void sweep_orphans(void) {
    SpeechChild **cursor = &children;
    while (*cursor != NULL) {
        SpeechChild *child = *cursor;
        if (!child->orphaned) {
            cursor = &child->next;
            continue;
        }
        int reaped = reap_nonblocking(child);
        if (reaped == 1 || reaped == 2) {
            *cursor = child->next;
            free_child(child);
        } else {
            if (reaped == 0 && child->kill_pending) {
                int signal_result = signal_group_if_owned(child, SIGKILL);
                if (signal_result == 1 || signal_result == 2) {
                    *cursor = child->next;
                    free_child(child);
                    continue;
                }
                if (signal_result == 0) child->kill_pending = false;
            }
            cursor = &child->next;
        }
    }
}

static void retain_orphan(SpeechChild *child, bool kill_pending) {
    child->orphaned = true;
    child->kill_pending = kill_pending;
}

static bool filtered_secret(const char *entry) {
    static const char *const names[] = {"OPENROUTER_API_KEY", "ANTHROPIC_API_KEY"};
    const char *equals = strchr(entry, '=');
    if (equals == NULL) return false;
    size_t name_length = (size_t)(equals - entry);
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (strlen(names[i]) == name_length && memcmp(entry, names[i], name_length) == 0) return true;
    }
    return false;
}

static char **filtered_environment(void) {
    size_t count = 0;
    for (char **item = environ; item != NULL && *item != NULL; item++) {
        if (!filtered_secret(*item)) count++;
    }
    if (count == SIZE_MAX / sizeof(char *)) return NULL;
    char **copy = calloc(count + 1, sizeof(char *));
    if (copy == NULL) return NULL;
    size_t index = 0;
    for (char **item = environ; item != NULL && *item != NULL; item++) {
        if (filtered_secret(*item)) continue;
        size_t length = strlen(*item);
        copy[index] = malloc(length + 1);
        if (copy[index] == NULL) {
            for (size_t i = 0; i < index; i++) free(copy[i]);
            free(copy);
            return NULL;
        }
        memcpy(copy[index], *item, length + 1);
        index++;
    }
    return copy;
}

static void free_environment(char **environment) {
    if (environment == NULL) return;
    for (size_t i = 0; environment[i] != NULL; i++) free(environment[i]);
    free(environment);
}

static void build_say_argv(const char *argv0, char *argv[4]) {
    argv[0] = (char *)argv0;
    argv[1] = "-f";
    argv[2] = "-";
    argv[3] = NULL;
}

static int normalize_fd(int *fd) {
    if (*fd >= 3) {
        int flags = fcntl(*fd, F_GETFD);
        return flags >= 0 && fcntl(*fd, F_SETFD, flags | FD_CLOEXEC) == 0;
    }
    int moved = fcntl(*fd, F_DUPFD_CLOEXEC, 3);
    if (moved < 0) return 0;
    int old = *fd;
    *fd = moved;
    (void)close(old);
    return 1;
}

static uint64_t monotonic_ns(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
}

static void sleep_slice(void) {
    struct timespec delay = {0, SPEECH_REAP_SLICE_NS};
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR) {}
}

static ssize_t send_input(SpeechChild *child, const uint8_t *data, size_t amount) {
#ifdef SAY_SOMETHING_SPEECH_TESTING
    if (test_force_send_epipe_after_child_exit) {
        test_force_send_epipe_after_child_exit = 0;
        uint64_t now = monotonic_ns();
        uint64_t deadline = UINT64_MAX - now < 2000000000ull ? UINT64_MAX : now + 2000000000ull;
        for (;;) {
            siginfo_t info;
            memset(&info, 0, sizeof(info));
            if (waitid(P_PID, (id_t)child->pid, &info, WEXITED | WNOHANG | WNOWAIT) == 0 &&
                info.si_pid == child->pid) {
                errno = EPIPE;
                return -1;
            }
            now = monotonic_ns();
            if (now == 0 || now >= deadline) {
                errno = ETIMEDOUT;
                return -1;
            }
            sleep_slice();
        }
    }
#endif
    return send(child->input_fd, data, amount, 0);
}

static int wait_until(SpeechChild *child, uint64_t deadline) {
    for (;;) {
        int status = reap_nonblocking(child);
        if (status != 0) return status;
        uint64_t now = monotonic_ns();
        if (now == 0 || now >= deadline) return 0;
        sleep_slice();
    }
}

static int spawn_speech(const char *program, char *const argv[],
                        const uint8_t *text, size_t length,
                        uint64_t *out_token) {
    sweep_orphans();
    if (program == NULL || argv == NULL || text == NULL || out_token == NULL ||
        length == 0 || length > SPEECH_TEXT_MAX) return -1;

    SpeechChild *child = calloc(1, sizeof(*child));
    if (child == NULL) return -1;
    child->pid = -1;
    child->input_fd = -1;
    child->token = allocate_child_token();
    if (child->token == 0) {
        free_child(child);
        return -1;
    }
    child->length = length;
    child->text = malloc(length);
    if (child->text == NULL) {
        free_child(child);
        return -1;
    }
    memcpy(child->text, text, length);

    char **child_environment = NULL;
    int pair[2] = {-1, -1};
    child_environment = filtered_environment();
    if (child_environment == NULL) goto fail_before_spawn;
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0) goto fail_before_spawn;
    if (!normalize_fd(&pair[0]) || !normalize_fd(&pair[1])) goto fail_before_spawn;
    int flags = fcntl(pair[0], F_GETFL);
    if (flags < 0 || fcntl(pair[0], F_SETFL, flags | O_NONBLOCK) != 0) goto fail_before_spawn;
    int no_sigpipe = 1;
    int send_buffer = 4096;
    if (setsockopt(pair[0], SOL_SOCKET, SO_NOSIGPIPE, &no_sigpipe, sizeof(no_sigpipe)) != 0) {
        goto fail_before_spawn;
    }
    if (setsockopt(pair[0], SOL_SOCKET, SO_SNDBUF, &send_buffer, sizeof(send_buffer)) != 0) {
        goto fail_before_spawn;
    }

    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attrs;
    bool actions_ready = false;
    bool attrs_ready = false;
    if (posix_spawn_file_actions_init(&actions) != 0) goto fail_before_spawn;
    actions_ready = true;
    if (posix_spawnattr_init(&attrs) != 0) goto fail_spawn_setup;
    attrs_ready = true;
    if (posix_spawn_file_actions_adddup2(&actions, pair[1], STDIN_FILENO) != 0 ||
        posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0) != 0 ||
        posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0) != 0 ||
        posix_spawn_file_actions_addclose(&actions, pair[0]) != 0 ||
        posix_spawn_file_actions_addclose(&actions, pair[1]) != 0 ||
        posix_spawnattr_setpgroup(&attrs, 0) != 0 ||
        posix_spawnattr_setflags(&attrs, POSIX_SPAWN_SETPGROUP) != 0) {
        goto fail_spawn_setup;
    }

    int spawn_error = posix_spawn(&child->pid, program, &actions, &attrs, argv, child_environment);
    free_environment(child_environment);
    child_environment = NULL;
    posix_spawn_file_actions_destroy(&actions);
    actions_ready = false;
    posix_spawnattr_destroy(&attrs);
    attrs_ready = false;
    (void)close(pair[1]);
    pair[1] = -1;
    child->input_fd = pair[0];
    pair[0] = -1;
    if (spawn_error != 0) goto fail_before_spawn;

    child->complete = false;
    register_child(child);
    *out_token = child->token;
    if (length == 0) {
        child->complete = true;
        close_input(child);
    }
    return 0;

fail_spawn_setup:
    if (attrs_ready) posix_spawnattr_destroy(&attrs);
    if (actions_ready) posix_spawn_file_actions_destroy(&actions);
fail_before_spawn:
    free_environment(child_environment);
    if (pair[0] >= 0) (void)close(pair[0]);
    if (pair[1] >= 0) (void)close(pair[1]);
    free_child(child);
    return -1;
}

int32_t say_something_macsay_start(const uint8_t *text, size_t length, uint64_t *token) {
#if defined(__APPLE__)
    char *argv[4];
    build_say_argv("say", argv);
    return spawn_speech("/usr/bin/say", argv, text, length, token);
#else
    (void)text; (void)length; (void)token;
    return -1;
#endif
}

/* 0=running, 1=exited/reaped, -1=I/O or wait failure. One call sends at most
 * SPEECH_WRITE_MAX bytes and never waits for socket capacity or child exit.
 */
int32_t say_something_macsay_poll(uint64_t token) {
#if defined(__APPLE__)
    sweep_orphans();
    SpeechChild *child = find_child(token, false);
    if (child == NULL) return -1;
    int reaped = reap_nonblocking(child);
    if (reaped == 1 || reaped == 2) return 1;
    if (reaped < 0) return -1;
    if (child->send_failed) return -1;
    if (child->input_fd >= 0 && child->sent < child->length) {
        size_t remaining = child->length - child->sent;
        size_t amount = remaining < SPEECH_WRITE_MAX ? remaining : SPEECH_WRITE_MAX;
        ssize_t written = send_input(child, child->text + child->sent, amount);
        if (written > 0) {
            child->sent += (size_t)written;
            if (child->sent == child->length) {
                if (shutdown(child->input_fd, SHUT_WR) != 0) {
                    child->send_failed = true;
                    close_input(child);
                    return -1;
                }
                child->complete = true;
                if (!close_input(child)) {
                    child->send_failed = true;
                    return -1;
                }
            }
        } else if (written < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
            child->send_failed = true;
            close_input(child);
            reaped = reap_nonblocking(child);
            if (reaped == 1 || reaped == 2) return 1;
            return -1;
        }
    }
    reaped = reap_nonblocking(child);
    if (reaped == 1 || reaped == 2) return 1;
    return reaped < 0 ? -1 : 0;
#else
    (void)token;
    return -1;
#endif
}

/* 0=verified successful completion, 1=verified child exit but unsuccessful,
 * 2=the child could not be proven reaped (retained by the adapter).
 */
int32_t say_something_macsay_finish(uint64_t token) {
#if defined(__APPLE__)
    sweep_orphans();
    SpeechChild *child = find_child(token, false);
    if (child == NULL) return 2;
    int reaped = reap_nonblocking(child);
    if (reaped == 1) {
        int result = child->complete && !child->send_failed && WIFEXITED(child->wait_status) &&
                     WEXITSTATUS(child->wait_status) == 0 ? 0 : 1;
        retire_and_free(child);
        return result;
    }
    if (reaped == 2) {
        retire_and_free(child);
        return 1;
    }
    child->send_failed = true;
    if (reaped == 0) {
        int signal_result = signal_group_if_owned(child, SIGKILL);
        if (signal_result == 1 || signal_result == 2) {
            retire_and_free(child);
            return 1;
        }
        retain_orphan(child, signal_result < 0);
    } else {
        retain_orphan(child, true);
    }
    return 2;
#else
    (void)token;
    return 2;
#endif
}

/* Return 1 only when this adapter reaped its own child. ECHILD means another
 * reaper owns the status; retire that handle without signaling the group.
 */
int32_t say_something_macsay_cancel(uint64_t token, uint64_t timeout_ns) {
#if defined(__APPLE__)
    sweep_orphans();
    SpeechChild *child = find_child(token, false);
    if (child == NULL) return 0;
    if (!close_input(child)) child->send_failed = true;

    int status = reap_nonblocking(child);
    if (status == 1) {
        int cleanup_ok = child->cleanup_failed ? 0 : 1;
        retire_and_free(child);
        return cleanup_ok;
    }
    if (status == 2) {
        retire_and_free(child);
        return 0;
    }
    if (status < 0) {
        retain_orphan(child, true);
        return 0;
    }

    uint64_t now = monotonic_ns();
    if (now == 0) {
        retain_orphan(child, true);
        return 0;
    }
    uint64_t duration = timeout_ns;
    uint64_t deadline = UINT64_MAX - now < duration ? UINT64_MAX : now + duration;
    uint64_t grace = duration / 2;
    uint64_t term_deadline = UINT64_MAX - now < grace ? UINT64_MAX : now + grace;

    status = signal_group_if_owned(child, SIGTERM);
    if (status == 1) {
        return retire_cancelled(child, deadline);
    }
    if (status == 2) {
        retire_and_free(child);
        return 0;
    }
    if (status < 0) {
        retain_orphan(child, true);
        return 0;
    }

    status = wait_until(child, term_deadline);
    if (status == 1) {
        return retire_cancelled(child, deadline);
    }
    if (status == 2) {
        retire_and_free(child);
        return 0;
    }
    if (status < 0) {
        retain_orphan(child, true);
        return 0;
    }

    status = signal_group_if_owned(child, SIGKILL);
    if (status == 1) {
        return retire_cancelled(child, deadline);
    }
    if (status == 2) {
        retire_and_free(child);
        return 0;
    }
    if (status < 0) {
        retain_orphan(child, true);
        return 0;
    }

    status = wait_until(child, deadline);
    if (status == 1) {
        return retire_cancelled(child, deadline);
    }
    if (status == 2) {
        retire_and_free(child);
        return 0;
    }
    retain_orphan(child, false);
    return 0;
#else
    (void)token; (void)timeout_ns;
    return 0;
#endif
}

#ifdef SAY_SOMETHING_SPEECH_TESTING
int32_t say_something_macsay_test_start(const char *program, const uint8_t *text,
                                        size_t length, uint64_t *token) {
    char *argv[4];
    build_say_argv(program, argv);
    return spawn_speech(program, argv, text, length, token);
}

int32_t say_something_macsay_test_pid(uint64_t token) {
    SpeechChild *child = find_child(token, true);
    return child == NULL ? -1 : (int32_t)child->pid;
}

int32_t say_something_macsay_test_sent(uint64_t token) {
    SpeechChild *child = find_child(token, false);
    return child == NULL ? -1 : (int32_t)child->sent;
}

uint64_t say_something_macsay_test_signal_calls(void) { return test_signal_calls; }
uint64_t say_something_macsay_test_wait_calls(void) { return test_wait_calls; }

int32_t say_something_macsay_test_orphan_count(void) {
    int32_t count = 0;
    for (SpeechChild *child = children; child != NULL; child = child->next) {
        if (child->orphaned) count++;
    }
    return count;
}

void say_something_macsay_test_sweep(void) { sweep_orphans(); }
void say_something_macsay_test_fail_next_signal(int32_t error) { test_signal_error = error; }
void say_something_macsay_test_fail_next_wait(int32_t error) { test_wait_error = error; }
void say_something_macsay_test_force_wait_running(bool on) { test_force_wait_running = on ? 1 : 0; }
void say_something_macsay_test_force_send_epipe_after_child_exit(void) {
    test_force_send_epipe_after_child_exit = 1;
}
#endif
