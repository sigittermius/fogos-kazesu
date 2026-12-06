# SUSFS untuk fogos-sukisu-nova — tahap F1–F3

Port SUSFS dari `susfs4ksu` ke kernel `fogos` (Motorola sedona, 6.1.145-android14)
dengan driver **SukiSU-Nova v3.0.0**. Dokumen ini mencatat hasil F1 (preflight),
F2 (patch repair), dan F3 (adaptasi simbol). **Belum ada workflow yang memakai
ini** — itu F4/F5.

## Sumber yang dipakai (pin)

| Item | Nilai |
|---|---|
| Patch kernel | `simonpunk/susfs4ksu` @ `795ea7abd1049927665d36935b546a13a9d04a4f`, `kernel_patches/50_add_susfs_in_gki-android14-6.1.patch` |
| File pendamping | `kernel_patches/fs/susfs.c`, `include/linux/susfs.h`, `include/linux/susfs_def.h` (sudah menyatu di patch) |
| Kernel tree acuan | `Motorola-Sedona61/kernel_motorola_sm6375-6.1` @ `ec9ae5e1d0e48360e774c36b09524720406b6f47` (pin di `kernel_manifest/main/default.xml`) |
| Driver | `SukiSU-Nova/SukiSU-Nova` v3.0.0 (`c60f21b`) |

## F1 — preflight (hasil)

27 file yang disentuh patch diuji `patch --dry-run --fuzz=3` terhadap file asli
dari pin kernel di atas:

```
file diperiksa : 27
hunk gagal     : 1   -> fs/namespace.c hunk #1
```

Penyebabnya sama dengan BakaSU: hunk itu mengharapkan
`#include <trace/hooks/blk.h>` yang tidak ada di tree Motorola. Tidak ada
hunk lain yang gagal, jadi tidak ada divergensi vendor lain.

## F2 — patch final

`susfs-6.1-fogos.patch` (6.447 baris, 30 file = 27 modifikasi + 3 file baru)
adalah salinan lokal yang **sudah**:

1. membawa perbaikan `fs/namespace.c` hunk #1 (3 baris include +
   `CL_COPY_MNT_NS` sebelum `/* Maximum number of mounts ... */`), sama seperti
   `susfs_fixup.py` di fogos-bakasu;
2. menyertakan `fs/susfs.c`, `include/linux/susfs.h`, `include/linux/susfs_def.h`
   sebagai file baru;
3. memakai namespace `susfs_nova_*` untuk simbol yang di Nova sudah ada dengan
   signature berbeda (lihat tabel F3), sehingga tidak ada tabrakan simbol.

Verifikasi yang sudah dijalankan: patch diterapkan ke tree pristine pin
`ec9ae5e` dengan `patch -p1 -F0` (tanpa fuzz) → **bersih**, dan hasilnya
identik byte-per-byte dengan tree kerja.

## F3 — pemetaan simbol Nova vs BakaSU

Legenda: ✅ dipakai langsung · ⚠️ ada di Nova tapi signature/tipe beda (di-rename
ke `susfs_nova_*`, adapter di compat) · ❌ tidak ada di Nova (compat).

