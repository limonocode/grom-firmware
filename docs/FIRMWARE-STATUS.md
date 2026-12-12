# SpotPear firmware bench status

For the square display see the [separate desk profile and acceptance limits](ZHENGCHEN.md).

This page separates the host checks from hardware acceptance. Standalone tests run without a physical board or a server checkout. Read [installation and recovery](FLASHING.md) and [the device protocol](PROTOCOL.md) before any bench work.

## Local checks on 2026-12-13

| Check | Result | Still needs the physical board |
|---|---|---|
| F0, ESP-IDF 6.0.2 | The standalone English build occupies 1,634,544 of 4,128,768 bytes. Static DIRAM uses 145,666 of 341,760 bytes. The dedicated IRAM region is full and the linker uses shared DIRAM. | Boot, external RAM, runtime free memory, peak TLS use and task stack margins. IDF 5.5.1 and hosted CI were not run locally. |
| F1, audio | ES8311 duplex I²S, AFE noise suppression, echo cancellation, voice activity detection, WakeNet, packet queues and Opus linked. Host tests cover the startup waveform, DMA delay, ES8311 gain mapping at 101 levels, I²C failure handling, microphone suppression during replies, manual interruption and post-reply listening. | Confirm channel order, reference correlation, echo attenuation, actual encoder and decoder behaviour, speech retention and false interruptions. |
| F2, network | Offline tests cover first setup, profile replacement, failover, account retention, DHCP timeouts and HTTPS failures. An in-process server test exercised pairing, ticket reuse, settings, MCP, captions and 20 downlink packets. | Real setup AP, HTTPS, WSS, certificate chain, SNTP, Wi-Fi loss during playback, reconnect and duplicate session prevention. |
| F3, controls | Host tests cover tap timing, manual standby and wake preparation, 60 s dimming, GPIO mode, ADC calibration failure and measurements during playback. | Verify touch polling, ADC calibration, charging pin, actual backlight polarity, sleep current and both wake inputs. |
| F4, screen | Direct RGB565 rendering with a round mask, 21 eye expressions in each of three styles, UTF-8 captions, timeout and stale-turn tests. Setup and pairing use plain service screens. | Display orientation, colours, contrast, refresh under load and text readability on a 1.28-inch panel. |
| F5, wake | The host model parser checks table bounds and offsets on synthetic inputs. Unavailable presets and custom or verification modes return a negative acknowledgement. | WakeNet execution, false wakes, change persistence and recovery on the device. No model download or shared asset update is implemented. |
| F6, recovery | Host tests exercised the read-only preflight tool with synthetic fixtures. The English image passed its application header, checksum and digest checks. | Obtain new independent reads before installation. Verify the current physical device, slot state, manual return, settings and shared data. Automatic rollback remains unproven. |

The optional release tool generates a SHA-256 sidecar. Build metadata, configuration and optional glyphs affect the digest. Recalculate it for any candidate. No board serial, token, flash dump or Wi-Fi credential belongs in version control.

## Eye styles and captions

A resting board shows only two eyes on black. During a conversation the upper area shows the last words heard and the lower area shows the spoken reply. Each area fits up to three lines within the round mask. The display has no speaker labels, clocks, weather, wallpapers or status icons. Notifications use the same caption path. The microphone, volume control, battery monitor and power timers operate independently.

The three styles are `sky` for soft rounded eyes, `web2000` for stepped pixels with a blue outline and `web3010` for narrow glowing outlines. Hold the touch surface for 1.2 to 4.9 seconds and release to cycle them. A successful local change is stored with the wake setting in one NVS entry. While connected, the device sends `skin_changed`. When disconnected, the local choice lasts until the next settings sync. The dashboard can send a `skin` string alongside `wake`. Invalid requested settings leave both values unchanged.

The board advertises `features.captions`, `features.skin` and `features.settings`. A `caption` message carries a monotonically increasing session-local `turn_id`, role `user` or `assistant` and the complete revised `text`. A new turn clears both strings. Each role has a 1,024-byte UTF-8 buffer. The visible tail wraps at word boundaries where possible. Older turn IDs and malformed UTF-8 are ignored. Legacy `stt` and `tts.sentence_start` work until the first numbered caption. During speech the board coalesces updates to one redraw per 80 ms at most. The completed turn stays visible for five seconds after `tts.stop`, unless interrupted by a new turn, abort or session close. Tests use synthetic audio. Precise word-to-audio alignment requires device measurements.

## Reproduce the checks

Use a shell with the ESP-IDF 6.0.2 toolchain installed. The first build resolves the managed dependencies. Run these commands from `firmware/`.

