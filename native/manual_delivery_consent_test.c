#define SAY_SOMETHING_CONSENT_TESTING
#include "manual_delivery_consent.c"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>

static void test_exact_phrase(void) {
    static const uint8_t approved[] = "SEND AND SPEAK";
    static const uint8_t lowercase[] = "send and speak";
    static const uint8_t suffix[] = "SEND AND SPEAK!";
    assert(say_something_consent_test_matches(approved, sizeof(approved) - 1));
    assert(!say_something_consent_test_matches(lowercase, sizeof(lowercase) - 1));
    assert(!say_something_consent_test_matches(suffix, sizeof(suffix) - 1));
    assert(!say_something_consent_test_matches(approved, sizeof(approved)));
}

static void test_piped_input_cannot_authorize(void) {
    int input_pipe[2];
    int output_pipe[2];
    assert(pipe(input_pipe) == 0);
    assert(pipe(output_pipe) == 0);
    pid_t child = fork();
    assert(child >= 0);
    if (child == 0) {
        close(input_pipe[1]);
        close(output_pipe[0]);
        assert(dup2(input_pipe[0], STDIN_FILENO) == STDIN_FILENO);
        assert(dup2(output_pipe[1], STDOUT_FILENO) == STDOUT_FILENO);
        close(input_pipe[0]);
        close(output_pipe[1]);
        static const uint8_t details[] = "synthetic provider/model, one receipt";
        _exit(say_something_confirm_manual_delivery(details, sizeof(details) - 1));
    }
    close(input_pipe[0]);
    close(output_pipe[1]);
    static const char answer[] = "SEND AND SPEAK\n";
    assert(write(input_pipe[1], answer, sizeof(answer) - 1) == (ssize_t)(sizeof(answer) - 1));
    close(input_pipe[1]);
    int status = 0;
    assert(waitpid(child, &status, 0) == child);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    uint8_t output[8];
    assert(read(output_pipe[0], output, sizeof(output)) == 0);
    close(output_pipe[0]);
}

int main(void) {
    test_exact_phrase();
    test_piped_input_cannot_authorize();
    puts("manual delivery consent boundary tests passed");
    return 0;
}