| Simbol yang dipanggil patch | BakaSU | Nova v3.0.0 | Tindakan |
|---|---|---|---|
| `__ksu_is_allow_uid_for_current` | `policy/allowlist.c` | ada, signature sama | ✅ |
| `ksu_cred` | `core/init.c` | `core/init.c:79` (`ksu.h`) | ✅ |
| `ksu_handle_input_handle_event` | `runtime/ksud_integration.c` | ada, signature sama | ✅ |
| `ksu_handle_execveat_sucompat` | `int(int*, struct filename**, void*, void*, int*)` | `long(const char __user**, int, struct pt_regs*)` | ⚠️ → `susfs_nova_handle_execveat_sucompat` (no-op) |
| `ksu_handle_faccessat` | `int(int*, struct filename**, int*, int*)` | hanya `ksu_handle_faccessat_sucompat(int, struct pt_regs*)` | ⚠️ → `susfs_nova_handle_faccessat` (no-op) |
| `ksu_handle_stat` | `int(int*, struct filename**, int*)` | hanya `ksu_handle_stat_sucompat(int, struct pt_regs*)` | ⚠️ → `susfs_nova_handle_stat` (no-op) |
| `ksu_handle_setresuid` | `int(uid_t, uid_t, uid_t)` | `int(uid_t old, uid_t new)` | ⚠️ → adapter memanggil versi Nova |
| `ksu_su_compat_enabled` | `DEFINE_STATIC_KEY_TRUE` | `bool __read_mostly` | ⚠️ → `susfs_nova_su_compat_key` (static key baru, selalu true) |
| `ksu_is_input_hook_enabled` | static key | tidak ada | ❌ → `susfs_nova_input_hook_key` |
| `ksu_is_init_rc_hook_enabled` | static key | tidak ada | ❌ → `susfs_nova_init_rc_key` |
| `ksu_handle_execveat` | ada | tidak ada | ❌ → `susfs_nova_handle_execveat` (no-op) |
| `ksu_handle_post_execveat_sucompat` | ada | tidak ada | ❌ → no-op |
| `ksu_setup_preinit_file` | ada | tidak ada | ❌ → no-op (`return 0`) |
| `ksu_preinit_handle_post_execveat` | ada | tidak ada | ❌ → no-op |
| `ksu_handle_sys_read` | `int(unsigned int, char __user**, size_t*)` | `static void(unsigned int, char __user**, size_t*)` | ❌ → `susfs_nova_handle_sys_read(unsigned int)` no-op |
| `ksu_handle_vfs_fstat` | ada | tidak ada | ❌ → no-op |
| `ksu_handle_sys_reboot` | `supercall.c` (dispatch penuh) | tidak ada | ❌ → dispatcher di compat |
| `ksu_selinux_hide_enabled/_running` | `__maybe_static bool` | `static bool` di `feature/selinux_hide.c` | ⚠️ → `apply-susfs.sh` melepas `static` |
| `fake_status` (`extern struct page *`) | global di `selinux_hide.c` | `static struct page *` | ⚠️ → `apply-susfs.sh` melepas `static` (run pertama gagal link di sini) |
| `susfs_is_current_ksu_domain` | `selinux/selinux.c` | tidak ada (ada `is_ksu_domain()`) | ❌ → compat memanggil `is_ksu_domain()` |
| `susfs_ksu_sid`, `susfs_priv_app_sid` | `selinux/selinux.c` | tidak ada | ❌ → compat (nilai 0, hanya untuk audit AVC) |
| `fake_status_initialize_key`, `initialize_fake_status` | `selinux_hide.c` | static di `feature/selinux_hide.c` | ❌ → compat punya salinan sendiri (default false, init no-op) |
| `susfs_fake_qstr_name`, `susfs_srcu_open_redirect`, `susfs_is_sdcard_android_data_not_decrypted`, `susfs_security_context_*` | — | — | ✅ didefinisikan `fs/susfs.c` / `services.c` hasil patch |

### Yang perlu dipahami dari no-op

Nova mendeteksi `su` lewat hook syscall (kprobe + `syscall_event_bridge`), bukan
lewat pemanggilan statik dari `fs/exec.c`, `fs/open.c`, `fs/stat.c` seperti
BakaSU. Karena itu adapter sucompat sengaja no-op: fitur yang dipakai di tahap
ini (`SUS_PATH`, `SUS_MOUNT`, `SUS_KSTAT`, `SPOOF_UNAME`,
`HIDE_KSU_SUSFS_SYMBOLS`) tidak bergantung pada jalur tersebut, dan meniru
panggilan itu tanpa `struct pt_regs` berisiko merusak alur su Nova.

Perintah userspace (`ksud susfs ...`) masuk lewat `reboot(2)`:
patch kernel memanggil `ksu_handle_sys_reboot()` dari `SYSCALL_DEFINE4(reboot)`
(ret != 0 → lanjut ke alur reboot normal, jadi aman), dan compat memetakan
`magic2 == SUSFS_MAGIC` ke fungsi `susfs_*_()` di `fs/susfs.c`.

