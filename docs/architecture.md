# 实现与联调

## Sticky

基于 Seeed 官方 ESP-IDF Dashboard 的 `board`、`sticky_display`、`Canvas`、GT911、PDM、按键组件和电量计。官方源码基线为 `53b67d8536bb187f5a456912ef1a6912155e01d3`。保留面板自动探测和触控方向换算，应用层接收触点按下、保持和松手。AI 键按下和释放接入麦克风会话，取消 Dashboard 的长按深度睡眠入口。

控制任务统一调度触控、BLE 和语音结果，刷新由独立任务处理。页面切换使用黑白全刷，同页状态变更使用黑白局刷，连续局刷由官方驱动决定何时升为全刷。STOP 使排队中的旧输入失效，主动终止语音会话和续期。屏幕刷新期间控制任务仍可发送 STOP。

## 小车

复用既有电机、PID、编码器、IMU 校准、舵机角度与动作序列。COM36 是量产版，采用 M1 IN2 GPIO3 和 IMU 加热 GPIO39，保留该车的 M1/J8 左轮、M2/J9 右轮映射。发布会旧板使用 M1 IN2 GPIO39 和 IMU 加热 GPIO3，可用 `idf.py -D STICKY_ROBOT_PROFILE=showcase build` 构建。上电只初始化舵机通道，首次动作或 Home 才输出 PWM。动作任务继续使用原有可取消实现，增加原任务结束状态供 BLE 回报。V1 STOP 取消舞蹈时保持手臂当前位置。传统 BLE 客户端和 USB Shell 保留原兼容入口。

官方 BLE Control 与 BLE Skill 示例提供相同的服务和特征。Web Remote 的底盘控制和路径流程供未来绘图模式参考；直连 Demo 使用本车发布会工程的动作与标定。

## 离线语音

ESP-SR 2.2.0 MultiNet6 中文模型。在 Sticky 上将 16 kHz、16-bit 单声道 PCM 录至 PSRAM，最多保留 3 秒，松开后匹配已注册命令。提示音在采样前播放，识别前去除直流分量并过滤近似静音片段。BLE 与音频分别由独立任务处理。分区表预留 4 MiB 应用分区和 6 MiB 模型分区。英文可选用 ESP-SR 英文模型和对应命令映射。录音只放在易失内存。[ESP-SR 2.2.0](https://components.espressif.com/components/espressif/esp-sr/versions/2.2.0/readme)

## 验收顺序

1. 记录双端启动版本、分区及 BLE 名称。上电观察车轮和手臂静止。
2. 架空测试低速短时前进、后退和显式停止。中断续期后观察停车，车轮方向现场确认。
3. 用 Sticky 依次测试触控方向、滑出与松手、任意页 STOP 和实体键翻页。刷新过程中重复测试 STOP。
4. 请求挥手并观察独立的受理与结束反馈。测试 IMU 相关动作前确认校准；测试舞蹈中途 STOP 时观察手臂保持。
5. 测试断连停车、无动作重连、空白语音、中文命令，以及按住 AI 键超过旧休眠阈值。

`tools/protocol_test.c` 以主机时钟和动作替身验证真实协议处理器，覆盖输入范围、续期、顺序、停止、断连和动作终态。`tools/bench_ble.py` 使用 Windows BLE 检查真车 GATT 回执，可选择架空后的短时运动检查。

V1 实机通过后，再考虑用本地 ASR 与意图解析产生受限动作序列。接口可从 `[{"id": 8}, {"id": 1}]` 起步，复用本项目动作 ID 和调度约束。绘图路径也安排在 V1 验收之后。
