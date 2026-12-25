#!/bin/sh
set -eu
cd "$(dirname "$0")"
src=libvterm-0.3.3
echo "09156f43dd2128bd347cbeebe50d9a571d32c64e0cf18d211197946aff7226e0  $src.tar.gz" | sha256sum -c -
tar -xmf "$src.tar.gz"
cc -std=gnu99 -O2 -fPIC -shared -I"$src/include" -I"$src/src" \
   mini_vt.c "$src"/src/*.c -Wl,-z,defs -o mini_vt.so.tmp
mv mini_vt.so.tmp mini_vt.so
