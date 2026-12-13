# Zhengchen 1.54 desk profile

This experimental profile targets the 16 MiB ESP32-S3 with 8 MiB PSRAM, a square ST7789 and three physical keys. The round SpotPear build remains the default. Match [the pins](../firmware/boards/zhengchen-1.54tft-wifi/board_config.h), the UART and [the exact partition layout](../firmware/partitions-zhengchen.csv) before using any hardware. A case color or a display diagonal alone cannot identify a board.

## Build in a separate directory

From the repository root, activate ESP-IDF 6.0.2 and use a clean checkout.

```sh
cd firmware
IDF_TARGET=esp32s3 idf.py -B build-square -DSDKCONFIG="$PWD/build-square/sdkconfig" \
  -DGB_BOARD=zhengchen-1.54tft-wifi build
python3 tools/preflight.py --board zhengchen-1.54tft-wifi \
  --image build-square/grom_zhengchen.bin --backup "$FIRST_READ" --verify-copy "$SECOND_READ"
```

The preflight expects two matching private backups with the original 2.4.2 application, valid first boot entry and erased spare slot. It reads files only. Follow [installation and recovery](FLASHING.md). Use a new build directory and sdkconfig when switching profiles. Never run the default flash targets on an installed device.

| Region | Start | Capacity |
| --- | --- | --- |
| Original application | 0x100000 | 0x600000 |
| Spare application | 0x700000 | 0x600000 |
| Existing assets | 0xd00000 | 0x300000 |

Keep both OTA entries intact until the candidate readback passes. Keep the original application, its entry, NVS, PHY, model and assets. The host checks cannot prove a physical reboot, recovery, charging or speaker quality. Power and serial wiring vary between revisions.

## Desk controls

Idle shows a clock and a pulsing talk indicator after time synchronization and pairing. During a conversation the three eye styles and two caption areas are shared with SpotPear. The minimum desk brightness is 5 percent. Plan for continuous power use.

| Gesture | Action |
| --- | --- |
| Tap BOOT | Start or stop a conversation, or interrupt playback |
| Hold BOOT for about four seconds | Wi-Fi setup |
| Tap + or - | Adjust volume by ten points |
| Hold + for at least 1.2 seconds, release | Next eye style |
| Hold - for at least 1.2 seconds, release | Toggle clock and technical view |
| Hold both volume keys for two seconds and release while idle | Say the same short phrase twice at the separate prompts |
| Hold both for five seconds and release | Clear learned templates |

Use a distinctive phrase such as “Hey Grom”. The experimental detector compares short spectral sequences locally. It stores two feature templates in NVS and discards the original enrollment audio. Protect backups as private data. No enrollment means button activation only. Select the button-only setting to disable phrase activation. The detector is not speaker authentication. Measure false triggers with human voices, music and background noise before relying on it.

## Implementation and test boundaries

The square profile drives SPI3, separate mono I2S buses for 16 kHz input and 24 kHz output, GPIO2 for power retention and an input-only charge indication on GPIO9. The playback gate suppresses microphone transmission during replies. The firmware does not configure a charging controller. The app checks the selected slot before initializing the panel.

The team used the board definitions and public behavior in [XiaoZhi 2.4.2](https://github.com/78/xiaozhi-esp32/tree/v2.4.2/main/boards/zhengchen/1.54tft-wifi) as a hardware reference. Grom implements its own C board adapter, display, gesture logic, audio path and template matcher. The shared protocol retains XiaoZhi compatibility. ESP-IDF, ESP-SR, Opus, cJSON and other managed dependencies retain their respective licenses. No vendor application, model partition, owner configuration or device dump is distributed.

The optional gateway tests use the matching Grom Server branch on PYTHONPATH with GB_SERVER_TESTS=ON. Both profiles exercise pairing, ticket reuse, settings, MCP, Opus and captions against a local test service. Hardware activation and live microphone recognition require a separate bench check.

## Wake detector update in 0.2.0-alpha.2

The detector rejects broadband hiss as a speech candidate and compares only the stronger portion of each spectral contour. The on-device representation stays unchanged. If a pair cannot be matched after updating, enroll again in the usual environment.

The desk test now checks a deterministic pattern with a continuous noise floor and rejects a reversed pattern. A separate bench test with one synthetic voice showed a significant drop in recognition under heavy white noise. Neither test measures microphone performance in a room. BOOT remains available as a fallback. This revision uses the same server protocol as 0.2.0-alpha.1.
