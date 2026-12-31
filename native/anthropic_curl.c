#include <curl/curl.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define ANTHROPIC_URL "https://api.anthropic.com/v1/messages"
#define ANTHROPIC_VERSION "2023-06-01"
#define MAX_REQUEST_BYTES 262144u
#define MAX_RESPONSE_BYTES 65536u
#define CONNECT_TIMEOUT_MS 10000L
#define TOTAL_TIMEOUT_MS 30000L

typedef struct {
    uint8_t *data;
    size_t capacity;
    size_t length;
    int oversized;
} response_sink;

static size_t write_response(char *ptr, size_t size, size_t count, void *userdata) {
    response_sink *sink = (response_sink *)userdata;
    if (size != 0 && count > SIZE_MAX / size) {
        sink->oversized = 1;
        return 0;
    }
    size_t bytes = size * count;
    if (bytes > sink->capacity - sink->length) {
        sink->oversized = 1;
        return 0;
    }
    memcpy(sink->data + sink->length, ptr, bytes);
    sink->length += bytes;
    return bytes;
}

/* Uses only the fixed Messages endpoint; no redirect, trace, or error text escapes. */
int32_t say_something_anthropic_post(
    const uint8_t *api_key, size_t api_key_len,
    const uint8_t *request, size_t request_len,
    uint8_t *response, size_t response_capacity,
    uint64_t *response_len, uint64_t *http_status) {
    if (api_key == NULL || request == NULL || response == NULL ||
        response_len == NULL || http_status == NULL || api_key_len == 0 ||
        api_key_len > 4096u || request_len == 0 ||
        request_len > MAX_REQUEST_BYTES || response_capacity == 0 ||
        response_capacity > MAX_RESPONSE_BYTES ||
        memchr(api_key, '\r', api_key_len) != NULL ||
        memchr(api_key, '\n', api_key_len) != NULL ||
        memchr(api_key, '\0', api_key_len) != NULL) {
        return 4;
    }
    for (size_t i = 0; i < api_key_len; i++) {
        if (api_key[i] < 0x21 || api_key[i] > 0x7e) return 4;
    }

    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return 4;
    *response_len = 0;
    *http_status = 0;
    CURL *curl = curl_easy_init();
    if (curl == NULL) return 4;

    static const char key_prefix[] = "x-api-key: ";
    static const char version_header[] = "anthropic-version: " ANTHROPIC_VERSION;
    static const char content_type[] = "Content-Type: application/json";
    static const char accept[] = "Accept: application/json";
    size_t key_len = sizeof(key_prefix) - 1 + api_key_len;
    char *key_header = (char *)malloc(key_len + 1);
    if (key_header == NULL) {
        curl_easy_cleanup(curl);
        return 4;
    }
    memcpy(key_header, key_prefix, sizeof(key_prefix) - 1);
    memcpy(key_header + sizeof(key_prefix) - 1, api_key, api_key_len);
    key_header[key_len] = '\0';

    struct curl_slist *headers = NULL;
    struct curl_slist *next = curl_slist_append(headers, key_header);
    if (next == NULL) {
        free(key_header);
        curl_easy_cleanup(curl);
        return 4;
    }
    headers = next;
    next = curl_slist_append(headers, version_header);
    if (next == NULL) {
        free(key_header);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return 4;
    }
    headers = next;
    next = curl_slist_append(headers, content_type);
    if (next == NULL) {
        free(key_header);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return 4;
    }
    headers = next;
    next = curl_slist_append(headers, accept);
    free(key_header);
    if (next == NULL) {
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        return 4;
    }
    headers = next;

    response_sink sink = { response, response_capacity, 0, 0 };
#define SETOPT(option, value) \
    do { \
        if (curl_easy_setopt(curl, option, value) != CURLE_OK) { \
            curl_slist_free_all(headers); \
            curl_easy_cleanup(curl); \
            return 4; \
        } \
    } while (0)
    SETOPT(CURLOPT_URL, ANTHROPIC_URL);
    SETOPT(CURLOPT_PROTOCOLS_STR, "https");
    SETOPT(CURLOPT_FOLLOWLOCATION, 0L);
    SETOPT(CURLOPT_MAXREDIRS, 0L);
    SETOPT(CURLOPT_SSL_VERIFYPEER, 1L);
    SETOPT(CURLOPT_SSL_VERIFYHOST, 2L);
    SETOPT(CURLOPT_CONNECTTIMEOUT_MS, CONNECT_TIMEOUT_MS);
    SETOPT(CURLOPT_TIMEOUT_MS, TOTAL_TIMEOUT_MS);
    SETOPT(CURLOPT_NOSIGNAL, 1L);
    SETOPT(CURLOPT_ACCEPT_ENCODING, "identity");
    SETOPT(CURLOPT_HTTPHEADER, headers);
    SETOPT(CURLOPT_POST, 1L);
    SETOPT(CURLOPT_POSTFIELDS, (const char *)request);
    SETOPT(CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)request_len);
    SETOPT(CURLOPT_WRITEFUNCTION, write_response);
    SETOPT(CURLOPT_WRITEDATA, &sink);
#undef SETOPT
    /* Deliberately do not enable CURLOPT_VERBOSE or debug callbacks. */
    CURLcode result = curl_easy_perform(curl);
    long status = 0;
    if (result == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    *response_len = (uint64_t)sink.length;
    *http_status = (uint64_t)status;
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (sink.oversized) return 3;
    if (result == CURLE_OPERATION_TIMEDOUT) return 1;
    if (result != CURLE_OK) return 2;
    return 0;
}
