# BLE dump tool (Windows)

This project exposes a custom notify characteristic that sends a fixed 16-byte packet every ~5 seconds.

## Install

From the project root:

- `python -m pip install -r tools/requirements.txt`

## Run

- Auto-scan by name (default is `MakeSense`):
  - `python tools/ble_dump.py`

- If you know the address (faster/more reliable):
  - `python tools/ble_dump.py --address FA:E2:3B:D1:03:2C`

- Show raw hex:
  - `python tools/ble_dump.py --show-hex`

## Packet format

Little-endian, 16 bytes:

- `u32 uptime_ms`
- `i32 adj_raw`
- `i32 adj_uv` (microvolts)
- `i16 temp_centiC` (Celsius * 100)
- `u16 flags`
