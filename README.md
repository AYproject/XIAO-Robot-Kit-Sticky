# Sticky × XIAO Robot Kit

English | [中文](README_CN.md)

![Sticky × XIAO Robot Kit Demo](docs/preview/sticky-robot-demo.jpg)

reTerminal Sticky connects directly over BLE to the production XIAO Robot Kit mecha rover. The controller Sticky provides three control modes — touch remote driving, preset actions, and hold-to-talk offline Chinese voice commands — while a second vertically mounted Sticky serves as the expressive mecha robot head. All control, expression rendering, and voice recognition run standalone on the devices.

| Project | Connection | Build Environment |
| --- | --- | --- |
| `sticky_controller` | Controller Sticky USB (currently `COM37`) | ESP-IDF v5.4.4, ESP32-S3, 32 MB Flash, 8 MB PSRAM |
| `sticky_head` | Mecha Head Sticky USB (currently `COM38`) | ESP-IDF v5.4.4, ESP32-S3, 32 MB Flash, 8 MB PSRAM |
| `robot_firmware` | XIAO Robot Kit USB (currently `COM36`) | ESP-IDF v6.0.2, ESP32-S3 Plus, 16 MB Flash, 8 MB PSRAM |

## Usage

1. **Power & Pairing**: Power on the controller Sticky and the Robot Kit. Sticky automatically scans for `XIAO-Robot-Kit-F0B2` and displays **Connected** once the protocol handshake completes. To pair with another rover, run `btname show` in the rover's USB Shell and set the exact device name in Sticky via `idf.py menuconfig` → **Sticky Robot**.
2. **Remote & Actions**: On the **Remote** page, press and hold the directional buttons to drive; releasing or sliding off immediately stops the rover. Straight drive tiers are **70% / 80% / 90% PWM** (turning **68% / 75% / 82% PWM**), defaulting to Low. On the **Actions** page, tap an action card — the footer displays **Executing** and then updates with the rover's completion status.
3. **Offline Voice Control**: Press and hold the side **AI** button, wait for the short beep, and speak a Chinese command such as "挥手" (Wave), "前进" (Forward), or "停止" (Stop), then release to recognize. Voice movement commands trigger the rover's fixed-duration presets, whereas touch buttons provide continuous driving.
4. **Landscape / Portrait Switching & Safety**: All three pages include **STOP** and **Portrait / Landscape** toggle buttons in the top-right bar (default `800 × 480` landscape, switchable to `480 × 800` portrait). Switching orientation automatically stops any active drive command, requiring a fresh press to drive again. Use the side UP/DOWN keys to switch pages. Always lift the wheels off the ground for initial motion testing and ensure clear space for the servo arms before floor testing.
5. **Mecha Head Sticky (`sticky_head`, COM38)**: Mount vertically in the rover's chest cradle as the robot's face display (default `480 × 800` dark visor style). The onboard 6-axis IMU automatically reacts to acceleration, left/right turns, spinning dizziness, dancing motion, and lifts/impacts with synchronized vector expressions and buzzer sound effects. Supports touch interactions: pet the forehead (happy/love), poke the eyes (surprised/blink/angry), or tap the chin (party/cool). A cradle-safe bottom bar provides `< / AUTO·LOCK / FLIP(180°) / >` controls; tap top-left to mute, tap top-right (or short-press the side AI key) to toggle dark/light theme, and use the side UP/DOWN keys to browse expressions.
6. **Power Off & Wake (Both Stickys)**: **Long-press the side DOWN key for 3 seconds** to power off (the controller Sticky automatically sends `STOP` and disconnects BLE first; on battery power it cuts the 3.3 V power rail via hardware latch, and on USB power it enters deep sleep while keeping BQ25616 battery charging active). **Short-press the side middle AI / OK key** (~0.5–1 s) to power on or wake from USB sleep; plugging in USB-C also powers the device on.

## Building & Flashing

Activate the corresponding ESP-IDF version listed in the table above. On Windows, if your project path contains spaces or non-ASCII characters, copy the firmware directories together with `shared_protocol` and `tools` into a space-free ASCII parent directory, then run `tools/build.ps1 -Firmware Robot` or `tools/build.ps1 -Firmware Sticky`. Built binaries are generated inside each project's `build` directory.

- **Robot Kit**: When the partition table matches the production baseline, use `idf.py -p COM36 app-flash` to update only the `factory` app partition. Verify the on-device firmware and partition layout before choosing between `app-flash` and full `flash`.
- **Sticky Controller**: Use `idf.py -p COM37 flash` for a full flash (app, partition table, and `model` voice partition) or `idf.py -p COM37 app-flash` when preserving the existing `srmodels.bin` partition. Use `idf.py -p COM37 monitor` to inspect boot and BLE logs.
- **Prebuilt Binaries**: Packaged firmware images and partition offsets are stored under `firmware/`. With Python and `esptool 5.x`, run `tools/flash_demo.py robot --port COM36` or `tools/flash_demo.py sticky --port COM37 --baud 460800` to flash directly (pass `--backup-first` to back up original flash first). Baseline boot logs, test outputs, and verification records are stored in `docs/`.

## Documentation

- [Verification & Bench Log](docs/verification.md)
- [Architecture & Testing](docs/architecture.md)
- [BLE Protocol & Action Table](shared_protocol/README.md)
- [Demo Video Script](docs/demo-video.md)
- [Wiki Application Draft](docs/wiki-application.md)
- [Handoff Notes](docs/handoff.md)
