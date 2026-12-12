# Installation and recovery

**Do not use the generated ESP-IDF flash plan on an existing board.** The default project targets include the bootloader, partition table and initial OTA data. Even the generated application-only target points at the working first slot. The application in this project requires the spare second slot.

## Choose the hardware first

For the square board, follow the [Zhengchen profile](ZHENGCHEN.md) including its own preflight arguments and offsets. All numeric addresses and commands below refer to the round **SpotPear** only. The backup, verification and recovery requirements apply to both.

## Check the SpotPear board

Use the [board profile](../firmware/boards/sp-esp32-s3-1.28-box/board_config.h) and [partition map](../firmware/partitions.csv) to identify the supported 16 MiB ESP32-S3 board. Check its current firmware, security policy, active slot and serial recovery path. Stop if anything is unknown. The read-only tool targets an original 2.4.2 application in `ota_0` and an unused `ota_1`. It intentionally rejects other states.

## Check the candidate

Obtain two fresh, independent full reads of the same authorized board. Store them outside this repository with restricted permissions. They may contain Wi-Fi credentials and connection tokens. Confirm matching SHA-256 values. Set `FIRST_READ` and `SECOND_READ` to those file paths. Run from the repository root after compiling the application.

```sh
python3 firmware/tools/preflight.py --image firmware/build/grok_board.bin \
  --backup "$FIRST_READ" --verify-copy "$SECOND_READ"
```

The check reads files only. It validates the partition layout, existing application, OTA selection, empty slot and candidate checksums. It cannot verify board identity, backup freshness or physical recovery access.

## Preserve the original installation

The original application occupies `ota_0` at `0x20000`. The candidate belongs only in an empty `ota_1` at `0x410000` with capacity `0x3f0000`. Keep the original bootloader, partition table, NVS, PHY and assets intact. Verify the app readback before separately changing the boot selector with stable power. Stop on any unexpected difference.

The installed bootloader determines rollback behavior. On an authorized bench, confirm a manual return to the known-good first slot and check the previous firmware, network settings and audio. The standalone build does not prove that physical rollback works. See the [recovery gate](FIRMWARE-STATUS.md#recovery-gate) and [provisioning sequence](PROTOCOL.md).
