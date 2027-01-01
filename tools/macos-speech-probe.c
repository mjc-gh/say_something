/* Manual, synthetic test of the native speech boundary; not a worker bypass. */
#define _DARWIN_C_SOURCE 1
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

int32_t say_something_macsay_start(const uint8_t *text, size_t length, uint64_t *token);
int32_t say_something_macsay_poll(uint64_t token);
int32_t say_something_macsay_finish(uint64_t token);
int32_t say_something_macsay_cancel(uint64_t token, uint64_t timeout_ns);

static volatile sig_atomic_t interrupted;

static void request_stop(int signal_number) {
    (void)signal_number;
    interrupted = 1;
}

static uint64_t monotonic_ns(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
}

int main(int argc, char **argv) {
    if (argc != 2 || (strcmp(argv[1], "complete") != 0 && strcmp(argv[1], "cancel") != 0)) {
        fprintf(stderr, "usage: macos-speech-probe complete|cancel\n");
        return 2;
    }
    int cancelling = strcmp(argv[1], "cancel") == 0;
    const char *text = cancelling
        ? "This is a deliberately long synthetic speech test. "
          "The application will request cancellation while I am still speaking. "
          "Please listen for whether the voice stops before the terminal reports that cancellation has returned. "
          "These additional words keep the message long enough for a meaningful cancellation test. "
          "This is only a local speech probe and it does not inspect or change any queued updates."
        : "This is a short local speech completion test.";

    struct sigaction action = {0};
    action.sa_handler = request_stop;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) != 0 || sigaction(SIGTERM, &action, NULL) != 0) {
        fputs("could not install probe signal handlers\n", stderr);
        return 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    uint64_t token = 0;
    uint64_t started = monotonic_ns();
    if (started == 0 || say_something_macsay_start((const uint8_t *)text, strlen(text), &token) != 0) {
        fputs("could not start the local speech process\n", stderr);
        return 1;
    }
    puts(cancelling ? "Speaking; cancellation requested after four seconds." : "Speaking; waiting for the child to finish.");

    for (;;) {
        uint64_t now = monotonic_ns();
        if (interrupted || now == 0 || now < started || now - started >= 30000000000ull ||
            (cancelling && now - started >= 4000000000ull)) {
            puts("Requesting cancellation and reaping the child.");
            uint64_t before = monotonic_ns();
            int result = say_something_macsay_cancel(token, 2000000000ull);
            uint64_t after = monotonic_ns();
            if (before != 0 && after >= before) {
                printf("Cancellation returned after %llu ms; child reaped: %s.\n",
                       (unsigned long long)((after - before) / 1000000ull), result == 1 ? "yes" : "no");
            } else {
                printf("Cancellation returned; child reaped: %s.\n", result == 1 ? "yes" : "no");
            }
            return cancelling && !interrupted && result == 1 && now != 0 ? 0 : 1;
        }
        int state = say_something_macsay_poll(token);
        if (state < 0) {
            fputs("speech polling failed; requesting cancellation\n", stderr);
            (void)say_something_macsay_cancel(token, 2000000000ull);
            return 1;
        }
        if (state == 1) {
            int result = say_something_macsay_finish(token);
            printf("Child exited; process status: %s.\n", result == 0 ? "success" : "failure or unknown");
            if (cancelling) puts("The child exited before cancellation; repeat this test if needed.");
            return !cancelling && result == 0 ? 0 : 1;
        }
        struct timespec delay = {0, 100000000L};
        (void)nanosleep(&delay, NULL);
    }
}
