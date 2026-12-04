#pragma once
#include "openosc/companion/wifi_power.hpp"
#include "esp_wifi.h"
#include "file_page.hpp"
#include "ota/web_page.hpp"
#include "scpi_trusted_hosts.hpp"
#include "signal_page.hpp"
#include "web_layout.hpp"

namespace openosc::companion::web {
inline constexpr char SettingsStart[] = R"html(
<div class="settings-layout">
<div class="settings-menu">
<button class="quiet menu-toggle" type="button" aria-expanded="false" aria-controls="settings-nav" hidden>Menu</button>
<nav class="settings-nav" id="settings-nav" aria-label="Settings sections">
<a href="#network">Wi-Fi</a><a href="#services">Services</a><a href="#files">Files</a><a href="#firmware">ESP32-C3 Update</a>
)html"
#if OPENOSC_PANEL_BUNDLE
R"html(<a href="/panel/">OpenOSC Panel</a>)html"
#endif
R"html(
</nav>
</div>
<main>
<section id="network" aria-labelledby="network-heading">
<h2 id="network-heading">Wi-Fi</h2>
<div class="panel">
<form class="row" method="post" action="/mode">
<h3>Mode</h3>
<div class="fields"><label>Connection mode <select name="mode">
)html";
inline constexpr char PowerStart[] = R"html(
</select></label></div>
<button>Apply mode</button>
</form>
<form class="row" method="post" action="/join">
<div><h3>Join a network</h3><p class="hint">Connects as a station.</p></div>
<div class="fields">
<label>Network name <input name="ssid" maxlength="32" autocomplete="off" autocapitalize="off" spellcheck="false" required></label>
<label>Wi-Fi password <input name="password" type="password" maxlength="63"></label>
</div>
<button>Connect</button>
</form>
<form class="row" method="post" action="/ap-password">
<div><h3>Access point</h3><p class="hint">Reconnect with the new password after saving.</p></div>
<div class="fields"><label>Access point password <input name="password" type="password" autocomplete="new-password" minlength="8" maxlength="63" required></label></div>
<button>Save password</button>
</form>
<form class="row" method="post" action="/tx-power">
<h3>Transmit power</h3>
<div class="fields"><label>Wi-Fi TX power limit <select name="power">
)html";
inline constexpr char PowerEnd[] = R"html(
</select></label></div>
<button>Apply TX power</button>
</form>
)html";
inline constexpr char SettingsRest[] = R"html(
</div>
</section>
<section id="services" aria-labelledby="services-heading">
<h2 id="services-heading">Services</h2>
<div class="panel">
<form class="row" method="post" action="/services">
<div><h3>Remote control</h3><p class="hint">Keep current leaves a setting unchanged.</p></div>
<div class="fields">
<label>Wi-Fi SCPI (TCP 5025 / WebSocket 5026)
<select name="tcp"><option value="255">Keep current</option><option value="0">Off</option><option value="1">On</option></select>
</label>
<label>Bluetooth LE SCPI
<select name="ble"><option value="255">Keep current</option><option value="0">Off</option><option value="1">On</option></select>
</label>
<label>Sleep after inactivity
<select name="idle"><option value="255">Keep current</option><option value="0">Never</option><option value="1">1 min</option><option value="5">5 min</option><option value="15">15 min</option><option value="30">30 min</option></select>
</label>
</div>
<button>Apply services</button>
</form>
<form class="row" method="post" action="/time" onsubmit="this.epoch.value=Math.floor(Date.now()/1000)">
<div><h3>Time</h3><p class="hint">Set the module clock from this browser.</p></div>
<input type="hidden" name="epoch">
<button>Sync time</button>
</form>
)html";
inline constexpr char DevelopmentStart[] = R"html(
<form class="row" method="post" action="/development">
<div><h3>Development Mode</h3><p class="hint">Keep Wi-Fi available while the instrument is powered, including during STM32 restarts.</p></div>
<div class="fields"><label>Development Mode <select name="mode">
)html";
inline constexpr char RelayForm[] = R"html(
<form class="row" method="post" action="/remote">
<div class="fields">
<label>Relay URL <input name="url" type="url" placeholder="wss://relay.example/device" maxlength="191" required></label>
<label>Module token <input name="token" type="password" autocomplete="new-password" minlength="32" maxlength="127" required></label>
</div>
<button name="enabled" value="1">Save and enable</button>
</form>
)html";
inline constexpr char DevelopmentEnd[] = R"html(
</select></label></div>
<button>Apply Development Mode</button>
</form>
)html";
inline constexpr char SwdStart[] = R"html(
<form class="row" method="post" action="/swd">
<div><h3>Wireless SWD</h3><p class="hint">Start the probe on TCP port 4441 when the instrument is in Recovery or the GPIO link is off. Use the instrument menu while the link is active.</p></div>
)html";
inline constexpr char SettingsEnd[] = R"html(
</div>
</section>
<section id="firmware" aria-labelledby="firmware-heading">
<h2 id="firmware-heading">ESP32-C3 Update</h2>
<p class="hint update-target">Update the ESP32-C3 Wireless Module here. To update the instrument, use OpenOSC Recovery on the instrument.</p>
)html";

inline esp_err_t option(httpd_req_t *req, unsigned value, bool selected, const char *label, const char *unit = "") {
    char text[84];
    const int size = std::snprintf(text, sizeof text, "<option value=\"%u\"%s>%s%s</option>",
                                  value, selected ? " selected" : "", label, unit);
    if (size < 0 || size >= int(sizeof text)) return ESP_FAIL;
    return httpd_resp_sendstr_chunk(req, text);
}

