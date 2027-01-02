#!/bin/sh
# Build a 64 MiB raw disk without mounting it or accessing a host device.
set -eu
app=$1
image=$2
name=${app##*/}
payload=${app%/BOOT/*}/HANZA
case "$name" in
    BOOTAA64.EFI|BOOTX64.EFI) ;;
    *) echo "Unsupported EFI boot filename: $name" >&2; exit 1 ;;
esac
work=$(mktemp -d "$image.XXXXXX")
trap 'rm -rf "$work"' EXIT

# One MBR EFI System Partition (0xef) from 1 MiB to the end of the disk.
# The private mtools drive definition is relative to the working directory.
cp "$app" "$payload/load.efi" "${3:-$payload/hanza.kernel}" "$work/"
if test -n "${4:-}"; then
    cp "$4" "$work/diagnose.efi"
fi
(
    cd "$work"
    export MTOOLSRC="$PWD/mtools.conf"
    echo 'drive h: file="disk.img" partition=1' > mtools.conf
    truncate -s 67108864 disk.img
    mpartition -I -c -h 64 -s 32 -b 2048 -l 129024 -T 0xef h:
    mformat -F -h 64 -s 32 -H 2048 -v HANZA h:
    mmd h:/EFI h:/EFI/BOOT h:/EFI/HANZA
    mcopy "$name" h:/EFI/BOOT/
    mcopy load.efi hanza.kernel h:/EFI/HANZA/
    if test -n "${4:-}"; then
        mcopy diagnose.efi h:/EFI/HANZA/
    fi
)
mv "$work/disk.img" "$image"
