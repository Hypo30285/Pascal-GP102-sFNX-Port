---
title: Qwen4-35B Stage 7 Port, ChatTemplate Fixes & Pure C11 DevVault 3.3 Day-to-Day Proxy
kind: decision
author: Tom & Antigravity
date: 2026-12-06
touches:
  - /mnt/storage_8tb_linux/python_projects/sfnx-qwen4-35b/front/frontend.py
  - /mnt/storage_8tb_linux/python_projects/sfnx-qwen4-35b/front/server.py
  - /mnt/storage_8tb_linux/python_projects/sfnx-qwen4-35b/serve/sfnx-qwen4-35b-dflash2-z420.json
  - /mnt/storage_8tb_linux/python_projects/sfnx-qwen4-35b/tools/z420_proxy_core.h
  - /mnt/storage_8tb_linux/python_projects/sfnx-qwen4-35b/tools/z420_devvault_proxy.c
  - /mnt/storage_8tb_linux/python_projects/sfnx-qwen4-35b/tools/z420_proxy_test.c
  - /mnt/storage_8tb_linux/python_projects/sfnx-qwen4-35b/Makefile
---

## Decided
1. **Qwen4 `ChatTemplate` & Tokenizer Fixes (`front/frontend.py`, `front/server.py`):**
   - Registered a no-op Jinja2 `_GenerationExtension` for HF `{% generation %}...{% endgeneration %}` assistant-mask tags so `data/tokenizer_qwen4/chat_template.jinja` compiles without `TemplateSyntaxError`.
   - Added template-probed `_effort_remap` (`"medium": "high"`) in `ChatTemplate.__init__` / `render()` because Qwen4's template only accepts `('xhigh', 'high', 'low', 'off')`, keeping Qwen3.8 (`front/chat_template.jinja`) untouched (`{}`).
   - Fixed `front/server.py:5253` eager dict evaluation (`meta.get("ignore_merges", meta.get("model", {}).get(...))`) when `data/tokenizer_qwen4/tokenizer.json` has `"model": "gpt2"` (string).

2. **Stage 7 Port & Endpoint Architecture (`:8099` Race vs `:8098` Day-to-Day):**
   - Ported `classify_reasoning_effort` (`reasoning_effort="auto"` -> `low/4K`, `medium/16K`, `high/24K+`), `Service.with_shared()`, `/v1/responses` auto-effort routing, `accuracy_harness.py` (no `maj@k`), and `livecodebench_eval.py` (default `:8099`) from `sfnx-sm61`.
   - **Port `8099`** = pure `bin/sfnx` Race server (`serve/sfnx-qwen4-35b-dflash2-z420.json`, 0 proxy overhead for speed & benchmarks).
   - **Port `8098`** = pure C11 (`103 KB`, `libc.so.6` only, `CLEAN_IVYBRIDGE_ISA`) `bin/z420_devvault_proxy -> 127.0.0.1:8099` for Day-to-Day Z420 Orchestrator/Worker use:
     - Prefix-cached `[Z420 REALITY & RULESET]` (`MEMORY_INDEX.md` + `z420_ontology.json`, `mtime`/`size` cached, byte-identical on Turn 2+ to preserve `sfnx` KV prefix cache).
     - Auto-triggered parallel DevVault 3.3 `search` (via `:8088` HTTP embedder, `OMP_NUM_THREADS=2`, `item_id` deduplicated) + `mistake-check` (`~27 ms`) + optional `personal_vault.db`, with 64-slot `(query, db_mtime)` LRU cache (`0.03 ms` hit).
     - Non-streaming post-generation DevVault `ontology-eval --stdin-json --no-audit` + static syntax gate (`ast.parse`/`compile`, `gcc -fsyntax-only`, `g++ -fsyntax-only`) with up to 1 automatic repair round.

## Ruled Out
- **Legacy `/home/tom/projects/Local AI Harness/scripts/flint_devvault_bridge.py`:** Missing `:8088` HTTP embedder env vars, missing `mistake-check` & `ontology-eval`, emits duplicate `item_id` chunks sequentially across vaults, injects `llama-server`-only flags (`dynatemp_*`, `repeat_penalty`), and uses Python proxy overhead instead of a small native C11 binary.
