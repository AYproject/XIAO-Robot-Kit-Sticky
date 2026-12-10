"""Flash a selected Sticky Robot demo device with esptool 5.x."""

import argparse
import hashlib
from pathlib import Path
import re
import shlex
import struct
import subprocess
import sys
import time


ROOT = Path(__file__).resolve().parents[1]


def esptool(args, command, *values, echo=True):
    result = subprocess.run(
        [sys.executable, "-m", "esptool", "--chip", "esp32s3", "--port", args.port,
         "--baud", str(args.baud), command, *map(str, values)],
        cwd=args.firmware_dir, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        text=True, errors="replace", encoding="utf-8",
    )
    if echo or result.returncode:
        print(result.stdout, end="", flush=True)
    result.check_returncode()
    return result.stdout


def backup(args):
    security = esptool(args, "get-security-info")
    if not re.search(r"Secure Boot: Disabled", security, re.I) or not re.search(r"Flash Encryption: Disabled", security, re.I):
        raise RuntimeError("Could not confirm that secure boot and flash encryption are disabled")
    args.backups.mkdir(parents=True, exist_ok=True)
    path = args.backups / f"{args.device}-{args.port}-{time.strftime('%Y%m%d-%H%M%S')}.bin"
    if path.exists():
        raise FileExistsError(path)
    print(f"Reading the original {args.capacity >> 20} MiB flash to {path}", flush=True)
    if args.windowed_read:
        read_uart_windows(args, path)
    else:
        esptool(args, "read-flash", "0", hex(args.capacity), path, echo=False)
    if path.stat().st_size != args.capacity:
        raise RuntimeError("Backup size does not match this device")
    with path.open("rb") as image:
        image.seek(0x8000)
        if image.read(2) != b"\xaa\x50":
            raise RuntimeError("Backup lacks the expected ESP-IDF partition table")
        image.seek(0)
        checksum = hashlib.file_digest(image, "sha256").hexdigest()
    path.with_suffix(".sha256").write_text(f"{checksum}  {path.name}\n", encoding="ascii")
    print(f"Backup saved and hashed: {path.name}", flush=True)
    return path


def read_uart_windows(args, path):
    from esptool.cmds import attach_flash, detect_chip

    block = 1024
    window = 2
    transfer = 1024 * 1024
    partial = path.with_suffix(".part")
    with detect_chip(args.port) as bootloader, partial.open("xb") as output:
        if bootloader.CHIP_NAME != "ESP32-S3":
            raise RuntimeError(f"Unexpected chip on {args.port}: {bootloader.CHIP_NAME}")
        chip = bootloader.run_stub()
        attach_flash(chip)
        if hasattr(chip._port, "set_buffer_size"):
            try:
                chip._port.set_buffer_size(rx_size=131072, tx_size=16384)
            except OSError:
                pass
        chip.change_baud(args.baud)
        try:
            for base in range(0, args.capacity, transfer):
                length = min(transfer, args.capacity - base)
                chip.check_command("read flash", chip.ESP_CMDS["READ_FLASH"],
                                   struct.pack("<IIII", base, length, block, window))
                chip._port.timeout = 3
                data = bytearray()
                while len(data) < length:
                    part = chip.read()
                    if len(part) != min(block, length - len(data)):
                        raise RuntimeError(f"Short UART packet at 0x{base + len(data):x}")
                    data.extend(part)
                    chip.write(struct.pack("<I", len(data)))
                if chip.read() != hashlib.md5(data).digest():
                    raise RuntimeError(f"UART backup checksum mismatch at 0x{base:x}")
                output.write(data)
                output.flush()
                print(f"Verified {base + length:,}/{args.capacity:,} bytes", flush=True)
        finally:
            chip.hard_reset()
    partial.replace(path)


def flash(args, original):
    if args.device == "robot":
        if original is not None:
            partition_image = (args.firmware_dir / "partition_table" / "partition-table.bin").read_bytes()
            with original.open("rb") as image:
                image.seek(0x8000)
                if image.read(len(partition_image)) != partition_image:
                    raise RuntimeError("The active Robot Kit partition table differs from the demo table")
        values = ["0x10000", "xiao_motor_firmware.bin"]
    else:
        values = shlex.split((args.firmware_dir / "flash_args").read_text(encoding="utf-8"))
        values = [value.replace("_", "-") if value.startswith("--") else value for value in values]
    esptool(args, "write-flash", *values)


def verify_saved_backup(args):
    path = args.existing_backup.resolve(strict=True)
    if not path.name.startswith(f"{args.device}-{args.port}-") or path.stat().st_size != args.capacity:
        raise RuntimeError("Backup port, device type or image size does not match")
    expected = path.with_suffix(".sha256").read_text(encoding="ascii").split()[0]
    with path.open("rb") as image:
        if hashlib.file_digest(image, "sha256").hexdigest() != expected:
            raise RuntimeError("Backup checksum does not match")
    print(f"Verified saved backup: {path.name}", flush=True)
    return path


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("device", choices=("robot", "sticky"))
    parser.add_argument("--port", required=True)
    parser.add_argument("--baud", default=921600, type=int)
    parser.add_argument("--backups", default=ROOT / "backups", type=Path)
    parser.add_argument("--windowed-read", action="store_true", help="Use small UART bursts for the backup")
    backup_mode = parser.add_mutually_exclusive_group()
    backup_mode.add_argument("--backup-first", action="store_true")
    backup_mode.add_argument("--backup-only", action="store_true")
    backup_mode.add_argument("--existing-backup", type=Path)
    parser.add_argument("--firmware-dir", type=Path)
    args = parser.parse_args()
    args.capacity = (16 if args.device == "robot" else 32) * 1024 * 1024
    args.firmware_dir = (args.firmware_dir or ROOT / "firmware" / args.device).resolve(strict=True)
    args.backups = args.backups.resolve()
    original = None
    if args.existing_backup:
        original = verify_saved_backup(args)
    elif args.backup_first or args.backup_only:
        original = backup(args)
    if not args.backup_only:
        flash(args, original)
