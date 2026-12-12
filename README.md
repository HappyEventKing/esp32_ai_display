# ESP32 AI 交互屏

ESP32-S3 + 4.3 寸 RGB 触摸屏的交互显示固件。当前为卡通角色的实机原型，支持满屏脸、双眼、独立嘴巴、鼻子和单耳、情绪动画、强度及 MQTT / HA 控制。显示和触摸驱动来自白色面板实测工程；新造型和性能需继续实机调优。

## 硬件和构建

当前硬件为 16 MB Flash、8 MB 八线 PSRAM，480×272 RGB565，FT7511 触摸；应用分区为 3 MB，保留 NVS 与 PHY 的原有地址。屏幕使用 9 MHz 像素时钟，理论扫描频率约 59.94 Hz。GPIO 和时序继承 `esp32_rgb_panel_test/official_rgb_example`。白色面板的背光升压采样电阻已由用户从 10 Ω 更改为 51 Ω；不同面板请先核对规格和供电。

使用 ESP-IDF 5.5.5：

```sh
source ~/.espressif/tools/activate_idf_v5.5.5.sh
idf.py menuconfig   # 可选设置默认样式
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

## 网页配网

首次上电后，串口会显示设备生成的 WPA2 热点 `AI-EYES-xxxxxx` 及密码。连接热点并打开 `http://192.168.4.1/`，先填写并保存 MQTT，再输入 2.4 GHz Wi-Fi 并连接，最后重启使 MQTT 设置生效。页面可配置设备名称、默认配色、HA MQTT 发现开关和发现前缀；保存 MQTT 表单时，密码留空会沿用已保存凭据，勾选清除认证才会删除。修改后重启生效。设备网络 IP 显示在串口日志中，也可从路由器查询。

成功联网约 15 秒后热点关闭；Wi-Fi 断开约 60 秒重新打开。Wi-Fi 凭据只有成功连接后才保存，失败时尝试恢复旧配置。配置及随机热点密码保存在独立 NVS 命名空间中；NVS 初始化失败不会自动擦除。网页不会返回密码。更换 Wi-Fi 和 MQTT 可从家庭网络上的设备网页操作；网页不提供登录和 HTTPS，MQTT 使用明文 `mqtt://`，仅适合可信局域网，不要暴露到公网。请保护设备和串口日志。

MQTT 设置生效前、Wi-Fi 离线或 Broker 不可用时，眼睛和触摸跟随仍可工作。HA 自动发现发布 `select`（配色与运行状态）、四个表情按钮、触摸二值传感器及 X/Y 坐标传感器，实体关联为一个设备。HA 的 MQTT 发现前缀默认是 `homeassistant`，应与 HA MQTT 集成配置相同。关闭发现会清除本设备在该前缀下发布的发现配置；改用另一个发现前缀时，需在 HA 手动清理旧设备。固件支持的硬件参数继承原测试项目；联网性能和配网页面需实机验证。`sdkconfig` 和构建产物被 Git 忽略。

## MQTT 接口

供 Hermes 生命周期钩子使用的 MQTT 接入说明见 [智能体 MQTT 接口](docs/AGENT_MQTT.md)；直接发布脚本位于 [`hermes_hooks/`](hermes_hooks/)。

Hermes 钩子的部署和回滚说明见 [Hermes 表情钩子部署](docs/HERMES_HOOK_DEPLOYMENT.md)。生产环境的升级审计、备份和凭据不属于公开仓库内容。

默认主题前缀为 `ai_display/eyes01`，每台设备需使用不同前缀；实际部署时在设备网页中配置。下面主题中的 `<prefix>` 替换为配置值。使用 UTF-8 纯文本指令，名称区分大小写；未知指令忽略。可用任何 MQTT 客户端或 HA 自动化发送。

| 主题 | 方向 | 内容 |
|---|---|---|
| `<prefix>/set/state` | 接收 | `auto`、`idle`、`listening`、`thinking`、`speaking` |
| `<prefix>/set/expression` | 接收 | `neutral`、`curious`、`happy`、`surprised`、`sleepy`、`sad`、`angry`、`love`、`confused`、`excited`、`listening`、`thinking`、`speaking`、`clear` |
| `<prefix>/set/intensity` | 接收 | 整数 `0`–`100`，运行时动作强度；默认 `75` |
| `<prefix>/state/intensity` | 发布 | 当前动作强度，保留消息 |
| `<prefix>/set/style` | 接收 | `ocean`、`amber`、`rose`、`mono` |
| `<prefix>/set/layout` | 接收 | `eyes`、`nose`、`eyes_nose`、`mouth`、`eyes_mouth`、`nose_mouth`、`face`、`ears`、`eyes_ears`、`nose_ears`、`eyes_nose_ears`、`mouth_ears`、`eyes_mouth_ears`、`nose_mouth_ears`、`full` |
| `<prefix>/state/layout` | 发布 | 当前部件布局 |
| `<prefix>/event/touch` | 发布 | `{"pressed":true,"x":240,"y":136}`；按下、松开及按住时约每 200 ms 发布 |
| `<prefix>/availability` | 发布 | `online` / `offline`，保留消息和遗嘱 |

新版还支持 `joy`、`laughter`、`affection`、`shame`、`relief`、`sadness`、`teary`、`crying`、`sobbing`、`wailing`、`anger`、`curiosity`、`surprise`、`fear`、`disgust`、`confusion`、`sleepiness`；旧名称仍可用。HA 新增表情选择和强度滑杆。表情持续约 4.2 秒后恢复状态，`clear` 立即清除；状态保持到下次设置，`auto` 恢复自动轮换。配色和布局运行时切换；网页可保存默认配色与布局，重启后恢复。当前 `eyes`、`mouth`、`nose`、`ears` 分别对应独立造型；其余旧组合名称暂映射为完整脸，不代表任意组合已实现。HA 可选择配色、布局、状态并调用 10 种情绪按钮。当前多个调用者按消息到达顺序覆盖，尚无优先级或状态超时；触摸事件是实时事件，不离线补发，坐标是原始屏幕坐标。建议不要对临时表情发送 retained 消息。MQTT 断开时动画和触摸跟随仍独立运行。

触摸按下时临时显示惊讶，松开恢复原表情；双眼同时朝触点移动。MQTT 重连时重新发布当前状态，强度为运行时设置，重启后恢复 75%。首版角色动作、配色和 4.3 寸屏幕观感仍需实机调优。

## 版本管理

Git tag 使用 `v主版本.次版本.修订号`。构建版本以 Git describe 为基础，tag 后增加提交数和短哈希，有未提交的已跟踪变更时加 `-dirty`。Git 版本变化后先执行 `idf.py reconfigure` 再构建，固件构建后请记录 Git 状态与版本；构建产物和真实凭据不入库。

## 后续方向

后续重点是根据 Hermes 钩子事件继续调优动作幅度、情绪颜色、触摸反馈和 MQTT 状态确认。设备网页配置、HA 自动发现和触摸驱动属于设备基础能力；Hermes 表情控制统一走 Shell hooks 直接 MQTT 发布。
