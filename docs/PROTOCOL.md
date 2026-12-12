# Connecting to grom-server

The companion project is named **`grom-server`**. Deploy a compatible service before testing a board. This repository provides the device and optional integration client. The application uses one HTTPS origin for provisioning and a WebSocket on the same host and port for speech.

## Provisioning

1. On a compatible, authorized installation, connect to the temporary Wi-Fi network named on the display. Enter the displayed password. Open the setup address shown by the board. Enter the target Wi-Fi credentials and a full HTTPS URL ending in `/xiaozhi/ota/`. The OTA endpoint handles discovery. Firmware installation is separate.
2. The setup AP closes before the board joins the proposed Wi-Fi network. The board synchronizes its clock before TLS and sends an anonymous GET to the discovery URL. It saves the network only after HTTP 200 with a JSON object containing `{"ok":true,"protocol":"xiaozhi"}`. After restart it uses POST for discovery. The certificate chain must validate against the ESP-IDF root bundle. Avoid redirects and keep the trailing slash. The board submits its `Device-Id`, `Client-Id` and `Activation-Version` headers with an English language hint.
3. For an unpaired device the server returns a six-digit activation code. Enter it in the server dashboard within five minutes. The board polls `/xiaozhi/ota/activate` every three seconds. Status 202 keeps the request pending. Status 200 prompts another discovery request.
4. The board stores the issued ticket in NVS and reuses it only for the same `wss://<host>/xiaozhi/v1/` endpoint. If power fails before the ticket is saved, the owner may need to remove the board in the dashboard and pair again. Audio initialization follows a successful discovery.

The implementation is in [network.c](../firmware/main/network.c) and [wire.c](../firmware/main/wire.c). Never log or share actual tickets or identifiers.

## Changing Wi-Fi

Hold BOOT for about four seconds to open setup again. The temporary access point accepts one client for up to five minutes. Its local `GET /slots` returns the number of saved profiles. The form submits JSON to `POST /`. Use a string `slot` of `"1"` or `"2"`, an `ssid` of 1–32 bytes and a `password` of 8–63 bytes. Initial setup requires slot 1 and an `ota` URL. Once a profile exists, any submitted `ota` field is rejected. Adding a second network leaves the primary profile and ticket intact. Replacing a profile requires confirmation in the form. Keep each SSID in just one slot.

Legacy boards load the original 290-byte profile without migration. The second profile contains only Wi-Fi credentials. On boot or network loss, the board tries the last network that completed discovery successfully, then the other network. It keeps an established Wi-Fi connection during a server outage. When neither network connects, the board waits 6, 12, 24 and then 30 seconds between rounds of attempts. An interrupted call ends on Wi-Fi loss.

## Voice session

The device sends a version 1 WebSocket `hello` with mono Opus audio at 16 kHz, 60 ms frames, and flags for settings, skins, MCP, captions and status. It expects a version 1 server `hello` with 24 kHz mono Opus at 60 ms. See [the outbound messages](../firmware/main/wire.h) for the exact wire format.

- The device starts listening after the handshake. Microphone frames produced before that acknowledgement are discarded. Include an immediate first question in hardware tests.
- Between `tts.start` and `tts.stop` the board continues draining the audio front end and suppresses microphone transmission. A double tap or short BOOT press sends `abort` followed by a fresh listen request. Normal completion also resumes listening. End the connection on Wi-Fi loss or prolonged silence.
- A `caption` message carries a positive `turn_id`, a role and the complete revised text. Send each correction as a replacement. A newer turn clears both strings. Stale turns are ignored.
- Send `settings` with a skin and supported wake configuration. An invalid wake choice rejects both values. Inspect `settings_ack` before assuming either was applied. A connected board can report a local choice with `skin_changed`.

The MCP method `self.audio_speaker.set_volume` accepts integers from 0 to 100. Zero mutes the hardware. A failed register check triggers an attempt to restore the previous level and returns an error. Volume resets to 100 on boot. A reconnect keeps the current setting. Battery and charging status remain unknown.

### Example captions for one turn

```json
{"type":"caption","turn_id":1,"role":"user","text":"Are you there?"}
```

```json
{"type":"caption","turn_id":1,"role":"assistant","text":"Yes, I am here."}
```

The [host protocol tests](../firmware/test/host/test_wire.c) run after ESP-IDF resolves cJSON. For the optional in-process gateway test with a separately installed server, see [firmware checks](FIRMWARE-STATUS.md#reproduce-the-checks).

## Board identity and activation

The optional OTA board.type and authenticated WebSocket X-Grom-Board values identify the physical profile. They provide configuration hints only. The server still checks the device ticket and owner. A square board supports local_template_v1 or button-only activation. The round profile uses compatible WakeNet presets or touch. The shared captions, speech transport and light and volume controls work across profiles. A learned template stays on the board.
