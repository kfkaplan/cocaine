#!/bin/sh
set -eu
cocaine=$1
root=$2
here=$(cd "$(dirname "$0")" && pwd)
[ -f "$root/usr/bin/python2.5" ] || exit 77
for arch in ppc i386; do
  for jit in 1 0; do
    actual=$(COCAINE_NO_VIEWER=1 COCAINE_JIT=$jit PYTHONDONTWRITEBYTECODE=1 \
      "$cocaine" --arch "$arch" --sysroot "$root" "$root/usr/bin/python2.5" \
      -c "$(cat "$here/guest/semaphore.py")")
    if [ "$actual" != "semaphore ok" ]; then
      echo "FAIL $arch semaphore (JIT $jit): $actual" >&2
      exit 1
    fi
  done
done
