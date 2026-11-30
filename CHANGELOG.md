# Changelog — Pier (OpenPak PS3 emulator, fork of RPCS3)

Only OpenPak's changes are listed; everything else is upstream RPCS3. `git log` stays the
source of truth. `nightly` is a rolling pre-release.

## v0.0.45 — 2026-11-30

- RSX/Vulkan: disable descriptor update-after-bind on legacy NVIDIA GPUs (Kepler..Pascal), fixing Quadro P1000 PSN OSK `Xid 31` / `VK_ERROR_DEVICE_LOST`; fix UBO windowing/descriptor cache and abort cleanly with `VK_EXT_device_fault` on device loss
- RSX & VSH stability: survive VSH poisoned `surface_dma` (`0xcafe011f`), keep `cellSaveData` on HLE when `libsysutil` is LLE, carry `tv_usec >= 1 s` in `sys_net` timeouts, add `PIER_PPU_TRACE`
- Upstream RPCS3 picks: P2P socket buffering/deadlock fixes, NP signaling/lookup fixes, RSX packet resume and depth-stencil clear fix, `futex_waitv` `EPERM` handling, `cellSaveData` flags, Linux `CAN_OVERCOMMIT` fix

## v0.0.44 — 2026-11-04

- OpenPak boot path: OpenPak DNS to the primary box, np-account terminates the firmware TLS
- README for the fork; upstream merged as it moves (last 2026-10-24)

## v0.0.43 — 2026-10-01

- Last release before the OpenPak work; tags follow upstream RPCS3 numbering