```sh
. "$IDF_PATH/export.sh"
IDF_TARGET=esp32s3 idf.py build
python -m esp_idf_size build/grok_board.map
cmake -S test/host -B test/host/build
cmake --build test/host/build
ctest --test-dir test/host/build --output-on-failure
```

With Python, a C11 host compiler and Node.js 18 or newer, a clean source tree runs 14 checks. The page script test is skipped if Node.js is missing. Reconfigure CMake after the ESP-IDF build for the protocol, Wi-Fi, call and codec tests, bringing the total to 18. The optional 19th check needs a separate installation of `grom-server` with its test dependencies and host libopus. Set `GROM_SERVER_PYTHON` to the absolute path of that environment's Python executable. The integration test uses Starlette TestClient in process and the mock backend. It opens no listener and uses no provider key.

```sh
cmake -S test/host -B test/host/build -DGB_SERVER_TESTS=ON \
  -DPython3_EXECUTABLE="$GROM_SERVER_PYTHON"
cmake --build test/host/build
ctest --test-dir test/host/build --output-on-failure
```

### Standalone release

Run the following command from `firmware/` in an activated ESP-IDF shell. Supply two independent matching backups for read-only validation. The script runs the build and tests, checks the language of the actual linked setup page and activation payload, validates the application image, writes only the app binary and its digest, and renders sample LCD frames. Use an empty, dedicated output directory per profile. No device is opened.

```sh
python tools/build_profile.py --output "$OUT/en/grom-en.bin" \
  --backup "$FIRST_READ" --verify-copy "$SECOND_READ"
```

The public profile defaults to English. The standalone build and release steps have no server dependency. A custom build requires an explicit `--language` code and `--overlay` directory outside the checkout. The external directory supplies `gb_overlay.h` with translations for the macros in `components/core/include/ui.h`, `glyphs.h` with `local_glyph(unsigned codepoint)` returning seven five-bit bitmap rows or NULL, and `examples.json` with sample text under `user` and `assistant`. An optional `glyph_tests.h` may add test assertions. The private destination must be outside the checkout. Independent IDF and host build directories isolate both configurations. The firmware sends its language during discovery. The server needs a matching language pack for localized transcripts and responses.

To inspect arbitrary text, run `build/tests-en/render sky speak "Can you hear me?" "Yes, I can."` and capture stdout as 240×240 RGB24. Supported states include `idle`, `listen`, `speak`, `setup` and `pair`. The two text arguments are optional. The renderer converts the same RGB565 pixels sent by the LCD driver. The comparison sheet adds a neutral surround outside the circular screen.

The reproducible component selection is recorded in [dependencies.lock](../firmware/dependencies.lock). The ESP-SR 2.4.7 and ESP Audio Codec 2.5.0 packages include prebuilt code with Espressif-specific use and redistribution terms. Keep their notices with any permitted distribution. Check all dependency notices before any release, including ESP-DSP, ESP Codec Device, ESP WebSocket Client, GC9A01, cJSON and transitive dependencies. The repository license covers the project's own code. No vendor firmware, speech pack or private artwork is bundled in the source.

## Expected behaviour for an authorized bench session

