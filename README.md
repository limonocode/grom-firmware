# Grom firmware

Grom turns a SpotPear ESP32-S3 1.28-inch BOX into a voice companion with a round display. The board listens, plays replies and shows the words on screen. The companion project [grom-server](https://github.com/limonocode/grom-server) handles device registration, voice sessions and the dashboard. You can build the firmware, run the host tests and preview the display without a server or a board.

**Bench release.** This project targets a specific 16 MiB layout. Read [installation and recovery](docs/FLASHING.md) before connecting a board. The default ESP-IDF flash targets would overwrite the working installation.

## What appears on the display

When idle, the board shows only eyes. During a conversation it shows the latest recognized words above the eyes and the spoken reply below. A new turn clears the previous text. After a reply the captions remain visible for five seconds.

![Firmware renderer showing idle, listening and speaking from left to right, with Clouds, Internet 2000 and Internet 3010 from top to bottom](docs/skins/screens.png)

These frames come from the firmware's C renderer. Each row uses a different eye style. Hold the touch surface for 1.2 seconds and release to cycle through them.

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

Open `firmware/build/screens/screens.png` to see the rendered frames. A clean checkout runs nine checks. Running the CMake steps again after the ESP-IDF build adds the wire protocol test with cJSON.

## Build the English application

Activate ESP-IDF 6.0.2. The first build resolves managed components from [the dependency lock](firmware/dependencies.lock). The default build uses English resources and the standard ESP-IDF certificate bundle.

```sh
cd firmware
IDF_TARGET=esp32s3 idf.py build
python -m esp_idf_size build/grok_board.map
```

The application is `firmware/build/grok_board.bin` relative to the repository root. The application requires an existing recoverable board with a spare `ota_1` slot. Building does not install it.

## Connect a server

Use a compatible instance of [grom-server](https://github.com/limonocode/grom-server) with an owner account, HTTPS and WSS. During setup enter its full HTTPS discovery endpoint ending in `/xiaozhi/ota/`. The board displays a six-digit code to enter in the dashboard. Keep voice provider keys on the server.

See [the device protocol](docs/PROTOCOL.md), [hardware and test status](docs/FIRMWARE-STATUS.md), [recovery checks](docs/FLASHING.md) and [security guidance](SECURITY.md).

## Included media

The three illustrated posters were generated for this project. The display uses the firmware renderer for the eyes and text. The screen examples above come from that renderer.

## License

The project's original source is available under the [MIT license](LICENSE). Managed dependencies retain their own licenses. Review their redistribution terms before distributing compiled images. This repository includes no vendor firmware or wake-model packs.
