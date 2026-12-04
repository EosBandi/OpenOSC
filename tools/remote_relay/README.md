# OpenOSC remote relay

A self-hosted relay for OpenOSC instruments with the Wireless Module. The ESP32-C3 opens an outbound WSS connection to the relay, so the instrument's network needs no port forwarding or public address. People and AI clients use the relay's web page, its HTTP API or its optional MCP endpoint.

OpenOSC is in active development. The relay's WSS, browser and MCP interfaces were tested with a simulated module and on a ZT703S with an ESP32-C3 Wireless Module.

The relay offers a fixed set of typed operations. Each one sends fixed SCPI built from validated parameters. The relay has no raw SCPI command, TCP tunnel or WebSocket pass-through for clients. SWD, firmware updates, files, calibration and the signal generator are outside its interface.

## Requirements

- Node.js 22.2 or newer.
- A host with a public HTTPS name, for example a small VPS.
- TLS at the relay or at a reverse proxy such as Caddy or nginx.

## Quick start

```sh
cd tools/remote_relay
npm ci
node relay.mjs token        # Run once per device and once per user.
cp config.example.json /etc/openosc-relay/config.json
```

`node relay.mjs token` prints a random token and its SHA-256. Each device and each user needs its own token. Use a 32–127 character base64url token for the Wireless Module. Give each user token to one person or one AI client. The [Wireless Module setup](../../src/esp32c3/README.md#internet-access-through-a-relay) shows where to enter the device token and WSS URL.

In the configuration, each device and user takes either `tokenSha256`, the hash printed by `token`, or `tokenEnv`, the name of an environment variable that holds the token itself. The relay keeps only hashes in memory and never logs tokens.

```sh
export OPENOSC_TOKEN_BENCH_ZT703S=...   # Device token
export OPENOSC_TOKEN_OWNER=...          # User tokens
export OPENOSC_TOKEN_ASSISTANT=...
node relay.mjs serve /etc/openosc-relay/config.json
```

Open `https://relay.example.org/` on a phone or computer and sign in with a user token.

## Configuration

| Key | Default | Meaning |
|---|---|---|
| `host`, `port` | `127.0.0.1`, `8080` | Listening address. Keep the loopback address behind a reverse proxy. |
| `devicePath` | `/device` | WebSocket path for devices. It must match the path configured on the Wireless Module. |
| `trustProxy` | `false` | Use `X-Forwarded-For` and `X-Forwarded-Host` from the proxy for logs, throttling and origin checks. Enable it only behind your own proxy. |
| `mcp` | `false` | Serve the MCP endpoint at `/mcp`. |
| `allowedOrigins` | `[]` | Additional trusted `Origin` values for requests to `/api` and `/mcp`. Use the hosted web interface from the relay's own origin. |
| `tls` | none | `{ "cert": "...", "key": "..." }` to serve HTTPS directly without a proxy. |
| `devices[]` | | `id`, optional `name`, and `tokenSha256` or `tokenEnv`. |
| `users[]` | | `id`, `tokenSha256` or `tokenEnv`, and `devices`: a map from device ID to permissions. |
| `timeouts` | see `lib/config.mjs` | Protocol and operation timeouts in milliseconds. |

Permissions are `read` and `control`. `control` includes `read`.

Environment variables override the file: `OPENOSC_RELAY_CONFIG` (configuration path), `OPENOSC_RELAY_HOST`, `OPENOSC_RELAY_PORT`, `OPENOSC_RELAY_MCP=1`, `OPENOSC_RELAY_TRUST_PROXY=1`, `OPENOSC_RELAY_TLS_CERT` and `OPENOSC_RELAY_TLS_KEY`.

## Deployment

### systemd

```ini
# /etc/systemd/system/openosc-relay.service
[Unit]
Description=OpenOSC remote relay
After=network-online.target

[Service]
ExecStart=/usr/bin/node /opt/openosc-relay/relay.mjs serve /etc/openosc-relay/config.json
EnvironmentFile=/etc/openosc-relay/secrets.env
User=openosc-relay
Restart=on-failure
NoNewPrivileges=true
ProtectSystem=strict
ProtectHome=true
PrivateTmp=true

[Install]
WantedBy=multi-user.target
```

Keep `secrets.env` readable only by root (`chmod 600`).

### Caddy

```caddyfile
relay.example.org {
    reverse_proxy 127.0.0.1:8080
}
```

Caddy obtains the certificate and forwards WebSocket upgrades without extra settings.

### nginx

```nginx
server {
    listen 443 ssl;
    server_name relay.example.org;
    ssl_certificate     /etc/letsencrypt/live/relay.example.org/fullchain.pem;
    ssl_certificate_key /etc/letsencrypt/live/relay.example.org/privkey.pem;
    add_header Strict-Transport-Security "max-age=31536000" always;

    location /device {
        proxy_pass http://127.0.0.1:8080;
        proxy_http_version 1.1;
        proxy_set_header Upgrade $http_upgrade;
        proxy_set_header Connection "upgrade";
        proxy_set_header Host $host;
        proxy_set_header X-Forwarded-For $remote_addr;
        proxy_read_timeout 300s;
        proxy_send_timeout 300s;
    }
    location / {
        proxy_pass http://127.0.0.1:8080;
        proxy_set_header Host $host;
        proxy_set_header X-Forwarded-For $remote_addr;
        proxy_read_timeout 240s;
    }
}
```

The proxy's read timeout must exceed the relay's 30-second ping interval. Keep the `Authorization` header out of access logs.

The Wireless Module verifies the server certificate and its host name. Use a certificate from a CA in the module's trust bundle. The module needs a synchronized clock to check the certificate.

## HTTP API

Send `Authorization: Bearer <user token>` with every request.

- `GET /api/devices` lists the devices this token may use, their permissions and whether each is connected.
- `POST /api/devices/<id>/operations/<name>` with a JSON body of parameters runs one operation. JSON results come back as `{"result": ...}`. `screenshot` returns `image/png`.

Errors come back as `{"error": {"code", "message"}}`. For example, `409 device_busy` means another wireless client holds the instrument, `409 session_refused` means the instrument refused the session (a USB virtual COM port in use, for example), `422 instrument_error` carries the instrument's SCPI error, and `504 operation_timeout` means the reply did not arrive in time.

## Operations

| Name | Permission | Parameters | SCPI |
|---|---|---|---|
| `identify` | read | | `*IDN?`, `SYST:MODE?` |
| `scope_status` | read | | `ACQ:STAT?`, `ACQ:SETT?` |
| `measurements` | read | `channel` 1–2, `basis` `screen` or `record` | `WAV:SOUR`, `WAV:SNAP`, `WAV:MEAS?` |
| `dmm_reading` | read | | `DMM:FUNC?`, `DMM:READ?` |
| `waveform` | read | `buckets` 100–1024 | `WAV:VIEW?` |
| `waveform_frame` | read | `points` 100–20000, `mode` `stride` or `peak`, `timeout_s` 2–260 | `WAV:POIN:MODE`, `WAV:POIN`, `WAV:FRAM?` |
| `screenshot` | read | | `DISP:DATA?` |
| `acquisition` | control | `action`: `run`, `stop`, `single`, `force_trigger`, `autoscale` | `RUN`, `STOP`, `SING`, `TFOR`, `AUT` |
| `set_timebase` | control | `seconds_per_div` | `TIM:SCAL` |
| `set_channel` | control | `channel`, `display`, `coupling`, `volts_per_div`, `offset_V` | `CHANn:DISP`, `COUP`, `SCAL`, `OFFS` |
| `set_trigger` | control | `source`, `slope`, `level_V`, `sweep` | `TRIG:EDGE:SOUR`, `SLOP`, `LEV`, `TRIG:SWE` |
| `set_mode` | control | `mode`: `scope` or `dmm` | `SYST:MODE` |

Each write is followed by `SYST:ERR?`, and a non-zero error ends the operation with `422`. Waveform values are in volts, computed from the preamble. `dmm_reading` and the scope operations need the matching instrument mode or parallel mode.

## MCP

Set `"mcp": true` to serve MCP Streamable HTTP at `https://relay.example.org/mcp`. The endpoint answers each POST with one JSON response. Clients authenticate with a user token in the `Authorization` header. The tools are the operations above plus `list_devices`. Each tool takes a `device` argument, and the tool list shows only what the token may use. For example, with Claude Code:

```sh
claude mcp add --transport http openosc https://relay.example.org/mcp \
  --header "Authorization: Bearer <user token>"
```

Clients that support only OAuth for remote MCP servers need an OAuth-capable gateway in front of `/mcp`.

## Wire protocol `openosc.scpi.v1`

This section is for firmware developers.

1. The device opens `wss://<host><devicePath>` with the subprotocol `openosc.scpi.v1` and `Authorization: Bearer <device token>`. Query strings are refused. Credentials never go in the URL.
2. The device's first message is the text `hello`. It may carry details after one space as a JSON object of short strings and numbers, such as `hello {"model":"ZT703S","fw":"0.23.3"}`. Without `hello` within 10 s the relay closes the connection.
3. While idle, the relay may send the text `open`. The device answers `ready` after the instrument confirms the session, `busy` if another wireless client holds the bridge, or `closed` if the instrument refuses the session.
4. While ready, both sides exchange binary messages of at most 1024 bytes that carry the SCPI byte stream. Send each message in a single WebSocket frame. SCPI commands and replies may span messages. Only one operation runs at a time.
5. The relay ends the session with the text `close`, and the device answers `closed`. The device sends `closed` on its own when the instrument ends the session or the session is lost.
6. A protocol error, an oversized message or a reply timeout makes the relay close the whole connection. The relay discards queued operations associated with that connection. A command interrupted while running may already have taken effect.
7. Both sides answer WebSocket pings. The relay pings every 30 s and closes a connection that sends nothing for 90 s.

A new connection with the same device token replaces the previous one.
