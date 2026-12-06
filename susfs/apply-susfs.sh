#!/usr/bin/env bash
# Integrasi SUSFS ke kernel tree + source KazeSU.
#
# Wajib dijalankan SETELAH KazeSU di-clone ke drivers/kernelsu dan SEBELUM
# kernel di-compile. Dipakai oleh workflow (F4/F5), tapi bisa dijalankan
# manual untuk uji lokal.
#
#   KERNEL_DIR=.../development/kernel KSU_DIR=.../development/kernel/drivers/kernelsu \
#     bash susfs/apply-susfs.sh
#
# Exit non-zero = berhenti, jangan lanjut build.

set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
KERNEL_DIR="${KERNEL_DIR:-$(pwd)}"
KSU_DIR="${KSU_DIR:-$KERNEL_DIR/drivers/kernelsu}"
PATCH="$HERE/susfs-6.1-fogos.patch"
COMPAT="$HERE/susfs_kz_compat.c"
KCONFIG="$HERE/Kconfig.susfs"

die() { echo "ERROR: $*" >&2; exit 1; }

[ -f "$PATCH" ]  || die "patch tidak ada: $PATCH"
[ -f "$COMPAT" ] || die "compat tidak ada: $COMPAT"
# Layout KazeSU: drivers/kernelsu adalah symlink ke <clone>/kernel, jadi
# Kbuild ada langsung di KSU_DIR. Deteksi KSU_DIR/kernel tetap dipertahankan
# untuk pemakaian manual dengan layout lain.
if [ -d "$KSU_DIR/kernel" ] && [ -f "$KSU_DIR/kernel/Kbuild" ]; then
  KSU_ROOT="$KSU_DIR/kernel"
else
  KSU_ROOT="$KSU_DIR"
fi
[ -f "$KSU_ROOT/Kbuild" ] || die "Kbuild KazeSU tidak ada di $KSU_ROOT (KSU_DIR=$KSU_DIR)"

echo "== 1/5 patch kernel (harus bersih, tanpa fuzz) =="
cd "$KERNEL_DIR"
if grep -q 'CONFIG_KSU_SUSFS' fs/Makefile; then
  echo "   sudah ter-patch, dilewati"
else
  patch -p1 -F0 --forward < "$PATCH"
fi
grep -q 'obj-$(CONFIG_KSU_SUSFS) += susfs.o' fs/Makefile \
  || die "fs/Makefile tidak memuat susfs.o"

echo "== 2/5 pasang compat layer =="
cp "$COMPAT" "$KSU_ROOT/extension/susfs_kz_compat.c"
if ! grep -q 'susfs_kz_compat.o' "$KSU_ROOT/Kbuild"; then
  printf '\n# SUSFS <-> KazeSU compatibility layer\nkernelsu-objs += extension/susfs_kz_compat.o\n' \
    >> "$KSU_ROOT/Kbuild"
fi

echo "== 3/5 sisipkan Kconfig SUSFS =="
if ! grep -q '^config KSU_SUSFS$' "$KSU_ROOT/Kconfig"; then
  printf '\n' >> "$KSU_ROOT/Kconfig"
  cat "$KCONFIG" >> "$KSU_ROOT/Kconfig"
fi

echo "== 4/5 buka akses ksu_selinux_hide_{enabled,running} =="
# Patch kernel mendeklarasikan keduanya sebagai extern (dipakai
# security/selinux/hooks.c, selinuxfs.c); KazeSU menyimpannya static.
SH="$KSU_ROOT/feature/selinux_hide.c"
[ -f "$SH" ] || die "tidak ada $SH"
sed -i 's/^static bool ksu_selinux_hide_enabled/__maybe_unused bool ksu_selinux_hide_enabled/; s/^static bool ksu_selinux_hide_running/__maybe_unused bool ksu_selinux_hide_running/; s/^static struct page \*fake_status/struct page *fake_status/' "$SH"
grep -q '^__maybe_unused bool ksu_selinux_hide_running' "$SH" \
  || die "gagal membuka ksu_selinux_hide_running (format file berubah?)"
# Patch kernel memakai extern struct page *fake_status (security/selinux/
# selinuxfs.c). Di KazeSU variabel itu static, jadi harus dibuka juga; tanpa
# ini linker berhenti dengan "undefined symbol: fake_status".
grep -q '^struct page \*fake_status' "$SH" \
  || die "gagal membuka fake_status (format file berubah?)"

echo "== 5/5 gate simbol (gagal cepat sebelum compile 45 menit) =="
missing=0
for s in fs/susfs.c include/linux/susfs.h include/linux/susfs_def.h \
         "$KSU_ROOT/extension/susfs_kz_compat.c"; do
  [ -f "$KERNEL_DIR/$s" ] || [ -f "$s" ] || { echo "   HILANG: $s"; missing=1; }
done
for s in susfs_is_current_ksu_domain susfs_ksu_sid ksu_handle_sys_reboot \
         susfs_kz_su_compat_key susfs_kz_handle_setresuid \
         fake_status_initialize_key; do
  grep -q "\b$s\b" "$KSU_ROOT/extension/susfs_kz_compat.c" \
    || { echo "   compat tidak mendefinisikan $s"; missing=1; }
done
[ "$missing" -eq 0 ] || die "gate simbol gagal"

echo "OK: SUSFS siap dikompile"