## Isi direktori

| File | Fungsi |
|---|---|
| `susfs-6.1-fogos.patch` | patch kernel final (apply `-p1 -F0`) |
| `susfs_nova_compat.c` | simbol yang hilang + adapter + dispatcher reboot |
| `Kconfig.susfs` | blok `KSU_SUSFS` + subset aman |
| `apply-susfs.sh` | integrasi: patch kernel, pasang compat, Kconfig, buka `static`, gate simbol |

## Cara pakai (manual / nanti di workflow)

```bash
KERNEL_DIR=$PWD/development/kernel \
KSU_DIR=$PWD/development/kernel/drivers/kernelsu \
  bash susfs/apply-susfs.sh
```

Butuh `CONFIG_KSU=y` + fragmen config:

```
CONFIG_KSU_SUSFS=y
CONFIG_KSU_SUSFS_SUS_PATH=y
CONFIG_KSU_SUSFS_SUS_MOUNT=y
CONFIG_KSU_SUSFS_SUS_KSTAT=y
CONFIG_KSU_SUSFS_SPOOF_UNAME=y
CONFIG_KSU_SUSFS_ENABLE_LOG=y
CONFIG_KSU_SUSFS_HIDE_KSU_SUSFS_SYMBOLS=y
# CONFIG_KSU_SUSFS_SUS_MAP is not set
# CONFIG_KSU_SUSFS_OPEN_REDIRECT is not set
```

## F4 — integrasi workflow

`build-sukisu-nova.yml` sekarang punya input `enable_susfs` (default `no`),
sehingga build root-only yang sudah terbukti tetap jadi default.

| Bagian | Perilaku saat `enable_susfs=yes` |
|---|---|
| Step *Integrate SUSFS (safe subset)* (setelah integrasi Nova, sebelum compile) | jalankan `apply-susfs.sh`, lalu `check-symbols.py`, lalu tiga assert: `fs/Makefile` memuat `susfs.o`, Kconfig Nova punya `config KSU_SUSFS`, Kbuild Nova memuat `susfs_nova_compat.o` |
| Fragmen config | tulis `CONFIG_KSU_SUSFS=y` + 6 subopsi subset; `SUS_MAP`, `OPEN_REDIRECT`, `SPOOF_CMDLINE_OR_BOOTCONFIG`, `PRIORITY_UID_FILTER` eksplisit `is not set` |
| Assert config/objek | cek tiap `CONFIG_KSU_SUSFS*` masuk `.config`, `fs/susfs.o` ada, `susfs_init` ada di `vmlinux`, dan **tidak ada** `U ksu_*` (compat lengkap) |
| Repack | artifact dinamai `boot-sukisu-nova-susfs.img` (varian root-only tetap `boot-sukisu-nova.img`) |

Saat `enable_susfs=no`, semua assert SUSFS dilewati dan workflow kembali
persis ke perilaku root-only yang sudah teruji.

Verifikasi yang sudah dijalankan: YAML valid (PyYAML), 24 `run:` block lolos
`bash -n`, dan fragmen config diuji di dua mode (`yes`/`no`) dengan config
palsu — keduanya menghasilkan isi yang diharapkan, exit 0.

## Belum dikerjakan (F5 ke atas)

1. **F5** — jalankan workflow dengan `enable_susfs=yes`; gate compile sudah
   terpasang, yang belum ada hanyalah bukti compile sungguhan (clang arm64).
2. **F6** — uji di device: `fastboot boot boot-sukisu-nova-susfs.img`,
   `ksud susfs status` harus melaporkan versi; aktifkan `sus_path` pada path
   uji; cek `dmesg | grep -i susfs`.
3. **F7** — rollback (flash `boot_a-live-backup.img` bila perlu), lalu flash
   permanen bila semua lolos.

Catatan jujur: seluruh verifikasi di atas bersifat **statik** (patch apply +
resolusi simbol). Kode belum pernah dikompilasi — clang/arm64 toolchain kernel
tidak ada di mesin ini, jadi error compile pertama masih mungkin muncul di F5.
