# Connecting to grom-server

The companion project is named **`grom-server`**. Deploy a compatible service before testing a board. This repository provides the device and optional integration client. The application uses one HTTPS origin for provisioning and a WebSocket on the same host and port for speech.

## Provisioning

1. On a compatible, authorized installation, connect to the temporary Wi-Fi network named on the display. Enter the displayed password. Open the setup address shown by the board. Enter the target Wi-Fi credentials and a full HTTPS URL ending in `/xiaozhi/ota/`. The OTA endpoint handles discovery. Firmware installation is separate.
2. The board joins Wi-Fi and synchronizes its clock before TLS. The certificate chain must validate against the ESP-IDF root bundle. Avoid redirects and keep the trailing slash. The board submits its `Device-Id`, `Client-Id` and `Activation-Version` headers with an English language hint.
3. For an unpaired device the server returns a six-digit activation code. Enter it in the server dashboard within five minutes. The board polls `/xiaozhi/ota/activate` every three seconds. Status 202 keeps the request pending. Status 200 prompts another discovery request.
4. The board stores the issued ticket in NVS and reuses it only for the same `wss://<host>/xiaozhi/v1/` endpoint. If power fails before the ticket is saved, the owner may need to remove the board in the dashboard and pair again. Audio initialization follows a successful discovery.

The implementation is in [network.c](../firmware/main/network.c) and [wire.c](../firmware/main/wire.c). Never log or share actual tickets or identifiers.

## Voice session

The device sends a version 1 WebSocket `hello` with mono Opus audio at 16 kHz, 60 ms frames, and flags for settings, skins, MCP, captions and status. It expects a version 1 server `hello` with 24 kHz mono Opus at 60 ms. See [the outbound messages](../firmware/main/wire.h) for the exact wire format.

- The device starts listening after the handshake. Microphone frames produced before that acknowledgement are discarded. Include an immediate first question in hardware tests.
- During playback `tts.start` and `tts.stop` bracket the audio. Interruption sends `abort` followed by a fresh listen request. End the connection on Wi-Fi loss or prolonged silence.
- A `caption` message carries a positive `turn_id`, a role and the complete revised text. Send each correction as a replacement. A newer turn clears both strings. Stale turns are ignored.
- Send `settings` with a skin and supported wake configuration. An invalid wake choice rejects both values. Inspect `settings_ack` before assuming either was applied. A connected board can report a local choice with `skin_changed`.

Example events for the same turn follow.

```json
{"type":"caption","turn_id":1,"role":"user","text":"Are you there?"}
```

```json
{"type":"caption","turn_id":1,"role":"assistant","text":"Yes, I am here."}
```

The [host protocol tests](../firmware/test/host/test_wire.c) run after ESP-IDF resolves cJSON. For the optional in-process gateway test with a separately installed server, see [firmware checks](FIRMWARE-STATUS.md#reproduce-the-checks).
