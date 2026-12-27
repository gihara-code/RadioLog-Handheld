#!/bin/bash
# FAT16 de verdade em loop (R1-03): exclusao depois de o kernel descartar os
# inodes e varredura depois de remontar. Manual, como root, depois do build:
#   sudo tests/fat_check.sh build-host
set -euo pipefail
build=$(cd "${1:-build-host}" && pwd)
tmp=$(mktemp -d /tmp/radiolog-fat-XXXXXX)
trap 'umount "$tmp/mnt" 2>/dev/null || true; rm -rf "$tmp"' EXIT
mkdir "$tmp/mnt"
# FAT16 de 64 MiB: 512 B por setor, 4 setores por cluster, 2 FATs.
python3 -I - "$tmp/fat.img" <<'PY'
import struct, sys
sectors, spf = 131072, 128
boot = bytearray(512)
boot[0:11] = b'\xeb\x3c\x90RADIOLOG'
struct.pack_into('<HBHBHHBHHHII', boot, 11, 512, 4, 1, 2, 512, 0, 0xf8, spf, 32, 64, 0, sectors)
struct.pack_into('<BBBI11s8s', boot, 36, 0x80, 0, 0x29, 0x524c4f47, b'RADIOLOG   ', b'FAT16   ')
boot[510:512] = b'\x55\xaa'
with open(sys.argv[1], 'wb') as f:
    f.truncate(sectors * 512)
    f.write(boot)
    for copy in range(2):
        f.seek((1 + copy * spf) * 512)
        f.write(b'\xf8\xff\xff\xff')
PY
export RADIOLOG_FAT_IMG="$tmp/fat.img" RADIOLOG_FAT_MNT="$tmp/mnt"
mount -t vfat -o loop "$RADIOLOG_FAT_IMG" "$RADIOLOG_FAT_MNT"
"$build/test_deletion" -tc='FAT:*'
"$build/test_catalog" -tc='FAT:*'
