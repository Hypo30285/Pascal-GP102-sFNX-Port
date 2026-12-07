#!/usr/bin/env bash
# z420_qwen4_stack.sh — Start / Stop / Status lifecycle helper for Qwen4-35B-A3B Dual-Port Stack
#   :8099 = Raw sFNX + DFlash2 Race Server (131K ctx, 32K thinking, think_temperature=0.6)
#   :8098 = Pure C11 DevVault v3.3 Day-to-Day Grounding + Ontology/Syntax Proxy
set -euo pipefail

REPO="/mnt/storage_8tb_linux/python_projects/sfnx-qwen4-35b"
PY="/mnt/storage_8tb_linux/python_projects/venvs/gbench/bin/python"
CFG="$REPO/serve/sfnx-qwen4-35b-dflash2-z420.json"
RACE_LOG="/tmp/z420_qwen4_8099.log"
PROXY_BIN="$REPO/bin/z420_devvault_proxy"
PROXY_LOG="/tmp/z420_qwen4_8098.log"

probe_port() {
    local port="$1"
    env -u http_proxy -u https_proxy -u HTTP_PROXY -u HTTPS_PROXY -u all_proxy -u ALL_PROXY \
        curl -fsS --max-time 1 "http://127.0.0.1:${port}/health" >/dev/null 2>&1
}

is_race_proc_up() {
    pgrep -f "sfnx-qwen4-35b-dflash2-z420.json" >/dev/null 2>&1 || \
    pgrep -f "Qwen4-35B-A3B-Uncensored-Q8_0-Z420" >/dev/null 2>&1
}

is_proxy_proc_up() {
    pgrep -f "z420_devvault_proxy.*--port 8098" >/dev/null 2>&1 || \
    probe_port 8098
}

cmd="${1:-status}"

case "$cmd" in
    status)
        r_st="down"
        p_st="down"
        if probe_port 8099; then r_st="ready"; elif is_race_proc_up; then r_st="loading"; fi
        if probe_port 8098; then p_st="ready"; elif is_proxy_proc_up; then p_st="loading"; fi
        echo "race_8099=${r_st} proxy_8098=${p_st}"
        ;;

    start)
        if ! probe_port 8099 && ! is_race_proc_up; then
            # Guard against accidental VRAM OOM if another 20+ GB server holds GPU 0
            g0_used="$(nvidia-smi -i 0 --query-gpu=memory.used --format=csv,noheader,nounits 2>/dev/null | head -n1 | tr -d ' ')"
            if [[ -n "$g0_used" && "$g0_used" -gt 6000 ]]; then
                echo "ERROR: GPU 0 already using ${g0_used} MiB VRAM (stop Bob :8080 or other GPU server first)." >&2
                exit 2
            fi
            (
                cd "$REPO"
                nohup env -u http_proxy -u https_proxy -u HTTP_PROXY -u HTTPS_PROXY -u all_proxy -u ALL_PROXY -u no_proxy -u NO_PROXY \
                    HF_HOME=/mnt/storage_8tb_linux/downloads/hf_cache \
                    "$PY" -u -m front.server --engine sfnx --config "$CFG" \
                    >"$RACE_LOG" 2>&1 </dev/null &
            )
        fi
        if ! probe_port 8098 && ! is_proxy_proc_up; then
            if [[ -x "$PROXY_BIN" ]]; then
                nohup env -u http_proxy -u https_proxy -u HTTP_PROXY -u HTTPS_PROXY -u all_proxy -u ALL_PROXY -u no_proxy -u NO_PROXY \
                    "$PROXY_BIN" --port 8098 --upstream-port 8099 \
                    >"$PROXY_LOG" 2>&1 </dev/null &
            fi
        fi
        echo "Started Qwen4-35B Dual-Port Stack (:8099 Race + :8098 DevVault Proxy)."
        ;;

    stop)
        pkill -f "z420_devvault_proxy.*--port 8098" 2>/dev/null || true
        pkill -f "front.server.*sfnx-qwen4-35b-dflash2-z420.json" 2>/dev/null || true
        pkill -f "bin/sfnx --serve.*Qwen4-35B-A3B-Uncensored-Q8_0-Z420" 2>/dev/null || true
        echo "Stopped Qwen4-35B Dual-Port Stack (:8098 + :8099) and freed Dual-P6000 VRAM."
        ;;

    *)
        echo "Usage: $0 {start|stop|status}" >&2
        exit 1
        ;;
esac
