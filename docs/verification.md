# 2026-12-09 构建、烧录与联调记录

## 1. 烧录与启动结果

两端分区表与现机基线 SHA-256 完全一致（Sticky `E6BA7782...`、Robot Kit `0F2C9AD4...`），均使用 `app-flash` 仅更新 `0x10000` 应用分区，保留 Sticky 已烧录的中文离线模型 `srmodels.bin`（`0x410000`）。

| 设备 | 工程与工具链 | 写入范围与大小 | 写后校验 | 实机启动与自检 |
| --- | --- | --- | --- | --- |
| Sticky，COM37 | `sticky_controller`，ESP-IDF v5.4.4 | `app-flash` `0x10000`，837,168 字节（剩余 80%） | Hash 校验通过 | SSD1677、GT911（480×800 → 800×480）、16 kHz PDM、`mn6_cn`（PSRAM 剩余 3,851,300 字节）均初始化成功；`GPIO39` 拉低开启 BQ25616 充电，实测最高 **+580.3 mA** 并已充至 **100%**（4197 mV，`ext_pwr=1`）；新增侧边下键长按 3 秒关机与 USB 休眠保充；自动连接 `XIAO-Robot-Kit-F0B2` 完成 V1 握手；默认发布 `page=0 orientation=landscape` |
| 量产 Robot Kit，COM36 | `robot_firmware`，ESP-IDF v6.0.2，`STICKY_ROBOT_PROFILE=production` | `app-flash` `0x10000`，691,584 字节（剩余 34%） | Hash 校验通过 | M1 IN2=GPIO3，IMU 加热=GPIO39（恒温 ~40.0 °C）；上电两轮指令 0%、舵机关闭；BLE 正常广播 `XIAO-Robot-Kit-F0B2` 并完成 V1 握手 |

交付固件和校验值已通过 `tools/package.ps1` 更新至 [firmware/sticky/SHA256SUMS.txt](../firmware/sticky/SHA256SUMS.txt) 与 [firmware/robot/SHA256SUMS.txt](../firmware/robot/SHA256SUMS.txt)：

- `sticky_robot_controller.bin`：837,168 字节，SHA-256 `150B2B10BD679CC849F41F0185CA20CC5853EF393FBC51E8957EB73869C3E4B3`
- `xiao_motor_firmware.bin`：691,584 字节，SHA-256 `74D103CF39A27230E0958BE9DC3787EE772902F3CDB765D905FCE1DFB4C62009`

## 2. 电机起转阈值实测与最终档位

在车轮架空、电池电压 **8.39–8.41 V** 条件下，通过 COM36 逐档执行 450 ms 单次脉冲并记录每轮编码器增量（M1 右编码器 / M2 左编码器）：

| PWM 占空比 | 架空实测起转情况 | 说明 |
| --- | --- | --- |
| 25%–42%（含原低档 30%、中档 42%） | 双轮 0 起转（0/3） | 解释了此前默认低档按住前进轮子不转的现象 |
| 45%–50% | 双轮未稳定起转（0/3） | 仅偶发单轮微动 |
| 55%（原高档） | 临界失速：冷启动单轮失速；热机前进 4/5、右转仅 1/3 | 不足以作为稳定起步档 |
| 60%–65% | 热机四方向 3/3（约 2050–2710 counts/450 ms），但静置后冷启动 M1 仍有失速（0–70 counts） | 留量偏紧，落地静摩擦更高 |
| 70% | 热机 5/5 对称起转（约 2970–3200 counts/450 ms） | 明显高于 55%–65% 失速带 |
| 80% | 冷启动即 100% 双轮对称起转（约 3650–3920 counts/450 ms） | 起步余量充足 |
| 85%–90% | 双轮高速对称起转（约 4050–4400 counts/450 ms） | 高档余量充足 |

**最终定档与协议更新**：

- `ROBOT_DRIVE_LIMIT`：由 `55` 提高至 **`90`**（同步更新 `shared_protocol/robot_protocol.h`、`robot_firmware` 限幅、`sticky_controller`、`shared_protocol/README.md`、`README.md`、`tools/protocol_test.c` 与 `tools/bench_ble.py`）。
- Remote **直行（前进/后退）三档**：Low **70%**（默认）、Med **80%**、High **90%** PWM。
- Remote **原地转向（左转/右转）三档**：Low **68%**、Med **75%**、High **82%** PWM（高档转向单独收敛，避免过猛）。
- 保留 **120 ms 续期**、**450 ms 小车超时停车**、**松手/滑出停车**、**STOP 停车** 与 **断连停车**。

