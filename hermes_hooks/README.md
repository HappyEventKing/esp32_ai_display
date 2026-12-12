# Hermes MQTT 表情钩子

这个目录实现 Hermes v1.0.0 的 Shell hooks 适配器。它只接收 Hermes 生命周期事件，直接向 ESP32 屏幕的 MQTT 主题发布表情命令；不提供 Hermes 工具，不启动常驻桥接服务，也不使用 HTTP。

## 配置

把 `esp32_emotion_hook.py` 复制到 Hermes 容器的数据目录，例如：

```text
/DATA/AppData/hermes/hermes-hooks/esp32_emotion_hook.py
```

然后在 Hermes 容器的 `.env` 中设置：

```dotenv
AI_DISPLAY_MQTT_HOST=你的 MQTT Broker 地址
AI_DISPLAY_MQTT_PORT=1883
AI_DISPLAY_MQTT_USERNAME=（NanoMQ 用户名）
AI_DISPLAY_MQTT_PASSWORD=（NanoMQ 密码）
AI_DISPLAY_MQTT_PREFIX=ai_display/eyes01
AI_DISPLAY_MQTT_TIMEOUT=1.5
```

凭据只放在服务器的 `.env`，不要提交到 Git。设备网页中的 MQTT 用户名、密码和主题前缀必须与这里对应。公开仓库不包含任何实际 Broker 地址或凭据。

把 `config.example.yaml` 的内容合并到 Hermes 的 `config.yaml`。示例包含 `hooks_auto_accept: true`，适合已经审核过这些固定命令的非交互 Docker Gateway；如果保留默认的首次授权机制，则需先用 `hermes hooks test` 完成授权。Hermes 会把事件 JSON 写入脚本 stdin。钩子使用 `shell=False` 方式启动，因此不要把整段命令写成 shell 管道。

## 事件映射

| Hermes 事件 | 屏幕主题 | Payload |
|---|---|---|
| `pre_llm_call` | `set/state` | `thinking` |
| `on_tool_start` | `set/intensity` + `set/expression` | `55` + `curiosity` |
| `post_tool_call` | `set/intensity` + `set/expression` | `40` + `relief` |
| `on_human_input_request` | `set/state` | `listening` |
| `on_human_input_resolved` | `set/state` | `thinking` |
| `pre_approval_request` | `set/intensity` + `set/expression` | `60` + `confusion` |
| `post_approval_response` | `set/state` | `thinking` |
| `post_llm_call` | `set/intensity` + `set/expression` | `35` + `joy` |
| `api_request_error` | `set/intensity` + `set/expression` | `70` + `sadness` |
| `on_session_end` | `set/state` | `auto` |

`on_stream_delta`、各种 `transform_*`、Kanban、技能维护和子智能体事件没有接入，避免高频动画重启或显示与用户对话无关的后台活动。

## 测试

不连接 Broker，使用模拟事件：

```sh
printf '%s\n' '{"hook_event_name":"pre_llm_call"}' \\
  | python3 esp32_emotion_hook.py --dry-run
```

脚本遇到未知事件、坏 JSON、网络超时或 MQTT 拒绝时都会记录警告并返回 0，不阻塞 Hermes 对话。真实测试前，应先确认 NanoMQ 允许该账号发布 `<prefix>/set/#`。

