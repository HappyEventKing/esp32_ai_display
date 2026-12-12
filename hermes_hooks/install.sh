#!/bin/sh
set -eu

# Copy the hook into a Hermes data directory. This script does not edit
# config.yaml or .env; review and merge config.example.yaml separately.
data_dir=${1:-${HERMES_DATA_DIR:-$HOME/.hermes}}
hook_dir="$data_dir/hermes-hooks"
mkdir -p "$hook_dir"
install -m 0755 "$(dirname "$0")/esp32_emotion_hook.py" "$hook_dir/esp32_emotion_hook.py"
printf 'Installed %s\n' "$hook_dir/esp32_emotion_hook.py"
printf 'Next: set AI_DISPLAY_MQTT_* in %s/.env and merge config.example.yaml into config.yaml.\n' "$data_dir"
