"""Bench-only Robot Kit V1 protocol check over BLE. Lift the vehicle before use."""

import argparse
import asyncio
from time import monotonic

from bleak import BleakClient, BleakScanner


VALUE = "a2f39c11-7e4b-4d21-8a61-0f3bc9d15001"
DRIVE_LIMIT = 90


async def examine(args):
    device = await BleakScanner.find_device_by_filter(
        lambda device, advertisement: advertisement.local_name == args.name, timeout=12
    )
    if device is None:
        raise RuntimeError(f"No BLE advertisement from {args.name}")
    replies = asyncio.Queue()
    async with BleakClient(device, timeout=12) as client:
        await client.start_notify(VALUE, lambda _, data: replies.put_nowait(data.decode("ascii")))

        async def send(frame):
            print(f"> {frame}", flush=True)
            await client.write_gatt_char(VALUE, frame.encode("ascii"), response=False)

        async def expect(expected, timeout=1.2):
            deadline = monotonic() + timeout
            while monotonic() < deadline:
                frame = await asyncio.wait_for(replies.get(), deadline - monotonic())
                print(f"< {frame}", flush=True)
                if frame == expected:
                    return
            raise RuntimeError(f"Missing {expected}")

        seq = 0
        try:
            await send("RV1")
            await expect("V|1")
            seq += 1
            await send(f"D|{seq}|{DRIVE_LIMIT + 1}|70")
            await expect(f"E|{seq}|5")
            if args.wheels_lifted:
                seq += 1
                await send(f"D|{seq}|70|70")
                await expect(f"K|{seq}")
                await asyncio.sleep(0.12)
                await send(f"D|{seq}|70|70")
                await asyncio.sleep(0.15)
                seq += 1
                await send(f"S|{seq}")
                await expect(f"F|{seq}|0")
                seq += 1
                await send(f"D|{seq}|-70|-70")
                await expect(f"K|{seq}")
                await expect(f"F|{seq}|2")
                if args.wave:
                    seq += 1
                    await send(f"A|{seq}|1")
                    await expect(f"K|{seq}")
                    await expect(f"F|{seq}|0", timeout=9)
        finally:
            if client.is_connected:
                seq += 1
                await send(f"S|{seq}")
                await expect(f"F|{seq}|0")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--name", default="XIAO-Robot-Kit-F0B2")
    parser.add_argument("--wheels-lifted", action="store_true")
    parser.add_argument("--wave", action="store_true")
    asyncio.run(examine(parser.parse_args()))
