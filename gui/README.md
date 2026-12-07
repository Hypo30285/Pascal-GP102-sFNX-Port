# Qwen4-35B Standalone Native GUI (`qwen4-note`) & Z420 Agent Harness Bus

Native C++17 / GTK3 floating Studio Note GUI for **Qwen4-35B-A3B-Uncensored-Q8_0-Z420** (`:8098` Day-to-Day DevVault v3.3 Proxy + `:8099` Raw `sFNX + Split-Q8S + DFlash2`) with bidirectional inter-agent messaging to **Bob (`ornith-note` on `:8080`)** and shell/Python harnesses.

## Binaries & Launchers
- **Qwen4 GUI:** `/home/tom/.local/bin/qwen4-note` (`351 KB`, `-march=ivybridge -mno-avx2 -mno-fma`, `0` banned ISA ops, zero Node/Electron/libgtk-3-dev)
- **Bob GUI (Upgraded):** `/home/tom/.local/bin/ornith-note` (`415 KB`, symmetric `🔗 Harness Bus` tab + `@qwen4` shortcut + VRAM handoff guard; pre-upgrade backup at `~/.local/share/bob_ornith/backups/ornith-note.bak-2026-12-07`)
- **Harness Bus CLI:** `/home/tom/.local/bin/z420-agent-bus` (`143 KB`, `status | list | send | tail | clear | self-test`)
- **Desktop Launchers:** `/home/tom/Desktop/Qwen4-Z420.desktop` and `/home/tom/.local/share/applications/qwen4-z420.desktop`
- **Custom Icon:** `/home/tom/.local/share/icons/qwen4-z420.svg`
- **Stack Helper:** `/mnt/storage_8tb_linux/python_projects/sfnx-qwen4-35b/serve/z420_qwen4_stack.sh` (`start | stop | status`)

## Shared Harness Bus Protocol (`~/.local/share/z420_agent_bus/`)
- **`bus.jsonl`:** Append-only RFC-8259 JSONL message log synchronized by a dedicated POSIX sidecar lock (`bus.jsonl.lock`, never nested and never held across network/LLM/UI calls).
- **`agents/<id>.json`:** Atomic PID-checked presence heartbeats (`qwen4.json`, `bob.json`) showing whether each peer GUI is open, which port it targets, and whether `Auto-Reply` is enabled.
- **Envelope Fields:**
  ```json
  {
    "id": "msg_1796630400123_0001",
    "seq": 1,
    "ts": "2026-12-07 03:15:02",
    "epoch_ms": 1796630400123,
    "from": "qwen4",
    "to": "bob",
    "kind": "task",
    "thread_id": "thr_1796630400123_0001",
    "reply_to": "",
    "hop": 0,
    "max_hops": 4,
    "sender_model": "Qwen4-35B (:8098, 145.4 tok/s)",
    "body": "Review this Ivy Bridge Makefile flag set."
  }
  ```
- **Loop Prevention:** Every automated reply increments `hop = incoming.hop + 1` and stops cleanly when `hop >= max_hops` (`default 4`), posting a `system` notice.
- **VRAM Handoff Guard:** Dual-P6000 `Qwen4-35B` uses `~42.8 GiB` VRAM across GPU 0 + GPU 1, while `Bob` uses `~21.6 GiB` on GPU 0. Both GUIs can run side-by-side anytime; Bob refuses to OOM GPU 0 if Qwen4 holds VRAM, queueing bus messages cleanly for handoff. Inside `qwen4-note`, **`⚡ Live 2-Turn Relay`** talks to Bob `:8080` when online, or runs a live Dual-Role Relay (`Qwen4 :8098` Orchestrator ↔ `Qwen4 :8099` Reviewer) when Bob is parked.

## Build & Verification
```bash
cd /mnt/storage_8tb_linux/python_projects/sfnx-qwen4-35b/gui
make test test-live isa-check
```