## 3. 已通过项目（自动测试与架空实机台架）

| 项目 | 验证方式与结果 |
| --- | --- |
| 协议处理器主机测试 | `tools/protocol_test.c` 通过：版本握手、`91/-91` 越界拒绝、`±90` 边界受理、120 ms 续期、450 ms 超时终态 `F\|seq\|2`、STOP `F\|seq\|0`、动作完成与超时、断连清理 |
| 横竖屏绘图与触控命中对齐 | `tools/preview.cpp` 通过：使用同一组横屏（800 × 480）与竖屏（480 × 800）矩形表及配对旋转/逆变换（`lx=py, ly=479-px` ↔ `px=479-ly, py=lx`），校验四角、Rotate、STOP、三页标签、方向键、速度档及动作卡片命中无偏差 |
| BLE 架空三档 × 四方向起转与停车 | COM36 实机 BLE 验证全部 12 组（每组 3 次 120 ms 续期 + 显式 STOP），全部收到 `K\|seq` 与 `F\|seq\|0`，双轮编码器均大幅增量，停车后两轮指令均归零（0%/0%）：<br>- Low：FWD `+70/+70` `(1608, 2848)`、REV `-70/-70` `(-2102, -2996)`、LEFT `-68/+68` `(-1096, 2899)`、RIGHT `+68/-68` `(1651, -2851)`<br>- Med：FWD `+80/+80` `(3821, 4028)`、REV `-80/-80` `(-3047, -3713)`、LEFT `-75/+75` `(-2870, 3404)`、RIGHT `+75/-75` `(3098, -3467)`<br>- High：FWD `+90/+90` `(4860, 4954)`、REV `-90/-90` `(-4303, -4487)`、LEFT `-82/+82` `(-3593, 3934)`、RIGHT `+82/-82` `(3554, -3900)` |
| BLE 超限拒绝与 450 ms 超时停车 | `D\|1\|91\|70` 与 `D\|2\|-70\|-91` 均返回 `E\|seq\|5`；`D\|27\|70\|70` 不续期后 514 ms 收到 `F\|27\|2`，编码器 `(2171, 2293)`，指令归零 |
| 断连停车与重连静止 | 行驶中主动断开 BLE，小车日志记录 `Central disconnected` 且两轮指令归零；重连握手 `V\|1` 后保持静止（0%/0%） |
| 挥手动作回归与官方台架脚本 | `A\|seq\|1` 收到 `K\|seq` 与 `F\|seq\|0`；`tools/bench_ble.py --wheels-lifted --wave` 全程通过 |
| Sticky ↔ Robot Kit 直连自检 | 双端重启后 Sticky 自动发现并连接 `XIAO-Robot-Kit-F0B2`（V1），中文模型 `mn6_cn` 正常加载 |

## 4. 横竖屏界面预览

预览图由固件实际使用的 `draw_robot_screen()` 直接渲染输出（竖屏图经由 800 × 480 帧缓冲旋转绘制并按配对逆变换还原为 480 × 800）：

- 横屏 800 × 480：[Remote](preview/remote.png) · [Actions](preview/actions.png) · [Voice](preview/voice.png)
- 竖屏 480 × 800：[Remote 竖屏](preview/remote-portrait.png) · [Actions 竖屏](preview/actions-portrait.png) · [Voice 竖屏](preview/voice-portrait.png)

## 5. 尚待现场人工确认的项目

以下项目依赖现场手指触控、肉眼核对实体屏幕方向与语音发声，需在架空状态下由现场人员复核后再决定落地测试：

