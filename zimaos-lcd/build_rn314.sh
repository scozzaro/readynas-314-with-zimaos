#!/usr/bin/env bash
set -e
apt-get update && apt-get install -y --no-install-recommends build-essential bc flex bison libssl-dev libelf-dev dwarves xz-utils wget ca-certificates python3
mkdir -p /usr/src/kernel && cd /usr/src/kernel
if [ ! -d linux-6.18.9 ]; then
    [ ! -f linux-6.18.9.tar.xz ] && wget -q https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-6.18.9.tar.xz
    tar -xf linux-6.18.9.tar.xz
fi
cd /usr/src/kernel/linux-6.18.9
cp /work/zimaos-6.18.9.config .config
make olddefconfig
make -j"$(nproc)" modules_prepare
python3 /work/gen_symvers_run.py
cd /work/rn314_zimaos
make KDIR=/usr/src/kernel/linux-6.18.9
cp rn314.ko /work/rn314.ko
ls -lh /work/rn314.ko
