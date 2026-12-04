#pragma once
#include <cstddef>
#include <mutex>

namespace openosc::companion {
// DNS hostnames the owner trusts as WebSocket SCPI origins, one per line, kept in NVS.
// The web administration task saves the list while httpd tasks read it.
class ScpiTrustedHosts {
public:
    static constexpr size_t TextBytes = 1024; // Normalized list including the terminating NUL.
    // Raw save() input without its NUL: a browser sends every line break as CRLF, so a
    // textarea that fits the normalized list may submit up to twice its characters.
    static constexpr size_t InputBytes = 2 * (TextBytes - 1);
    enum class SaveResult { Saved, Invalid, StorageFailure };

    // Reads the saved list; a missing, unreadable or invalid list leaves no trusted hosts.
    void load();
    // Validates the whole list (at most InputBytes, at most TextBytes once normalized), stores
    // it in NVS and only then makes it current. An empty list clears the saved hosts.
    SaveResult save(const char *text);
    // The current list in its normalized form: lowercase hostnames separated by '\n'.
    void text(char (&out)[TextBytes]) const;
    // True when origin is exactly http://<trusted hostname> on the default HTTP port.
    bool allows(const char *origin) const;

private:
    void publish(const char *text);

    std::mutex storeMutex_; // Serializes load and save, which share staged_.
    mutable std::mutex mutex_; // Guards text_ for readers on other tasks.
    char staged_[TextBytes]{};
    char text_[TextBytes]{};
};
}
