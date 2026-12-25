# Setup and configuration

How the receiver gets its Wi-Fi and MQTT settings, and the interfaces a client app uses. The
rules and JSON formats are in [`lib/mailbox_config`](../lib/mailbox_config), the hardware side
in [`setup_mode.cpp`](../src/receiver/setup_mode.cpp),
[`rest_api.cpp`](../src/receiver/rest_api.cpp) and
[`network.cpp`](../src/receiver/network.cpp).

## Two modes

| Mode | When | What runs |
|---|---|---|
| Setup | no settings stored, or PRG held for 5 s | Bluetooth LE, LoRa |
| Normal | otherwise | Wi-Fi, MQTT, REST API, LoRa |

The receiver changes modes by restarting, so Bluetooth and the REST API never compete for
memory. The mail state is kept over that restart, and LoRa works in both modes. The mail flag and
the opening counter are also stored in flash, so they survive a reset or a power cut.

Losing Wi-Fi never opens setup mode: otherwise a router outage would let anyone in Bluetooth
range try to reconfigure the device. If settings are already stored, setup mode ends after
10 minutes without requests, or after a short press of PRG, and changes nothing.

## Setup over Bluetooth LE

The transport is Espressif's
[Unified Provisioning](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/provisioning/provisioning.html)
with Security 1. Its libraries for Android and iOS handle the connection, the encryption, the
Wi-Fi scan and sending the Wi-Fi credentials.

- BLE name: `MAILBOX_XXXX`, the last four hex digits of the MAC address.
- Proof of possession: the 6-digit code on the display, new on every start of setup mode.

```mermaid
sequenceDiagram
    participant A as App
    participant R as Receiver
    A->>R: connect, 6-digit code
    A->>R: scan for Wi-Fi networks
    R->>A: list of networks
    A->>R: mailbox-config (MQTT settings)
    A->>R: Wi-Fi credentials
    Note over R: connects to Wi-Fi,<br/>then tries the broker
    loop until both have a result
        A->>R: mailbox-status
        R->>A: Wi-Fi and MQTT status, API token
    end
    A->>R: mailbox-finish
    Note over R: saves and restarts after 2 s
```

The receiver adds three endpoints. Requests and responses are JSON, up to 512 bytes.

### `mailbox-config`

```json
{"version": 1, "mqtt": {"host": "192.168.1.10", "port": 1883, "user": "mailbox", "password": "example"}}
```

Returns the public configuration (see `GET /api/v1/config`) or an error. A `wifi` section is
refused here, because Wi-Fi credentials have their own endpoint in Espressif's protocol.

### `mailbox-status`

The request body is ignored.

```json
{
  "version": 1,
  "wifi": {"status": "connected", "ip": "192.168.1.50"},
  "mqtt": {"status": "failed", "code": 5},
  "api": {"name": "mailbox-3f2a", "token": "<32 hex digits>"}
}
```

- `wifi.status`: `not_configured`, `stored`, `connecting`, `connected`, `wrong_password`,
  `not_found`. `ip` is present only when connected.
- `mqtt.status`: `not_configured`, `not_tested`, `testing`, `connected`, `failed`. `code` is
  present only after a failure and is a PubSubClient state code: -4 = timeout, -2 = unreachable,
  4 or 5 = login rejected.
- `api.token` is the secret of the REST API. It stays the same until the settings are erased.

After a Wi-Fi failure the receiver accepts new credentials and scans again after about 6 s, or a
few seconds later if it is still finishing the previous attempt. If it refuses, wait and retry.

### `mailbox-finish`

Returns `{"ok": true}`, or an error when Wi-Fi or MQTT settings are missing or the last Wi-Fi
attempt failed. A broker that does not respond is not an obstacle. If the app disappears after
sending everything, the receiver saves the settings by itself after 60 s without requests.

## REST API

HTTP on port 80, on the local network, in normal mode. The receiver announces itself over mDNS
as `mailbox-xxxx.local`, service `_mailbox._tcp`, with TXT records `api=v1` and `id=xxxx`. Every
request needs the token:

```bash
curl -H "Authorization: Bearer $TOKEN" http://mailbox-3f2a.local/api/v1/status
```

### `GET /api/v1/status`

```json
{
  "mail": true, "count": 18,
  "lora": {"rssi": -113, "snr": 1.3},
  "battery": {"mv": 4160, "percent": 96},
  "wifi": {"rssi": -60, "change": "none"},
  "mqtt": {"connected": true, "code": 0}
}
```

