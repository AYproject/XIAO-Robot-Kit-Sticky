# Sticky × Robot Kit 开发交接

交接给反重力。工作目录为 `C:\Users\seeed\Desktop\Sticky Robot\StickyRobotDemo`，请从这里的源码接续开发。当前任务是给 Sticky 加横竖屏切换，并提高 Remote 方向键的电机输出。

## 当前实机基线

| 设备 | 工程与工具链 | 已烧录产物 |
| --- | --- | --- |
| Sticky，COM37 | `sticky_controller`，ESP-IDF v5.4.4 | [firmware/sticky](../firmware/sticky)，含 `srmodels.bin` |
| 量产 Robot Kit，COM36 | `robot_firmware`，ESP-IDF v6.0.2，`STICKY_ROBOT_PROFILE=production` | [xiao_motor_firmware.bin](../firmware/robot/xiao_motor_firmware.bin)，应用分区 `0x10000` |

两台设备已烧录并通过写后校验，BLE 已完成 `RV1` / `V|1` 握手，目标小车名为 `XIAO-Robot-Kit-F0B2`。用户现场确认按住 AI 键说「挥手」可以驱动手臂。用户也确认在 Remote 页按住前进约 1 秒时轮子没转。串口在另一段触控操作中记录了方向指令和停车回执，以及两路编码器的累计计数变化。这些累计值无法归因到用户报告的那次前进操作，需要按单次按压分段复测。

COM36 是量产板。M1 IN2 使用 GPIO3，IMU 加热使用 GPIO39，初次联调已修正过这两个输出的冲突。保留现有轮侧映射、发布会动作、舵机校准和离线语音能力。启动时两轮指令为 0%，舵机 PWM 关闭。[实机记录](verification.md) · [触控串口](COM37-physical-controls.log) · [小车串口](COM36-physical-controls.log) · [语音串口](COM37-voice-check.log)

## 1. Sticky 横竖屏切换

- 建议默认横屏，在三页顶部提供同一个手动切换入口。横屏逻辑区域为 800 × 480，竖屏为 480 × 800。为 Remote、Actions、Voice 分别适配布局，并保留显眼的 STOP、连接状态和电量。
- [robot_ui.cpp](../sticky_controller/main/ui/robot_ui.cpp) 的 `draw_robot_screen()` 和 `robot_hit()` 目前都使用横屏坐标。为横竖两套布局共用各自的绘制与命中矩形表，避免界面转了但触控区域没转。把方向纳入 [robot_ui.h](../sticky_controller/main/ui/robot_ui.h) 的 `Screen` 状态。
- [controller.cpp](../sticky_controller/main/controller.cpp) 的 `render()`、`publish()` 和 `controller_touch()` 管理画面、触控及停车。切换前结束正在进行的方向操控，等待触点释放。新画面全刷成功后，一次发布可见页面和屏幕方向，再用对应的命中布局处理触控；刷新期间保证 STOP 仍可用。
- [sticky_touch.cpp](../sticky_controller/main/devices/sticky_touch.cpp) 已把 GT911 坐标映射到现有 800 × 480 屏幕坐标。[sticky_display.cpp](../sticky_controller/main/devices/sticky_display.cpp) 已做设备固定的 180° 旋转和面板刷新。复用这两层硬件适配，在 UI 边界加入配对的竖屏绘图变换与触控逆变换。竖屏上方的「前进」仍发出小车前进指令。
- 实机验收时，在三页反复切换，核对四角命中、STOP、按住与松手、实体翻页键和按住 AI 键语音。分别导出 800 × 480 和 480 × 800 预览，供对照实际布局。

## 2. 提高 Remote 方向操控的电机输出

- [controller.cpp](../sticky_controller/main/controller.cpp) 的 `drive()` 目前是低、中、高 **30%、42%、55%**，`Screen` 默认低档。它发送 `D|seq|left|right`，小车在 [sticky_remote.c](../robot_firmware/main/sticky_remote.c) 调用 `motor_control_drive()`。这些数值对应开环 PWM 占空比，实际转速需用编码器测量。语音前进和组合动作走独立的动作路径。
- 先保持车轮架空，逐档按住前进，对照 `K|seq`、触控续期以及**同一次操作前后**的双轮编码器增量，找出两轮可重复起转的最低占空比。若高档也不转，检查该次按压是否仍有新鲜触摸报告和 BLE 续期，再检查驱动供电、轮组和编码器接线。Sticky 本地触点新鲜度窗口为 320 ms，可结合实际发包间隔排除过早停车。
- 基于实测起转阈值提高三档，默认档应能稳定起步。若需要超过 55%，同步更新 [robot_protocol.h](../shared_protocol/robot_protocol.h) 的 `ROBOT_DRIVE_LIMIT`、Sticky 档位和 Robot Kit 限幅，然后重编译并烧录两端。同时更新协议表、README，以及 `tools/protocol_test.c` 和 `tools/bench_ble.py` 中以 `56` 作为越界值的用例，使其跟随新上限。保留 120 ms 续期和 450 ms 小车超时保护。
- 实机验收至少记录三个档位的起转情况及编码器计数，检查前进、后退、左转和右转。每档验证松手、滑出、STOP、断连和续期中断后停车，重连保持静止。若高档转向过猛，可单独标定转向占空比。首次测试保持车轮架空，落地测试由现场确认后进行。

## 构建与交付

按 [README](../README.md) 分别激活两套 ESP-IDF。若 Windows 工具链遇到路径限制，将两个固件目录、`shared_protocol` 和 `tools` 放在同一个纯英文、无空格的父目录。此次需求只改应用时，在确认现机分区匹配后可用 `idf.py -p COM37 app-flash` 和 `idf.py -p COM36 app-flash`，Sticky 上现有中文模型可继续使用。用 `tools/package.ps1` 更新交付固件和 SHA-256，记录最终档位、实测起转阈值、横竖屏预览和停车测试结果。
