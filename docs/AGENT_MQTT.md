# 智能体接入：当前 MQTT 接口

本说明对应当前固件的已实现 MQTT 功能。`EMOTION_SYSTEM_PROPOSAL.md` 中的 v2 协议仍是设计，不可按已实现调用。设备网页用于配置，并非表情控制 API。

## 连接

- Broker：部署环境中的 MQTT Broker（默认端口 1883；NanoMQ 或其他 MQTT 3.1.1 Broker）。请在实际部署配置中填写地址。
- 本设备主题前缀：`ai_display/eyes01`，可在设备网页修改。
- Broker 需要认证，用户名和密码从智能体运行环境的安全配置获取；不要写入文档或代码。智能体需要访问 Broker 的网络权限和对应主题的发布、订阅权限。
- 所有命令的 payload 是区分大小写的 UTF-8 纯文本，不是 JSON。命令不要设置 retain，尤其是临时表情。

## 发布命令

以下 `<prefix>` 替换为上面的主题前缀。

| 主题 | 可用 payload | 作用 |
| --- | --- | --- |
| `<prefix>/set/state` | `auto`、`idle`、`listening`、`thinking`、`speaking` | 持续运行状态；结束说话后显式发送 `auto` 或其他状态 |
| `<prefix>/set/expression` | 见下方表情列表或 `clear` | 临时表情，约 4.2 秒后恢复运行状态；`clear` 立即清除 |
| `<prefix>/set/intensity` | `0` 到 `100` 的整数文本 | 动作强度，默认 75，重启恢复默认 |
| `<prefix>/set/style` | `ocean`、`amber`、`rose`、`mono` | 配色 |
| `<prefix>/set/layout` | `face`、`eyes`、`mouth`、`nose`、`ears` | 完整脸、双眼、独立嘴、鼻子、单耳造型 |

表情：`neutral`、`joy`、`laughter`、`affection`、`shame`、`relief`、`sadness`、`teary`、`crying`、`sobbing`、`wailing`、`anger`、`curiosity`、`surprise`、`fear`、`disgust`、`confusion`、`sleepiness`、`listening`、`thinking`、`speaking`。兼容别名：`happy`、`excited`、`love`、`sad`、`angry`、`curious`、`surprised`、`sleepy`、`confused`。

旧组合布局名称目前映射为完整脸，并非真正的组合布局。情绪颜色也可能覆盖基础配色。触摸按住时会临时显示惊讶并影响眼睛方向。

## 订阅与反馈

订阅 `<prefix>/availability` 获取 `online` / `offline`；订阅 `<prefix>/state/+` 获取 `style`、`layout`、`mode`、`expression`、`intensity` 的当前文本值，状态消息为 retained。`state/mode` 对应命令 `set/state`。表达式到期后状态变为 `clear`；自动轮换或触摸导致的实际画面变化不会完整反映在这些主题中。

订阅 `<prefix>/event/touch` 接收实时 JSON，例如 `{"pressed":true,"x":240,"y":136}`。按下、松开和按住时约每 200 ms 上报；事件不保留、不离线补发。坐标为原始屏幕坐标，触摸事件端到端还需实机验证。

状态回报不能证明屏幕物理显示正常，也没有按命令 ID 匹配的执行确认。未知值被忽略；队列繁忙可能丢命令。多个调用方按到达顺序覆盖，没有优先级、租约或状态超时。MQTT 送达 Broker 不等于设备执行成功。

## 调用示例

智能体开始语音输出时，向 `ai_display/eyes01/set/state` 发布 `speaking`；播放完成后发布 `auto`。希望强烈大哭时，依次向 `ai_display/eyes01/set/intensity` 发布 `90`，再向 `ai_display/eyes01/set/expression` 发布 `wailing`。设置强度和表情是两条独立消息，不是原子操作。需要持续超过 4.2 秒的表情，目前只能由调用方周期性重发；务必在结束时停止重发并视需要发送 `clear`。

## Hermes 钩子接入

本项目提供 `hermes_hooks/esp32_emotion_hook.py`，供 Hermes v1.0.0 Shell hooks 直接发布 MQTT。它不是 Hermes 工具，也不启动常驻服务；每个事件启动一次脚本，脚本从 stdin 读取 Hermes JSON 后发布对应主题。

脚本只接入这些稳定事件：`pre_llm_call`、`on_tool_start`、`post_tool_call`、`on_human_input_request`、`on_human_input_resolved`、`pre_approval_request`、`post_approval_response`、`post_llm_call`、`api_request_error` 和 `on_session_end`。事件映射和 Hermes 配置示例见 [`hermes_hooks/README.md`](../hermes_hooks/README.md) 与 [`hermes_hooks/config.example.yaml`](../hermes_hooks/config.example.yaml)。

Hermes 容器的 `.env` 只保存 MQTT 主机、用户名和密码；真实凭据不得提交 Git。钩子连接失败时会记录警告并返回成功，不会阻塞 Hermes 对话。命令不使用 retain，设备的 `state/+` 主题负责发布实际状态。
