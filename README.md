# Grom firmware

Both boards are available on the default branch. The current line includes the dual Wi-Fi/audio work and the Zhengchen display profile. Use [Grom Doctor](https://github.com/limonocode/grom-doctor) to check a local archive or application. For an existing Grok Bot chat, the [optional Desk build](https://github.com/limonocode/grom-desk/tree/main/firmware) adds an English USB interface, RAM-only pictures and task cards to the square board. Its live call and physical display tests are pending.

Grom supports the round SpotPear ESP32-S3 1.28-inch BOX and the square [Zhengchen 1.54 desk assistant](docs/ZHENGCHEN.md). Both use the same voice protocol. The board listens, plays replies and shows the words on screen. The companion project [grom-server](https://github.com/limonocode/grom-server) handles device registration, voice sessions and the dashboard. You can build the firmware, run the host tests and preview the display without a server or a board.

**Bench release.** Each profile requires its own 16 MiB partition layout. Read [installation and recovery](docs/FLASHING.md) before connecting a board. The default ESP-IDF flash targets would overwrite the working installation.

## What appears on the display

When idle, the round board shows only eyes. The square board shows a clock or technical view. During a conversation it shows the latest recognized words above the eyes and the spoken reply below. A new turn clears the previous text. After a reply the captions remain visible for five seconds.

![Firmware renderer showing idle, listening and speaking from left to right, with Clouds, Internet 2000 and Internet 3010 from top to bottom](docs/skins/screens.png)

These frames come from the firmware's C renderer. Each row uses a different eye style. Hold the touch surface for 1.2 to 4.9 seconds and release to cycle through them.

| Clouds | Internet 2000 | Internet 3010 |
|---|---|---|
| ![Clouds poster](docs/skins/sky.png) | ![Internet 2000 poster](docs/skins/web2000.png) | ![Internet 3010 poster](docs/skins/web3010.png) |

Open the [interactive gallery](docs/skins/index.html) from a local checkout. The posters illustrate the three styles. The device itself draws the eyes and captions on black.

## Run the host tests

From the repository root, use CMake 3.16 or later, a C11 compiler and Python 3.11 or later.

```sh
cmake -S firmware/test/host -B firmware/test/host/build
cmake --build firmware/test/host/build
ctest --test-dir firmware/test/host/build --output-on-failure
python3 firmware/tools/screens.py firmware/test/host/build/render firmware/build/screens
```

Open `firmware/build/screens/screens.png` to see the rendered frames. With Node.js 18 or newer, a clean checkout runs 15 tests, including the setup page script. Without Node.js, CMake skips the page script test. Run the same CMake and CTest commands again after the ESP-IDF build to add four checks for the protocol, network, voice session and codec.

## Build the English application for SpotPear

Activate ESP-IDF 6.0.2. The first build resolves managed components from [the dependency lock](firmware/dependencies.lock). The default build uses English resources and the standard ESP-IDF certificate bundle.

```sh
cd firmware
IDF_TARGET=esp32s3 idf.py build
python -m esp_idf_size build/grok_board.map
```

The application is `firmware/build/grok_board.bin` relative to the repository root. The application requires an existing recoverable board with a spare `ota_1` slot. Building does not install it.

## Connect a server

Use a compatible instance of [grom-server](https://github.com/limonocode/grom-server) with an owner account, HTTPS and WSS. Keep voice provider keys on the server.

1. Join the temporary Wi-Fi network shown on the board using its displayed password. Open the displayed address. Enter a 2.4 GHz WPA2 network and your full HTTPS endpoint ending in `/xiaozhi/ota/`. The board checks the network and server before saving.
2. Enter the six-digit pairing code in the server dashboard. A board with a valid saved ticket can reuse the same account.
3. To add another network, hold BOOT for about four seconds. Rejoin the temporary network and choose **Network 2**. The first successful setup locks the server address. The board keeps its last working network until it loses connectivity. A server outage alone does not trigger a switch.

## SpotPear conversation controls

Double-tap the display and wait for the eyes to open before speaking. During replies the board pauses microphone transmission. Double-tap to interrupt a reply or to end the session while listening. To try a quieter voice, say “Set the volume to 35 percent” with a compatible voice backend.

Speech starts at **100% on each boot**. The short startup tone uses a separate 55% setting. Wi-Fi reconnection preserves your current volume. Brightness starts at 40%. Hold the idle display for five seconds and release for manual standby. Wake with BOOT or touch. Waking restarts the board.

**Power limits.** This build drives GPIO3 high at boot. Verify your exact board revision and leave GPIO3 free of external hardware. Battery operation and charging remain unverified. Keep stable external power for bench tests.

See [the device protocol](docs/PROTOCOL.md), [hardware and test status](docs/FIRMWARE-STATUS.md), [recovery checks](docs/FLASHING.md) and [security guidance](SECURITY.md).

## Included media

The three illustrated posters were generated for this project. The display uses the firmware renderer for the eyes and text. The screen examples above come from that renderer.

## License

The project's original source is available under the [MIT license](LICENSE). Managed dependencies retain their own licenses. Review their redistribution terms before distributing compiled images. This repository includes no vendor firmware or wake-model packs.