`lora` and `battery` are absent until the sender has reported them.

### `GET /api/v1/config`

```json
{
  "version": 1,
  "wifi": {"ssid": "home", "password_set": true},
  "mqtt": {"host": "192.168.1.10", "port": 1883, "user": "mailbox", "password_set": true}
}
```

Passwords can be written but never read back.

### `PATCH /api/v1/config`

```json
{"version": 1, "mqtt": {"password": "new-example"}}
```

Fields that are absent keep their value. When a password is stored, changing the SSID, or the
MQTT host, port or user, requires the matching password in the same request. Otherwise a holder
of the token could point the receiver at their own broker and collect the stored password.

- `200`: applied; MQTT reconnects at once.
- `202`: the Wi-Fi settings changed. The receiver tries the new network and saves it only after
  connecting; after 30 s without a connection it returns to the old one. Follow `wifi.change`
  in the status: `pending`, then `ok` or `reverted`. MQTT settings from the same request are
  saved right away.
- `409`: another Wi-Fi change is in progress (field `wifi`), or Wi-Fi settings were sent during a
  firmware update (field `update`).

### `GET /api/v1/update`

```json
{
  "version": 1, "installed": "1.1.0",
  "state": "downloading", "target": "1.2.0", "automatic": false, "percent": 42,
  "last_result": {"id": 3, "target": "1.2.0", "result": "failed", "error": "download_failed", "automatic": false}
}
```

- `installed` is empty in a build made by hand, without a release number.
- `state`: `idle`, `checking` (the signed manifest), `downloading`, `verifying`, `waiting_restart`,
  `confirming` (the new version runs on trial). `target` and `automatic` are absent when idle,
  `percent` is present only when downloading.
- `last_result` is absent before the first result and survives a restart. A new result has a
  different `id`. `result` is `installed`, or `failed` with an `error`: `server_unreachable`, `manifest_invalid`, `signature_invalid`,
  `target_changed` (the server now has another version), `download_failed`, `checksum_mismatch`,
  `flash_failed`, `image_invalid`, `interrupted` (reset or power cut before
  the new version was started), `rolled_back` (it did not work, the previous one is running again).

An answer can take a few seconds during a download, and there is none during the restart.

### `POST /api/v1/update`

```json
{"version": 1, "target": "1.2.0"}
```

Orders an update to the version that the user has confirmed. The receiver finds the file itself, on
the server built into its firmware, and checks the signature.

1. The file is downloaded into the app slot that is not in use and checked. LoRa, MQTT and this API
   keep working.
2. The receiver restarts into the new version, at the earliest 20 s after the last `MAILBOX_OPEN`,
   so that a message the sender may still repeat is neither lost nor counted twice. The mail state is
   kept.
3. The new version is on trial. It is confirmed when it has read the settings, started the radio, run
   for 60 s and connected to Wi-Fi.
4. Any restart before that returns to the previous version: a crash, a hanging program, a power cut,
   or the receiver's own decision after 10 minutes without Wi-Fi. Holding PRG for setup or for erasing
   the settings confirms the version instead.

- `202`: accepted, the body is that of `GET`.
- `400`: `target` is missing, malformed or not above `installed`. `not_allowed` in a build without a
  release number.
- `409`: an update (field `update`) or a Wi-Fi change (field `wifi`) is in progress.

## Errors

```json
{"error": {"code": "required", "field": "mqtt.password"}}
```

Codes: `invalid_json`, `unsupported_version`, `invalid_type`, `invalid_value`, `required`,
`not_allowed`, `not_connected`, `busy` (409), `unauthorized` (401), `not_found` (404),
`save_failed` (500). Other REST errors use status 400.

## Limits

| Field | Allowed |
|---|---|
| Wi-Fi SSID | 1–32 bytes |
| Wi-Fi password | empty, 8–63 characters, or 64 hex digits |
| MQTT host | IPv4 address or host name (also `*.local`), up to 100 characters |
| MQTT user, password | up to 64 bytes each; a password needs a user |

## Security notes

- The settings are stored unencrypted in flash: someone who takes the board can read them.
- The REST API uses plain HTTP, so anyone able to capture traffic on the home network can read
  the token and the passwords sent in a `PATCH`. The same is true of MQTT on port 1883.
- Security 1 with a 6-digit code protects against passive listening and casual attempts. An
  active attacker within Bluetooth range during setup could still intercept the exchange and
  guess the code offline; Security 2 (SRP6a) would close that gap.
