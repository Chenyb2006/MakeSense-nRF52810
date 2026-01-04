import argparse
import asyncio
import binascii
import struct
import time
from dataclasses import dataclass

from bleak import BleakClient, BleakScanner

DEFAULT_NAME = "MakeSense"
DEFAULT_SERVICE_UUID = "12345678-1234-5678-1234-56789abcdef0"
DEFAULT_CHAR_UUID = "12345678-1234-5678-1234-56789abcdef1"


@dataclass
class Sample:
    uptime_ms: int
    adj_raw: int
    adj_uv: int
    temp_c: float
    flags: int


def parse_packet(data: bytes) -> Sample:
    if len(data) != 16:
        raise ValueError(f"Expected 16 bytes, got {len(data)}")

    uptime_ms, adj_raw, adj_uv, temp_centi, flags = struct.unpack("<Iii hH", data)
    return Sample(
        uptime_ms=uptime_ms,
        adj_raw=adj_raw,
        adj_uv=adj_uv,
        temp_c=temp_centi / 100.0,
        flags=flags,
    )


def now_str() -> str:
    return time.strftime("%H:%M:%S")


async def find_device(name: str, address: str | None, timeout_s: float):
    if address:
        print(f"Scanning for BLE address='{address}' (timeout {timeout_s:.1f}s)...")
        devices = await BleakScanner.discover(timeout=timeout_s)
        for dev in devices:
            if (dev.address or "").lower() == address.lower():
                print(f"Found: name='{dev.name}' address='{dev.address}'")
                return dev

        raise RuntimeError(
            f"Device with address {address} was not found. "
            "Note: this firmware uses a random BLE identity/address, so it may change after reboot. "
            "Run with --list or omit --address to scan by name."
        )

    print(
        f"Scanning for BLE device name='{name}' or service_uuid='{DEFAULT_SERVICE_UUID}' (timeout {timeout_s:.1f}s)..."
    )

    def match(d, adv):
        adv_name = (getattr(adv, "local_name", None) or "")
        dev_name = (d.name or "")
        service_uuids = [str(u).lower() for u in (getattr(adv, "service_uuids", None) or [])]
        has_service = DEFAULT_SERVICE_UUID.lower() in service_uuids
        return adv_name == name or dev_name == name or has_service

    dev = await BleakScanner.find_device_by_filter(match, timeout=timeout_s)
    if dev is None:
        raise RuntimeError(
            f"Device '{name}' not found. Make sure it's advertising and close other BLE apps. "
            "Tip: run with --list to see what Windows can currently discover."
        )

    print(f"Found: name='{dev.name}' address='{dev.address}'")
    return dev


async def main_async(args: argparse.Namespace) -> int:
    if args.list:
        print(f"Scanning ({args.scan_timeout:.1f}s)...")

        seen: dict[str, tuple[str | None, str | None, int | None, list[str]]] = {}

        def cb(d, adv):
            local_name = getattr(adv, "local_name", None)
            rssi = getattr(adv, "rssi", None)
            service_uuids = [str(u) for u in (getattr(adv, "service_uuids", None) or [])]
            seen[d.address] = (d.name, local_name, rssi, service_uuids)

        scanner = BleakScanner(detection_callback=cb)
        await scanner.start()
        await asyncio.sleep(args.scan_timeout)
        await scanner.stop()

        def sort_key(kv):
            addr, (dev_name, local_name, rssi, uuids) = kv
            has_target = DEFAULT_SERVICE_UUID.lower() in [u.lower() for u in uuids]
            # target devices first, then strongest RSSI, then names.
            return (
                0 if has_target else 1,
                -(rssi or -999),
                local_name or dev_name or "",
                addr,
            )

        for addr, (dev_name, local_name, rssi, uuids) in sorted(seen.items(), key=sort_key):
            uuid_flag = " *" if DEFAULT_SERVICE_UUID.lower() in [u.lower() for u in uuids] else ""
            uuids_short = ",".join(u.lower() for u in uuids)
            print(
                f"address={addr}{uuid_flag}  name={dev_name!r:18}  local_name={local_name!r:18}  rssi={rssi}  service_uuids={uuids_short}"
            )
        return 0

    dev = await find_device(args.name, args.address, args.scan_timeout)

    print(f"Connecting to {dev.address}...")
    async with BleakClient(dev, timeout=args.connect_timeout) as client:
        if not client.is_connected:
            raise RuntimeError("Failed to connect")

        print("Connected.")
        print(f"Subscribing to {args.uuid} ...")

        last_uptime: int | None = None

        def on_notify(_: int, data: bytearray):
            nonlocal last_uptime
            b = bytes(data)
            try:
                sample = parse_packet(b)
            except (ValueError, struct.error) as e:
                print(f"{now_str()}  notify len={len(b)} parse_error={e} hex={binascii.hexlify(b).decode()}")
                return

            delta = ""
            if last_uptime is not None:
                delta = f" (+{sample.uptime_ms - last_uptime}ms)"
            last_uptime = sample.uptime_ms

            line = (
                f"{now_str()}  uptime={sample.uptime_ms}{delta}  "
                f"raw={sample.adj_raw:>8}  uv={sample.adj_uv:>8}  "
                f"temp={sample.temp_c:6.2f}C  flags=0x{sample.flags:04X}"
            )
            if args.show_hex:
                line += f"  hex={binascii.hexlify(b, sep=b'-').decode()}"
            print(line)

        await client.start_notify(args.uuid, on_notify)
        print("Subscribed. Press Ctrl+C to stop.")

        try:
            while True:
                await asyncio.sleep(1)
        except asyncio.CancelledError:
            pass
        finally:
            try:
                await client.stop_notify(args.uuid)
            except (RuntimeError, ValueError, OSError):
                pass

    return 0


def build_arg_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="Subscribe to MakeSense BLE notifications and decode samples")
    p.add_argument("--name", default=DEFAULT_NAME, help=f"advertised device name (default: {DEFAULT_NAME})")
    p.add_argument("--address", default=None, help="BLE address (skips scanning). Example: FA:E2:3B:D1:03:2C")
    p.add_argument("--uuid", default=DEFAULT_CHAR_UUID, help="notify characteristic UUID")
    p.add_argument("--scan-timeout", type=float, default=15.0, help="seconds to scan for the device")
    p.add_argument("--connect-timeout", type=float, default=15.0, help="seconds to wait for connection")
    p.add_argument("--show-hex", action="store_true", help="also print raw hex bytes")
    p.add_argument("--list", action="store_true", help="list discoverable BLE devices and exit")
    return p


def main() -> int:
    args = build_arg_parser().parse_args()
    try:
        return asyncio.run(main_async(args))
    except KeyboardInterrupt:
        return 0
    except (RuntimeError, ValueError, OSError) as e:
        print(f"ERROR: {e}")
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
