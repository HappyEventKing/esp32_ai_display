# Hermes 表情钩子部署

本项目的 Hermes 接入只使用 Shell hooks 和 MQTT：Hermes 事件启动一次脚本，脚本把表情命令发布到 MQTT Broker，ESP32 固件订阅设备主题。项目不需要 Hermes 工具、HTTP Webhook 或常驻桥接服务。

## 部署步骤

1. 将 `hermes_hooks/esp32_emotion_hook.py` 复制到 Hermes 数据目录，例如容器内的 `/opt/data/hermes-hooks/`。
2. 在 Hermes `.env` 中设置 `AI_DISPLAY_MQTT_HOST`、`AI_DISPLAY_MQTT_PORT`、`AI_DISPLAY_MQTT_USERNAME`、`AI_DISPLAY_MQTT_PASSWORD` 和 `AI_DISPLAY_MQTT_PREFIX`。凭据只放在部署环境，不提交 Git。
3. 将 `hermes_hooks/config.example.yaml` 合并到 Hermes `config.yaml`，然后重启 Gateway。
4. 检查钩子：

   ```sh
   hermes hooks list
   hermes hooks test pre_llm_call
   hermes hooks doctor
   ```

5. 订阅设备的状态主题，确认屏幕在线并收到状态；再通过真实对话验证表情变化。

## 事件映射

当前脚本接入 10 个低频、用户可见的事件：

| 事件 | 表情或状态 |
|---|---|
| `pre_llm_call` | `thinking` |
| `on_tool_start` | `curiosity` |
| `post_tool_call` | `relief` |
| `on_human_input_request` | `listening` |
| `on_human_input_resolved` | `thinking` |
| `pre_approval_request` | `confusion` |
| `post_approval_response` | `thinking` |
| `post_llm_call` | `joy` |
| `api_request_error` | `sadness` |
| `on_session_end` | `auto` |

钩子连接失败时只记录警告并返回成功，不阻塞 Hermes。高频流式事件和数据转换事件没有接入，避免频繁重启动画。

## 安全与回滚

- 使用 MQTT 用户名和密码；不要把 `.env`、密码、服务器地址或 Docker 备份提交到仓库。
- 建议把 MQTT Broker 限制在可信局域网，并限制该账号只能发布设备命令主题、订阅设备状态主题。
- 修改前备份 Hermes 的 `config.yaml` 和 `.env`。回滚时恢复备份并重启 Gateway。
- 临时表情命令不使用 MQTT retained；设备自己的状态主题可以 retained。