1. **横竖屏实机触控与旋转方向**：在 Sticky 的 Remote、Actions、Voice 三页反复点击右上 `Portrait` / `Landscape`，确认旋转后文字与方向键朝向顺手、四角与各按钮显示位置与触控命中完全一致（COM37 串口已输出每次按下坐标及命中项日志 `Touch (x,y) view=... -> ...` 供对照）。
2. **切屏安全与刷新期 STOP**：按住方向键行驶期间触发切屏/翻页时确认立即停车，切屏后保持静止且须松手重按才能再次行驶；在横竖屏全刷过程中点击 STOP 确认仍可立即触发停车。
3. **实体侧键与离线语音回归**：在横屏与竖屏两种状态下，分别验证侧边上下翻页键，以及按住侧边 AI 键说出「挥手」「停止」驱动小车手臂与停车。
4. **落地负载测试**：待现场确认安全地面环境后，验证 70%/80%/90% 直行与 68%/75%/82% 转向在地面摩擦负载下的起步顺滑度与转向速度是否需进一步微调（并观察静置后低档冷启动 M1 在地面上是否完全无顿挫）。
5. **长按关机与开机/唤醒实操**：在 COM37 与 COM38 上分别测试拔掉 USB 后长按侧边下键（`DOWN`）3 秒进入关机画面并彻底断电，再短按侧边中间 `AI / OK` 电源键重新开机；以及插着 USB 时长按 `DOWN` 3 秒进入休眠充电，再短按 `AI / OK` 键唤醒。

## 6. 相关日志

| 日志 | 内容 |
| --- | --- |
| [Sticky 构建](sticky-build.log) · [Robot Kit 构建](robot-build.log) | ESP-IDF v5.4.4 / v6.0.2 编译与分区大小检查 |
| [COM37 烧录](COM37-flash.log) · [COM36 烧录](COM36-flash.log) | `app-flash` 写入与写后 Hash 校验 |
| [COM37 直连](COM37-final-link.log) · [COM36 启动](COM36-demo-startup.log) | 外设初始化、`mn6_cn` 加载、量产引脚状态与 BLE V1 自连 |
| [协议测试](protocol-test.log) · [BLE 台架测试](bench-ble.log) | 主机协议单元测试、12 组档位/方向架空编码器、超时、断连与挥手回归 |
| [Head 构建](head-build.log) · [COM38 烧录](COM38-flash.log) · [COM38 启动](COM38-head-startup.log) | 机甲头部 Sticky 固件编译、三段写后校验及外设/IMU 启动标定 |

## 7. 机甲头部 Sticky（`sticky_head`，COM38）

- **工程与工具链**：`sticky_head`，ESP-IDF v5.4.4，应用大小 363,168 字节（4 MB 分区剩余 91%），`app-flash` 写后 Hash 校验通过。
- **发布产物**：[firmware/head/SHA256SUMS.txt](../firmware/head/SHA256SUMS.txt)（`sticky_robot_head.bin` SHA-256 `A79312E9374FA32BEFE32496CA8E1F060E520D3FA161FD1445E6D22ED6A88DB1`）。
- **实机启动与充电验证（COM38）**：SSD1677、SHT40（26.73 °C / 52.39%）、BQ27220、GT911（`0x14`）、3 路侧键、蜂鸣器以及 LSM6DS3TR-C 6 轴 IMU（`WHO_AM_I=0x6A`，开机零偏与重力向量自动标定）全部初始化成功；拉低 `GPIO39` 开启 BQ25616 充电后，实测峰值 **+513.1 mA** 并已充至 **100%**（4187 mV，`ext_pwr=1`）。
- **电源管理（COM37 / COM38 共用）**：长按侧边下键（`DOWN`，`GPIO6`）3 秒触发关机——遥控端会先下发 `STOP` 并断开 BLE，头部端切至困倦关机画面；电池供电时拉低 `PWR_HOLD` 并给 `PWR_LOCK` 脉冲切断 `TPS631000` 3.3 V 电源轨；插着 USB 时进入深度睡眠并锁定 `GPIO39=0` 保持 BQ25616 充电。短按侧边中间 `AI / OK` 电源键（`GPIO4`）即可开机或唤醒。
- **主机自检与预览**：[head_preview.cpp](../tools/head_preview.cpp) 通过正/反 180° 竖屏触控命中对齐校验，预览见 [表情总览](preview/head-gallery.png) · [常态](preview/head-neutral.png) · [开心](preview/head-happy.png) · [加速](preview/head-focused.png) · [晕眩](preview/head-dizzy.png) · [派对](preview/head-party.png) · [白底翻转](preview/head-light.png)。
