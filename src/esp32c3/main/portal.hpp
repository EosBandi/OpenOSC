#pragma once
#include "network.hpp"
#include "file_mailbox.hpp"
#include "remote_scpi.hpp"
#include "signal_snapshot.hpp"
#include "esp_http_server.h"

namespace openosc::companion {
class Portal {
public:
    Portal(Network &network, FileMailbox &files, RemoteScpi &remote, const SignalSnapshot &signal,
           ScpiTrustedHosts &trustedScpiHosts)
        : network_(network), files_(files), remote_(remote), signal_(signal), trustedScpiHosts_(trustedScpiHosts) {}
    void poll(bool up, bool swdReady);
    void stop();
    bool updating() const { return updating_.load(); }
    bool hasClients() const { return clients_.load() != 0; }
    void swdResult(bool started) { swdFailed_.store(!started); }
private:
    static esp_err_t connect(httpd_handle_t server, int);
    static void disconnect(httpd_handle_t server, int socket);
    static esp_err_t request(httpd_req_t *request);
    static esp_err_t redirect(httpd_req_t *request, httpd_err_code_t);
    esp_err_t serve(httpd_req_t *request);
    esp_err_t settingsPage(httpd_req_t *request);
    esp_err_t remoteSettings(httpd_req_t *request);
    esp_err_t scpiHostSettings(httpd_req_t *request);
    esp_err_t update(httpd_req_t *request, bool recovery);
    Network &network_;
    FileMailbox &files_;
    RemoteScpi &remote_;
    const SignalSnapshot &signal_;
    ScpiTrustedHosts &trustedScpiHosts_;
    httpd_handle_t server_ = nullptr;
    std::atomic<bool> updating_{false};
    std::atomic<bool> swdReady_{false}, swdFailed_{false};
    std::atomic<unsigned> clients_{0};
};
}
