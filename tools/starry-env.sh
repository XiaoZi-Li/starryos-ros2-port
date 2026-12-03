#!/usr/bin/env bash
# StarryOS riscv64 QEMU build environment
export PATH="$HOME/starry-work/toolchains/riscv64-linux-musl-cross/bin:$PATH"
# Work around rustc nightly-2026-02-25 ICE when rendering warnings.
export RUSTFLAGS="-A warnings"