1. The application refuses to proceed unless it is executing in `ota_1` at `0x410000` with the expected slot size. It does not erase NVS or write an OTA image, partition table, bootloader or assets. The existing NVS partition is shared. Only application entries under `grom` are used for setup, the client ID, the two networks, their preference, the server ticket and wake and skin choices. Wi-Fi uses RAM and PHY calibration storage is disabled. Credentials in ordinary NVS remain readable to a person with physical flash access.
2. With no saved profile, join the network named on the display (`GROM-SETUP` in English) using the random eight-digit WPA2 password displayed on the panel. Open the address displayed on the panel while connected to this temporary network. Enter a WPA2-compatible network and the full `https://<host>/xiaozhi/ota/` endpoint. The portal closes before checking the candidate or after five minutes of inactivity. See [Wi-Fi setup](PROTOCOL.md#changing-wi-fi) for the second network and failover behaviour. Hold BOOT for 3.5 s during normal operation to request setup after restart.
3. SNTP supplies clock time before HTTPS. The board posts its stable IDs, displays the six-digit pairing code and polls `/xiaozhi/ota/activate` every three seconds until bound or timed out. The first successful OTA reply may issue a token only once. The ticket is bound to the exact same-origin `wss://<host>/xiaozhi/v1/` endpoint. Lost local credentials can require dashboard removal and pairing again. The OTA endpoint is used for discovery only.
4. A single tap wakes the display. Double-tap within 400 ms or release BOOT to start a conversation. During speech this interrupts playback, clears stale packets and resumes listening. While listening it closes the conversation. The app closes an idle connection after 90 s. Wi-Fi loss ends the call and returns to discovery. Confirm audio does not resume without a new user action.
5. The gateway applies voice, language and persona. The board accepts a loaded wake model or touch-only mode. MCP exposes status, volume and brightness only. Settings are delivered while connected. Only setup, pairing and service failures temporarily replace the ordinary eye and caption display.

## Power and standby

Verify GPIO3 on the exact board revision before installation. This application drives GPIO3 high at startup and leaves GPIO41 as an input with both internal pulls disabled. The backlight starts at 40%. After 60 seconds of inactivity it dims to at most 5% when idle or 12% while reconnecting. Hold the idle display for at least five seconds and release to request light sleep. Touch, BOOT or the eight-hour timer can wake it. The board then restarts. Automatic deep sleep is disabled.

The serial log contains a reset reason, the mean of eight ADC1 channel 0 samples, calibrated millivolts at the ADC pin when available and the raw level of GPIO41. The monitor samples at boot, about every 30 seconds and during sustained speaker output. A value of `-1` indicates an unavailable reading. The divider ratio and the charging signal polarity need hardware confirmation. These samples cannot establish battery voltage, state of charge or charging current. Independent battery operation remains unverified.

## Audio bench

The ES8311 startup check requires confirmed gain and mute registers before playing a 160 ms tone at 55%. The code drains the transmit queue and requests 100% for speech even if the tone write failed. If the voice level cannot be verified, initialization stops. The gain mapping depends on the pinned codec driver and board configuration. Measure loudness and clipping on hardware.

The ES8311 driver selects ADCL plus DACR with `no_dac_ref=false`. The two channels enter the AFE as microphone and synchronous playback reference at 16 kHz. During replies the encoder skips all AFE frames. A double tap or short BOOT press interrupts playback. On normal completion, listening resumes when the server sends `tts.stop`. Interpretation depends on real microphone gain, the amplifier and acoustic coupling. Uplink packets carry 960 mono PCM samples encoded into 60 ms Opus frames. The server advertises a 24 kHz downlink. The device decoder requests 16 kHz output to match the shared duplex clock. Playback copies mono to both DAC slots in 10 ms chunks. Cancellation invalidates queued data. Already-buffered DMA tail and latency still require measurement.

For the bench, record speaker only, person only, and both together at several volume levels. Use the same short phrases and microphone position. Arrange a controlled capture of three time-aligned PCM16 channels at 16 kHz in microphone, DAC reference, AFE output order. Account for AFE processing delay first. This application does not record private conversations or export those traces automatically.

```sh
python3 tools/acoustics.py --speaker speaker.wav --person person.wav --both both.wav
```

The script reports channel levels, zero-lag reference correlations and input-to-output level change. Check speech intelligibility and interruption behaviour independently. A reduction in level during double talk cannot establish echo removal. Only synthetic metric calculations have run so far.

## Recovery gate

```sh
python3 tools/preflight.py --image build/grok_board.bin \
  --backup "$FIRST_READ" --verify-copy "$SECOND_READ"
```

This read-only script checks a specific original layout and rejects modified or unknown states. It cannot verify physical identity, capture freshness, authenticity or permission. Keep the two original files separately and privately. An archived pair cannot substitute for fresh backups.

1. Before any write, obtain the owner's explicit approval, identify the board, record the running app and bootloader state and compare two fresh full reads with SHA-256. Stop on any mismatch, encryption or boot policy uncertainty, or unexpected partition contents.
2. Preserve the bootloader, partition table, original `ota_0` at `0x20000`, NVS, PHY and assets. Only the candidate app belongs in `ota_1` at `0x410000`. The slot must have capacity `0x3f0000`. Verify its readback before separately selecting it with a reviewed OTA metadata procedure. Do not install generated bootloader or table artifacts.
3. With serial recovery available, test the candidate and explicitly restore selection of the original valid slot. If the candidate cannot boot, recover the original OTA selector from the verified matching backup using the reviewed recovery procedure. Check 2.4.2 boot, retained Wi-Fi, sound, touch, wake and settings, then compare preserved regions. A full restore is a separate destructive operation that could replace newer settings.
4. Stock bootloader rollback and pending-verification semantics must be checked on the actual device. This app does not automatically mark itself valid or change the boot slot. There is no unattended installation path.
