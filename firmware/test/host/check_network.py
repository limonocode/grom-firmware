"""Run production Wi-Fi, portal, NVS and pairing paths with in-memory peripherals."""
from pathlib import Path
import tempfile
import subprocess
import re

here = Path(__file__).resolve().parent
fw = here.parents[1]
core = fw / 'components/core'
json = fw / 'managed_components/espressif__cjson/cJSON'
src = (fw / 'main/network.c').read_text()
assert 'nvs_flash_erase' not in src and 'nvs_erase' not in src
assert 'WIFI_STORAGE_RAM' in src and 'wifi.nvs_enable=false' in src
with tempfile.TemporaryDirectory() as folder:
    stubs = Path(folder)
    for name in re.findall(r'#include "([^"]+)"', src) + ['esp_err.h','freertos/FreeRTOS.h','freertos/queue.h']:
        if name in ['board.h','board_config.h','cJSON.h']:
            continue
        path = stubs / name
        path.parent.mkdir(exist_ok=True)
        path.touch()
    binary = stubs/'network'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-Wno-unused-parameter',
            '-I',stubs,'-I',fw/'main','-I',json,
            '-I',fw/'boards/sp-esp32-s3-1.28-box','-I',core/'include',here/'network_test.c',
            fw/'main/wire.c',json/'cJSON.c',*sorted(core.glob('*.c')),'-o',binary],check=True)
    subprocess.run([binary],check=True,cwd=stubs)
