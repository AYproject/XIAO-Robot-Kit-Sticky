# Sticky × XIAO Robot Kit

中文 | [English](README_EN.md)

![Sticky × XIAO Robot Kit 实机效果](docs/preview/sticky-robot-demo.jpg)

reTerminal Sticky 通过 BLE 直连发布会版机甲小车。Sticky 提供触控遥控、预设动作和按住 AI 键说中文命令三种入口。运行时由两台设备独立完成控制和识别。

| 工程 | 连线 | 编译环境 |
| --- | --- | --- |
| `sticky_controller` | 遥控端 Sticky USB，当前 `COM37` | ESP-IDF v5.4.4，ESP32-S3，32 MB Flash、8 MB PSRAM |
| `sticky_head` | 机甲头部 Sticky USB，当前 `COM38` | ESP-IDF v5.4.4，ESP32-S3，32 MB Flash、8 MB PSRAM |
| `robot_firmware` | XIAO USB，当前 `COM36` | ESP-IDF v6.0.2，ESP32-S3 Plus，16 MB Flash、8 MB PSRAM |

## 使用

1. 给 Sticky 和小车供电。Sticky 自动寻找 `XIAO-Robot-Kit-F0B2`，协议握手成功后显示 **Connected**。换车时先通过小车 USB Shell 执行 `btname show`，再在 Sticky 的 `idf.py menuconfig` → **Sticky Robot** 设置对应的完整名称。
2. **Remote** 中按住方向键驱动，松手或移出方向键范围即停车。直行三档为 70%、80%、90% PWM（转向 68%、75%、82%），默认低档。**Actions** 中点击动作卡片，底栏先显示 **Executing**，再显示小车反馈的执行结果。
3. 按住侧边 **AI** 键，听到短提示音后说一条命令，例如「挥手」「前进」或「停止」。松开进入识别。语音中的前进、后退、转向调用小车原有的定长预设；触控方向键提供持续控制。
4. 三页顶部右侧均提供 **STOP** 和 **Portrait / Landscape** 手动横竖屏切换按钮（默认 800 × 480 横屏，可切换为 480 × 800 竖屏）。切换前自动结束方向操控，切换后需重新按下方向键行驶。侧边上下键切换页面。首次动作测试应架空车轮，给舵机留出空间。落地测试前由现场人员确认环境。
5. **机甲头部 Sticky（`sticky_head`，COM38）**：竖屏装入小车前胸支架即可作为机器人面部显示器（默认 480 × 800 黑底白眼机甲面罩风格）。板载 6 轴 IMU 自动感知小车加速、左/右转向、旋转晕眩、跳舞晃动及拿起/撞击并联动表情与蜂鸣器拟声音效；支持摸额头（开心/爱心）、戳眼睛（惊讶/眨眼/生气）、轻点下巴（派对/墨镜）等触控互动；屏幕下方提供支架免遮挡的 `< / AUTO·LOCK / FLIP(180°) / >` 触控条，点击顶栏左侧可静音、顶栏右侧（或短按侧边 AI 键）可切换黑底/白底主题，侧边上下键也可切换表情。
6. **两台 Sticky 开关机**：**长按侧边下键（`DOWN`）3 秒**关机（遥控端关机前自动停车并断开 BLE；拔掉 USB 时彻底切断 3.3 V 电源轨，插着 USB 时进入深度睡眠并在后台保持电池充电）。**短按侧边中间 AI / OK 键**（约 0.5–1 秒）即可开机或从 USB 休眠唤醒；插入 USB-C 也会自动上电。

## 重建与烧录

分别激活表中对应版本的 ESP-IDF。Windows 如遇工程路径限制，将两个固件目录、`shared_protocol` 和 `tools` 一起复制到同一个无空格、纯英文父目录，再执行 `tools/build.ps1 -Firmware Robot` 或 `tools/build.ps1 -Firmware Sticky`。固件分别生成在各自的 `build` 目录。

- **Robot Kit**。发布会固件的分区表一致时使用 `idf.py -p COM36 app-flash`，只写 `factory` 应用分区。确认现场版本及分区布局，再选择烧录方式。
- **Sticky**。使用 `idf.py -p COM37 flash` 写入应用、分区表和 `model`。完整烧录必须包含语音模型。使用 `idf.py -p COM37 monitor` 查看启动及连接日志。
- 发布目录保留已构建固件和分区地址。使用带有 esptool 5.x 的 Python 运行 `tools/flash_demo.py robot --port COM36` 或 `tools/flash_demo.py sticky --port COM37 --baud 460800` 直接烧录。需要保留原始 Flash 时可加 `--backup-first`。基线启动日志、测试结果和烧录验证按设备记录在 `docs`。

更多内容见 [实机联调记录](docs/verification.md)、[架构与测试](docs/architecture.md)、[协议与动作表](shared_protocol/README.md)、[拍摄脚本](docs/demo-video.md) 和 [Wiki Application 初稿](docs/wiki-application.md)。

接续开发见 [横竖屏与 Remote 调速交接](docs/handoff.md)。
