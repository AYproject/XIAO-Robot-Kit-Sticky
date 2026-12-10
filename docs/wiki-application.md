# 用 reTerminal Sticky 控制 XIAO Robot Kit

把 Sticky 的电子纸、触控和 AI 按键组合成一个 BLE 直连遥控器。触控提供按住移动和一键动作，离线中文命令调用同一套动作调度。演示使用机甲小车发布会版的电机和手臂预设。

## 准备

- 一台 reTerminal Sticky、一套 XIAO Robot Kit 机甲小车、两根数据 USB 线。
- Sticky 端使用 ESP-IDF v5.4.4，Robot Kit 端使用 ESP-IDF v6.0.2。
- 先确认目标小车的 BLE 名称，用 `btname show` 读取。Sticky 在首次编译前可通过 **Sticky Robot** 菜单设定目标名称。

按项目 README 分别构建和烧录。Sticky 固件包含模型分区，Robot Kit 需使用带命令超时与执行反馈的版本。两台设备启动后，等待 Sticky 显示 **Connected**。

## 三种控制方式

**Remote** 提供四个方向、三档速度和常用动作。保持手指在方向按键范围内，松开时停车。**Actions** 调用已经编排好的挥手、握手、问候、收臂、旋转和舞蹈。**Voice** 使用侧边 AI 键录音。听到蜂鸣器后说「挥手」「前进」或「停止」，松开后 Sticky 识别并通过 BLE 发送指令。

第一次测试时架空车轮，并给手臂留出空间。STOP 位于每页右上角。活动中的方向控制如果失去续期会自动停车，断连也会终止动作。

## 扩展

只在动作表中注册小车现有能力。增加中文命令时，先在 MultiNet 命令表登记拼音短语，再把动作 ID 映射到固件现有的动作接口。欲了解设备驱动和刷新方式，请参考 Seeed 官方文档。[Sticky ESP-IDF 开发基础](https://www.seeedstudio.com/sticky/docs/zh/device-guide/esp-basics/) · [Robot Kit AI-Assisted Development](https://wiki.seeedstudio.com/xiao_robot_kit_ai_assisted_development/)
