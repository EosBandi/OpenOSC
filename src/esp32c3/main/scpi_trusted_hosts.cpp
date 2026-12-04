#include "scpi_trusted_hosts.hpp"
#include "esp_log.h"
#include "nvs.h"
#include <cstring>
#include <strings.h>

namespace openosc::companion {
namespace {
constexpr char Namespace[] = "osc_scpi", Key[] = "trusted_hosts";
constexpr char Scheme[] = "http://";
constexpr size_t HostBytes = 253, LabelBytes = 63;

bool blank(char c) { return c == ' ' || c == '\t' || c == '\r'; }
bool digit(char c) { return c >= '0' && c <= '9'; }
bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool hex(char c) { return digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }

bool sameHost(const char *a, const char *b, size_t size) {
    for (size_t i = 0; i < size; ++i)
        if (lower(a[i]) != lower(b[i])) return false;
    return true;
}

// Browsers read a host whose last label is a number (decimal or 0x hex) as an IPv4 address.
bool numericLabel(const char *label, size_t size) {
    size_t i = size >= 2 && label[0] == '0' && (label[1] == 'x' || label[1] == 'X') ? 2 : 0;
    const bool hexadecimal = i == 2;
    for (; i < size; ++i)
        if (!(hexadecimal ? hex(label[i]) : digit(label[i]))) return false;
    return true;
}

// An ASCII LDH hostname: labels of 1-63 letters, digits and inner hyphens, 253 bytes in all.
bool validHost(const char *host, size_t size) {
    if (!size || size > HostBytes) return false;
    size_t start = 0;
    for (size_t i = 0; i <= size; ++i) {
        if (i < size && host[i] != '.') {
            if (!letter(host[i]) && !digit(host[i]) && host[i] != '-') return false;
            continue;
        }
        const size_t label = i - start;
        if (!label || label > LabelBytes || host[start] == '-' || host[i - 1] == '-') return false;
        if (i == size && numericLabel(host + start, label)) return false;
        start = i + 1;
    }
    return true;
}

// Writes input to out as lowercase hostnames joined by '\n', dropping blank lines, surrounding
// blanks and repeated hosts. The result, with its NUL, must fit in capacity bytes; nothing is
// written past that. out may be input itself: each written line ends before the line it came
// from, so the copy never overtakes the input.
bool normalize(const char *input, char *out, size_t capacity) {
    size_t read = 0, written = 0;
    while (input[read]) {
        size_t begin = read, end = read;
        while (input[end] && input[end] != '\n') ++end;
        read = input[end] ? end + 1 : end;
        while (begin < end && blank(input[begin])) ++begin;
        while (end > begin && blank(input[end - 1])) --end;
        const size_t size = end - begin;
        if (!size) continue;
        if (!validHost(input + begin, size)) return false;
        bool repeated = false;
        for (size_t line = 0; line < written && !repeated;) {
            size_t next = line;
            while (next < written && out[next] != '\n') ++next;
            repeated = next - line == size && sameHost(out + line, input + begin, size);
            line = next + 1;
        }
        if (repeated) continue;
        if ((written ? written + 1 : 0) + size >= capacity) return false;
        if (written) out[written++] = '\n';
        for (size_t i = 0; i < size; ++i) out[written++] = lower(input[begin + i]);
    }
    out[written] = '\0';
    return true;
}
}

void ScpiTrustedHosts::load() {
    std::lock_guard<std::mutex> store(storeMutex_);
    *staged_ = '\0';
    nvs_handle_t nvs;
    auto result = nvs_open(Namespace, NVS_READONLY, &nvs);
    if (result == ESP_OK) {
        size_t size = sizeof staged_;
        result = nvs_get_str(nvs, Key, staged_, &size);
        nvs_close(nvs);
    }
    if (result != ESP_OK || !std::memchr(staged_, 0, sizeof staged_) || !normalize(staged_, staged_, sizeof staged_)) {
        if (result != ESP_ERR_NVS_NOT_FOUND)
            ESP_LOGW("scpi_hosts", "Ignoring saved trusted hosts: %s", esp_err_to_name(result));
        *staged_ = '\0';
    }
    publish(staged_);
}

ScpiTrustedHosts::SaveResult ScpiTrustedHosts::save(const char *text) {
    if (!text || strnlen(text, InputBytes + 1) > InputBytes) return SaveResult::Invalid;
    std::lock_guard<std::mutex> store(storeMutex_);
    if (!normalize(text, staged_, sizeof staged_)) return SaveResult::Invalid;
    nvs_handle_t nvs;
    if (nvs_open(Namespace, NVS_READWRITE, &nvs) != ESP_OK) return SaveResult::StorageFailure;
    const auto result = *staged_ ? nvs_set_str(nvs, Key, staged_) : nvs_erase_key(nvs, Key);
    const bool saved = (result == ESP_ERR_NVS_NOT_FOUND && !*staged_) || (result == ESP_OK && nvs_commit(nvs) == ESP_OK);
    nvs_close(nvs);
    if (!saved) return SaveResult::StorageFailure;
    publish(staged_);
    return SaveResult::Saved;
}

void ScpiTrustedHosts::text(char (&out)[TextBytes]) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::memcpy(out, text_, sizeof out);
}

bool ScpiTrustedHosts::allows(const char *origin) const {
    constexpr size_t SchemeBytes = sizeof Scheme - 1;
    if (!origin || strncasecmp(origin, Scheme, SchemeBytes)) return false;
    const char *host = origin + SchemeBytes;
    const size_t size = strnlen(host, HostBytes + 1);
    if (!size || size > HostBytes) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    for (const char *line = text_; *line;) {
        const char *end = std::strchr(line, '\n');
        const size_t length = end ? size_t(end - line) : std::strlen(line);
        if (length == size && sameHost(line, host, size)) return true;
        if (!end) break;
        line = end + 1;
    }
    return false;
}

void ScpiTrustedHosts::publish(const char *text) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::memcpy(text_, text, std::strlen(text) + 1);
}
}
