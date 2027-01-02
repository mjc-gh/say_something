#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

static int write_all(int fd, const uint8_t *data, size_t length) {
    size_t written = 0;
    while (written < length) {
        ssize_t amount = write(fd, data + written, length - written);
        if (amount > 0) {
            written += (size_t)amount;
        } else if (amount < 0 && errno == EINTR) {
            continue;
        } else {
            return 0;
        }
    }
    return 1;
}

static int exact_confirmation(const uint8_t *line, size_t length) {
    static const char expected[] = "SEND AND SPEAK";
    if (length > 0 && line[length - 1] == '\r') length--;
    return length == sizeof(expected) - 1 && memcmp(line, expected, length) == 0;
}

int say_something_confirm_manual_delivery(const uint8_t *details, size_t details_length) {
    static const uint8_t prefix[] = "say_something: ";
    static const uint8_t prompt[] = "\nType exactly SEND AND SPEAK to continue: ";
    uint8_t line[64];
    size_t length = 0;
    int too_long = 0;
    int saw_newline = 0;

    if (details == NULL || details_length == 0 || details_length > 1024) return 0;
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) return 0;
    if (!write_all(STDOUT_FILENO, prefix, sizeof(prefix) - 1) ||
        !write_all(STDOUT_FILENO, details, details_length) ||
        !write_all(STDOUT_FILENO, prompt, sizeof(prompt) - 1)) return 0;

    /* Consume the full canonical input line, even when it is too long, so
       leftover bytes cannot become commands in the invoking shell. */
    while (!saw_newline) {
        uint8_t byte;
        ssize_t amount = read(STDIN_FILENO, &byte, 1);
        if (amount == 1) {
            if (byte == '\n') {
                saw_newline = 1;
            } else if (length < sizeof(line)) {
                line[length++] = byte;
            } else {
                too_long = 1;
            }
        } else if (amount < 0 && errno == EINTR) {
            continue;
        } else {
            return 0;
        }
    }
    return !too_long && exact_confirmation(line, length) ? 1 : 0;
}

#ifdef SAY_SOMETHING_CONSENT_TESTING
int say_something_consent_test_matches(const uint8_t *line, size_t length) {
    return exact_confirmation(line, length);
}
#endif