inline esp_err_t developmentMode(httpd_req_t *req, bool enabled) {
    if (httpd_resp_sendstr_chunk(req, DevelopmentStart) != ESP_OK ||
        option(req, 0, !enabled, "Off") != ESP_OK ||
        option(req, 1, enabled, "On") != ESP_OK) return ESP_FAIL;
    return httpd_resp_sendstr_chunk(req, DevelopmentEnd);
}

inline esp_err_t relayAccess(httpd_req_t *req, bool enabled, bool connected) {
    if (httpd_resp_sendstr_chunk(req, "<div class=\"row\"><h3>Internet access</h3><p class=\"hint\">") != ESP_OK ||
        httpd_resp_sendstr_chunk(req, connected ? "Relay connected." : enabled ? "Enabled, waiting for the relay in Station mode." : "Off.") != ESP_OK ||
        httpd_resp_sendstr_chunk(req, "</p></div>") != ESP_OK)
        return ESP_FAIL;
    if (httpd_resp_sendstr_chunk(req, RelayForm) != ESP_OK) return ESP_FAIL;
    return enabled ? httpd_resp_sendstr_chunk(req, "<form class=\"row\" method=\"post\" action=\"/remote\"><button name=\"enabled\" value=\"0\">Disable internet access</button></form>") : ESP_OK;
}

inline esp_err_t trustedScpiHosts(httpd_req_t *req, const char *hosts) {
    char field[176];
    const int size = std::snprintf(field, sizeof field,
        "<textarea name=\"hosts\" rows=\"3\" maxlength=\"%zu\" autocapitalize=\"off\" spellcheck=\"false\" placeholder=\"zt-703s\">",
        ScpiTrustedHosts::TextBytes - 1);
    // The stored text contains only validated DNS names and newlines.
    if (size < 0 || size >= int(sizeof field) ||
        httpd_resp_sendstr_chunk(req, R"html(<form class="row" method="post" action="/scpi-hosts">
<div><h3>SCPI WebSocket</h3><p class="hint">Enter one hostname per line. Clear the list to remove all custom entries.</p></div>
<label>Trusted hostnames )html") != ESP_OK ||
        httpd_resp_sendstr_chunk(req, field) != ESP_OK ||
        (*hosts && httpd_resp_sendstr_chunk(req, hosts) != ESP_OK)) return ESP_FAIL;
    return httpd_resp_sendstr_chunk(req, "</textarea></label><button>Save hostnames</button></form>");
}

inline esp_err_t settings(httpd_req_t *req, uint8_t power, const SignalSnapshot::Reading &signal, bool development,
                          bool developmentEnabled, bool swdReady, bool swdFailed, bool relayEnabled, bool relayConnected,
                          const char *scpiHosts) {
    wifi_mode_t mode = WIFI_MODE_NULL;
    esp_wifi_get_mode(&mode);
    if (begin(req) != ESP_OK || httpd_resp_sendstr_chunk(req, SettingsStart) != ESP_OK ||
        option(req, 2, mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA, "Access point") != ESP_OK ||
        option(req, 1, mode == WIFI_MODE_STA, "Station") != ESP_OK ||
        option(req, 0, mode == WIFI_MODE_NULL, "Off") != ESP_OK ||
        httpd_resp_sendstr_chunk(req, PowerStart) != ESP_OK) return ESP_FAIL;
    for (const auto &level : WifiPowerLevels) {
        if (option(req, level.quarters, level.quarters == power, level.dbm, " dBm") != ESP_OK) return ESP_FAIL;
    }
    if (httpd_resp_sendstr_chunk(req, PowerEnd) != ESP_OK || httpd_resp_sendstr_chunk(req, SignalRow) != ESP_OK ||
        httpd_resp_sendstr_chunk(req, SettingsRest) != ESP_OK ||
        trustedScpiHosts(req, scpiHosts) != ESP_OK ||
        relayAccess(req, relayEnabled, relayConnected) != ESP_OK ||
        (development && developmentMode(req, developmentEnabled) != ESP_OK)) return ESP_FAIL;
    if (developmentEnabled &&
        (httpd_resp_sendstr_chunk(req, SwdStart) != ESP_OK ||
         (swdFailed && httpd_resp_sendstr_chunk(req, "<p class=\"hint\">Wireless SWD did not start. Check target power and RDP0.</p>") != ESP_OK) ||
         httpd_resp_sendstr_chunk(req, swdReady ? "<button>Start Wireless SWD</button></form>" :
                                  "<button disabled>Start Wireless SWD</button></form>") != ESP_OK)) return ESP_FAIL;
    if (httpd_resp_sendstr_chunk(req, SettingsEnd) != ESP_OK || ota::updateControls(req, true) != ESP_OK ||
        httpd_resp_sendstr_chunk(req, "</section>") != ESP_OK ||
        httpd_resp_sendstr_chunk(req, FilesPage) != ESP_OK ||
        httpd_resp_sendstr_chunk(req, "</main></div>") != ESP_OK ||
        httpd_resp_sendstr_chunk(req, FilesScript) != ESP_OK || signalScript(req, signal) != ESP_OK ||
        httpd_resp_sendstr_chunk(req, NavigationScript) != ESP_OK) return ESP_FAIL;
    return end(req);
}
}
