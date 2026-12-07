# Learning: Qwen4-35B-A3B Split-Q8S MoE Kernel Optimization, Stage 7 Benchmarks & :8098 Day-to-Day Proxy Eval (HP Z420)

- **Date:** 2026-12-07
- **Repo:** `/mnt/storage_8tb_linux/python_projects/sfnx-qwen4-35b` (branch `qwen4-35b-dflash2`, base `05b8e45`)
- **Hardware:** Dual Quadro P6000 `24 GB` (`GP102 sm_61`, `200W/200W`, `73-76C`, EDAC `CE=0`) + Xeon E5-2697 v2 (`AVX1+F16C`, `0` AVX2/FMA/BMI2) + Samsung SSD 9100 PRO 2TB + 8 TB HDD mirror.

## 1. Zero-Extra-VRAM Split-Q8S MoE Kernel Breakthrough (`src/moe_q8s.cuh`)
- **Root Cause:** Unsplit 34-byte `block_q8_0` routed experts hit `moe.cuh`'s generic fallback (`+6.2-9.1 ms/row`, `93.9 tok/s` `DFlash2` ceiling, 40 stream fork/joins because `sh_in` skipped `T_Q8_0`).
- **Fix:** Pack each expert in-place inside its exact byte stride as `[int8_t q[nrows][ncols] | uint16_t d[nrows][ncols/32]]` (`0` extra VRAM, `DW::q8_split` fits in existing 4B struct padding), dispatch `k_moe_gu_q8s` (32 lanes/row, 4x 128B `int4` `__ldg` + `__dp4a` + fused `shexp_down_blocks`), `k_moe_down_q8s` (16 lanes/row = 1 single 256B `int4` load, 2 rows share 1 exact 32B scale sector, warp-shuffle reduction, zero `part[]` SMEM, `FNX_MOE_DN_PRE=13`), and coalesced `k_pf_moe_dp4a<Q8_0>` prefill.
- **Verification:** `ptxas -v`: `0 B` stack, `0 B` spill stores/loads (`48-57` regs); `bin/sfnx` fatbin: `targets=['sm_61']` only, `mma_ptx=0`, `f16x2_ptx=0`, `0` AVX2/FMA/BMI2; Layer-0 `ffn_out-0` (`W=4`): `cos=1.00000000`, `rrms=4.38e-6`, `max_abs=0.000031`.
- **Speedup:** `T=1` greedy `65.4 -> 85.8 tok/s` (`+31.2%`); `bench_step` `T=8` `62.06 -> 29.64 ms` (`2.09x`); `DFlash2` (`K=7, PCUM=0.45, FASTHEAD=64, 131K ctx`): **`ref/code1.bin` `93.9 -> 160.0 tok/s` (`1.70x`)**, **`ref/edit1.bin` `209.2 tok/s` (`881 tok/s` pp)**, **`ref/prose1.bin` `109.9 tok/s`**.

## 2. Sampling Discovery for Qwen4-35B-A3B (`think_temperature: 0.9 -> 0.6`)
- `Qwen3.8-27B`'s `think_temperature=0.9` caused `Qwen4-35B-A3B` (3B active MoE) to over-think (`21K-26K` tok) and miss `4/5` coding tasks.
- Controlled ablation (`T_think=0.6, pp=1.0, max_tokens=40960, budget=32768`) recovered `4/5` failed tasks and cut full `coding_eval_v1` wall time by `-28.1%` (`1,775s -> 1,276s`).

## 3. Stage 7 Benchmarks (`:8099` Race) & Day-to-Day (`:8098` Pure C11 Proxy)
- `coding_eval_v1` (`N=20`): `15/20 (75.0%) @ med tg 121.85 tok/s` (peak `160.6`, `pp 1013.7`, `1.78x` vs `27B`; all `20/20` solvable across runs).
- `AIME 2024` (`N=10`): **`9/10 (90.0%) @ med tg 155.85 tok/s`** (peak `187.8`, **`2.65x` vs `27B`**, `AIME24_62` won at `31,835` tok via 32K thinking).
- `LiveCodeBench v5_v6` (`N=30`): **`22/30 p@1 -> 26/30 r1 -> 27/30 (90.0%) @ med tg 145.4 tok/s`** (`10/10` Easy, `10/10` Med, `7/10` Hard, peak `198.1`, **`2.82x` vs `27B`**, `568K+` tok, `EDAC CE=0`).
- Day-to-Day `:8098` (`8` Z420 tasks): `med wall 91.3 tok/s` (peak `109.3`), `7/8` `OG` pass + live `OG-01` auto-repair on `D04` & syntax auto-repair on `D07`, `100%` syntax pass, real DevVault `[item_id=N]` citations, `~9.2/10` vs Frontier reference. Fixed missing `-march=ivybridge -mavx -msse4.2 -mf16c -mno-avx2 -mno-fma` flags in `tools/z420_proxy_core.h` C syntax gate (diagnosed live by Qwen4 on `D06`!) and flipped `Makefile` default `ARCH ?= 61`.
