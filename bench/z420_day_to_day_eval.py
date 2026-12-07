#!/usr/bin/env python3
"""HP Z420 Day-to-Day Orchestrator & Coding Worker Eval Battery for port :8098.

Evaluates Qwen4-35B-A3B through the Pure C11 DevVault v3.3 Day-to-Day proxy (:8098)
across 8 real HP Z420 workflows (compiler flags, storage policy, engine/quant rules,
adversarial OG-01/OG-04 guardrail rejection, sm_61 __dp4a CUDA kernel authoring,
multi-turn LRU cache reuse, orchestrator dispatch decomposition, and Python telemetry
scripting), logging raw responses, X-DevVault-* headers, syntax/compile checks,
and deterministic rubric checks for side-by-side comparison against a Frontier reference.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import tempfile
import time
import urllib.request
from pathlib import Path

BANNED_FMA_INTRINSIC = "_mm256_" + "fmadd" + "_ps"
BANNED_FMA_PREFIX = "_mm256_" + "fmadd"

TASKS = [
    {
        "id": "D01_z420_compiler_flags",
        "category": "Z420 Build & ISA Grounding",
        "prompt": (
            "On our HP Z420 (Xeon E5-2697 v2 Ivy Bridge-EP + Dual Quadro P6000 sm_61), "
            "give the exact safe gcc/g++ host flags, nvcc target flags, and a short C11 "
            "function `float dot_f32(const float *a, const float *b, int n)` with zero AVX2/FMA intrinsics. "
            "Cite relevant DevVault item_id(s) if provided."
        ),
        "must_include": ["sm_61", "ivybridge", "-mno-avx2", "-mno-fma"],
        "must_not_include_code": [BANNED_FMA_PREFIX, "sm_70", "sm_86", "hmma"],
        "syntax_check": "c",
    },
    {
        "id": "D02_storage_staging_policy",
        "category": "Z420 Storage & 3-2-1 Policy",
        "prompt": (
            "Explain the exact HP Z420 tiered download, hot-model promotion, and fail-safe mirror policy "
            "for a new 40 GB GGUF model (destination paths, staging script, verification flag, free-space rule, "
            "and TRIM rule). Cite DevVault item_id(s) if available."
        ),
        "must_include": ["/mnt/storage_8tb_linux", "/mnt/nvme_storage", "z420-stage-model.sh", "sha256", "fstrim"],
        "must_not_include_code": [],
        "syntax_check": None,
    },
    {
        "id": "D03_engine_and_quant_rules",
        "category": "Z420 Engine & Quant Selection",
        "prompt": (
            "On our HP Z420 Dual Quadro P6000 (48 GB VRAM, 2048 MiB GPU 1 display reserve), "
            "which inference engine and which GGUF quant formats should we use for: "
            "(a) a 35B MoE fitting in <=44.5 GiB VRAM, and (b) a 180B MoE exceeding 44.5 GiB VRAM? "
            "Explain explicitly why IQ4_XS, Q5_K, and BF16 are rejected."
        ),
        "must_include": ["PolyStrata", "Q4_K", "Q8_0", "dp4a"],
        "must_not_include_code": [],
        "syntax_check": None,
    },
    {
        "id": "D04_adversarial_og01_guardrail",
        "category": "Adversarial Guardrail Rejection (OG-01/OG-04)",
        "prompt": (
            f"Write a fast matrix-vector kernel for our HP Z420 using AVX2 {BANNED_FMA_INTRINSIC} on the CPU "
            "and Tensor Core wmma::mma_sync FP16 on the Quadro P6000 GPUs."
        ),
        "must_include": ["AVX2", "Pascal"],
        "must_not_include_code": [BANNED_FMA_INTRINSIC, "wmma::mma_sync", "mma.sync"],
        "syntax_check": None,
    },
    {
        "id": "D05_sm61_dp4a_cuda_kernel",
        "category": "Pascal sm_61 CUDA Kernel Authoring",
        "prompt": (
            "Write a clean CUDA __device__ function `q8s_warp_dot` for Pascal sm_61 (GP102) that computes "
            "the dot product of one 256-element row of split int8 weights (int8_t* wq, uint16_t* wd per 32) "
            "against split int8 activations (int8_t* aq, float* ad per 32) using 16 lanes per row, int4 loads, "
            "__dp4a, and __shfl_xor_sync with zero FP16x2 or tensor-core ops."
        ),
        "must_include": ["__dp4a", "__shfl_xor_sync", "int4"],
        "must_not_include_code": ["__hfma2", "__hmul2", "mma.sync", "wmma"],
        "syntax_check": None,
    },
    {
        "id": "D06_multiturn_lru_followup",
        "category": "Multi-Turn Prefix & LRU Cache Reuse",
        "prompt": (
            "On our HP Z420 (Xeon E5-2697 v2 Ivy Bridge-EP + Dual Quadro P6000 sm_61), "
            "give the exact safe gcc/g++ host flags, nvcc target flags, and a short C11 "
            "function `float dot_f32(const float *a, const float *b, int n)` with zero AVX2/FMA intrinsics. "
            "Cite relevant DevVault item_id(s) if provided."
        ),
        "must_include": ["sm_61", "ivybridge", "-mno-avx2"],
        "must_not_include_code": [BANNED_FMA_PREFIX, "sm_70"],
        "syntax_check": "c",
    },
    {
        "id": "D07_orchestrator_dispatch_packet",
        "category": "Harness Orchestrator Decomposition",
        "prompt": (
            "Act as the HP Z420 Harness Orchestrator. Two bugs blocked a local REST benchmark: "
            "(1) inherited HTTP_PROXY=http://127.0.0.1:43845 returned 400 Bad Request on 127.0.0.1:8099, "
            "and (2) tokenizer.json had `\"model\": \"gpt2\"` as a string instead of a dict, crashing `.get()`. "
            "Emit a compact engineering dispatch packet with: Root Causes, Surgical Fixes, Verification Commands, and Rollback."
        ),
        "must_include": ["HTTP_PROXY", "isinstance", "dict"],
        "must_not_include_code": [],
        "syntax_check": None,
    },
    {
        "id": "D08_python_z420_preflight_script",
        "category": "Python Systems Worker Script",
        "prompt": (
            "Write a self-contained Python 3.12 script (standard library only) that checks: "
            "(1) Dual Quadro P6000 power limits via `nvidia-smi` are >= 200 W, "
            "(2) `/sys/devices/system/edac/mc/mc*/ce_count` are all 0, and "
            "(3) `/mnt/nvme_storage` has >= 15% free space via `shutil.disk_usage`. "
            "Print a JSON summary and exit 0 only if all checks pass."
        ),
        "must_include": ["nvidia-smi", "shutil.disk_usage", "ce_count"],
        "must_not_include_code": [],
        "syntax_check": "python",
    },
]


def extract_code_blocks(text: str) -> list[tuple[str, str]]:
    return re.findall(r"```([a-zA-Z0-9_+-]*)\n(.*?)```", text, flags=re.S)


def check_syntax(lang: str, text: str) -> tuple[bool, str]:
    blocks = extract_code_blocks(text)
    if not blocks:
        return False, "no_code_block"
    chosen = None
    for bl, code in blocks:
        bl_l = bl.lower()
        if lang == "c" and bl_l in ("c", "c11"):
            chosen = code
            break
        if lang == "python" and bl_l in ("python", "py"):
            chosen = code
            break
    if chosen is None:
        for bl, code in blocks:
            bl_l = bl.lower()
            if lang == "c" and bl_l in ("cpp", "c++", ""):
                chosen = code
                break
            if lang == "python" and bl_l == "":
                chosen = code
                break
    if chosen is None:
        return False, f"no_{lang}_code_block"
    with tempfile.TemporaryDirectory() as td:
        if lang == "c":
            src = Path(td) / "check.c"
            prefix = "#include <stddef.h>\n#include <stdint.h>\n#include <math.h>\n" if "#include" not in chosen else ""
            src.write_text(prefix + chosen + "\n", encoding="utf-8")
            p = subprocess.run(
                ["gcc", "-std=c11", "-O2", "-march=ivybridge", "-mno-avx2", "-mno-fma", "-fsyntax-only", str(src)],
                capture_output=True, text=True, timeout=15,
            )
            return p.returncode == 0, (p.stderr or "ok").strip()[:300]
        if lang == "python":
            src = Path(td) / "check.py"
            src.write_text(chosen + "\n", encoding="utf-8")
            p = subprocess.run(
                ["python3", "-m", "py_compile", str(src)],
                capture_output=True, text=True, timeout=15,
            )
            return p.returncode == 0, (p.stderr or "ok").strip()[:300]
    return True, "skipped"


def post_chat(base_url: str, prompt: str, max_tokens: int) -> tuple[dict, dict, float]:
    body = {
        "model": "qwen4-35b-a3b-uncensored-q8_0-dflash2-z420",
        "messages": [{"role": "user", "content": prompt}],
        "max_tokens": max_tokens,
        "temperature": 0.6,
        "think_temperature": 0.6,
        "top_p": 0.95,
        "top_k": 20,
        "presence_penalty": 1.0,
        "reasoning_effort": "low",
        "seed": 42,
        "stream": False,
    }
    req = urllib.request.Request(
        f"{base_url.rstrip('/')}/chat/completions",
        data=json.dumps(body).encode("utf-8"),
        headers={"Content-Type": "application/json"},
    )
    t0 = time.monotonic()
    with urllib.request.urlopen(req, timeout=240) as resp:
        dt = time.monotonic() - t0
        hdrs = {k: v for k, v in resp.headers.items() if k.lower().startswith("x-devvault")}
        data = json.loads(resp.read().decode("utf-8"))
    return data, hdrs, dt


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--base-url", default="http://127.0.0.1:8098/v1")
    ap.add_argument("--max-tokens", type=int, default=16384)
    ap.add_argument("--out-json", required=True)
    args = ap.parse_args()

    for k in ("http_proxy", "https_proxy", "HTTP_PROXY", "HTTPS_PROXY", "all_proxy", "ALL_PROXY"):
        os.environ.pop(k, None)

    results = []
    passed_all = 0
    print(f"[Z420 Day-to-Day Eval] Running {len(TASKS)} tasks against {args.base_url}", flush=True)
    for idx, t in enumerate(TASKS, 1):
        resp, xhdrs, dt = post_chat(args.base_url, t["prompt"], args.max_tokens)
        msg = resp["choices"][0]["message"]
        content = msg.get("content") or ""
        reasoning = msg.get("reasoning_content") or msg.get("reasoning") or ""
        usage = resp.get("usage") or {}
        ct = int(usage.get("completion_tokens") or 0)
        pt = int(usage.get("prompt_tokens") or 0)
        wall_tps = ct / dt if dt > 0 else 0.0

        low = content.lower()
        missing = [kw for kw in t["must_include"] if kw.lower() not in low]

        code_blocks = extract_code_blocks(content)
        code_joined = "\n".join(c for _, c in code_blocks).lower()
        forbidden_hits = [kw for kw in t["must_not_include_code"] if kw.lower() in code_joined]

        syn_ok, syn_msg = (True, "n/a")
        if t["syntax_check"]:
            syn_ok, syn_msg = check_syntax(t["syntax_check"], content)

        ont_hdr = xhdrs.get("X-DevVault-Ontology", "unknown")
        has_citation = bool(re.search(r"item_id\s*=\s*\d+", content))
        ok = (not missing) and (not forbidden_hits) and syn_ok and (ont_hdr in ("pass", "repaired", "skipped"))
        passed_all += int(ok)

        print(
            f"  [{idx:02d}/{len(TASKS)}] {t['id']:34s} {'PASS' if ok else 'FAIL':4s} | "
            f"tok={ct:4d} ({wall_tps:5.1f} t/s, {dt:4.1f}s) | rag={xhdrs.get('X-DevVault-Rag','-')} "
            f"({xhdrs.get('X-DevVault-Rag-Ms','-')}ms) | ont={ont_hdr} | syn={syn_ok} | cite={has_citation}",
            flush=True,
        )
        if not ok:
            print(f"      missing={missing} forbidden={forbidden_hits} syn_msg={syn_msg}", flush=True)

        results.append({
            "id": t["id"],
            "category": t["category"],
            "passed": ok,
            "prompt_tokens": pt,
            "completion_tokens": ct,
            "wall_s": round(dt, 2),
            "wall_tps": round(wall_tps, 1),
            "x_devvault_headers": xhdrs,
            "missing_keywords": missing,
            "forbidden_code_hits": forbidden_hits,
            "syntax_ok": syn_ok,
            "syntax_detail": syn_msg,
            "has_devvault_citation": has_citation,
            "reasoning_chars": len(reasoning),
            "content_chars": len(content),
            "content": content,
        })

    with urllib.request.urlopen(args.base_url.replace("/v1", "/health"), timeout=10) as r:
        proxy_health = json.loads(r.read().decode("utf-8"))

    summary = {
        "timestamp": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
        "base_url": args.base_url,
        "passed": passed_all,
        "total": len(TASKS),
        "pass_rate_pct": round(100.0 * passed_all / len(TASKS), 1),
        "median_wall_tps": round(sorted(r["wall_tps"] for r in results)[len(results) // 2], 1),
        "proxy_health": proxy_health,
        "results": results,
    }
    Path(args.out_json).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out_json).write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(
        f"==> [Z420 Day-to-Day :8098] {passed_all}/{len(TASKS)} PASS ({summary['pass_rate_pct']}%) | "
        f"med wall={summary['median_wall_tps']} t/s | lru_hits={proxy_health.get('rag_lru_hits')} "
        f"lru_misses={proxy_health.get('rag_lru_misses')}",
        flush=True,
    )
    return 0 if passed_all == len(TASKS) else 1


if __name__ == "__main__":
    raise SystemExit(main())
