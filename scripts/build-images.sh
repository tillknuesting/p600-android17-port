#!/usr/bin/env bash
# Build Android 17 boot.img + system.img on the GCP build host.
# Usage: ./build-images.sh                       (runs remotely)
set -euo pipefail
VM="${VM:-dsh@aosp-build}"
KEY="${KEY:-$HOME/.ssh/google_compute_engine}"
ssh -i "$KEY" -o StrictHostKeyChecking=no "$VM" '
  cd ~/android/lineage
  export PATH=~/bin:$PATH
  source build/envsetup.sh
  breakfast n1awifi
  make bootimage systemimage -j24
  ls -l out/target/product/n1awifi/boot.img out/target/product/n1awifi/system.img
'
