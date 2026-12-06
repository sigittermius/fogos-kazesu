# KazeSU root-only untuk fogos — catatan build

Workflow baru: `.github/workflows/build-kazesu.yml`
Workflow lama `build-bakasu.yml` dan `build-sukisu-nova.yml` **tidak diubah**.

## Varian ini

- Sumber root: **KazeSU `v1.0.1`**, commit pin
  `3dbb958ac3a1f6209391bcce8d5eb8c9712a12e3`
- Config: `CONFIG_KSU=y`, `CONFIG_KSU_MANUAL_SU=y`
- `CONFIG_KPM=y` **dan KernelPatch (`kpimg`) di-inject ke `Image`** oleh
  workflow (`kptools -p -s 123`), jadi KPM benar-benar aktif saat runtime.
  Tanpa injeksi ini manager akan menampilkan KPM "Unsupported" walau
  `CONFIG_KPM=y` (bridge KPM mem-probe handler `__arm64_sys_truncate` milik KP)
- Tanpa SUSFS, tanpa `CONFIG_KSU_MANUAL_HOOK`
- Hook memakai tracepoint GKI 2.0 (`CONFIG_KPROBES`, `CONFIG_EXT4_FS`) —
  dipilih otomatis oleh Kconfig KazeSU, bukan manual hook
- Output: `boot-kazesu.img` (artifact `fogos-kazesu`), kernel di-pad
  otomatis ke ukuran kernel OEM → **bisa di-flash lewat fastboot**.
  APK manager (arm64-v8a, kalau tersedia) masuk artifact `kazesu-manager`.

## Kenapa tidak sekadar ganti ref di workflow lama

| Workflow Nova | Workflow KazeSU ini |
|---|---|
| Source GitHub di-copy ke `drivers/kernelsu` | `drivers/kernelsu` **symlink** ke clone KazeSU — persis layout `setup.sh` resmi |
| `uapi/` disalin manual (symlink `kernel/include/uapi` diputus) | Symlink `kernel/include/uapi → ../../uapi` tetap utuh, tidak ada yang dangling |
| `setup.sh` tidak dipakai (clone mirror eksternal) | `setup.sh` resmi clone dari `git.zako.shirkneko.top` → diganti clone GitHub langsung, wiring Makefile/Kconfig sama |
| Config `KSU_MANUAL_SU` | Config `KSU_MANUAL_SU` (sama) + `CONFIG_KSU_TRACEPOINT_HOOK` dipilih default Kconfig |

Jebakan yang tetap dipertahankan: vermagic `6.1.145-android14-0-sedona`,
`MODULE_SIG_PROTECT` off, demote `-Werror`, patch `build/prebuilt.py`,
collector error, ccache, dan ramdisk stock byte-per-byte lewat `repack_boot.py`.

## Gerbang murah (biar tidak nunggu 45 menit hanya untuk error sepele)

- **Gerbang 0** (detik): ref → SHA diverifikasi, 9 file sumber di-`curl`,
  simbol `KSU`/`KSU_MANUAL_SU`/`KPM` dicek di Kconfig.
- **Gerbang 1** (setelah sync, sebelum compile): `KPROBES`/`EXT4_FS` ada di
  config chain, tidak ada sisa `CONFIG_KSU_MANUAL_HOOK`/`CONFIG_KSU_SUSFS`,
  fragment config ditulis terakhir (`moto-blair-fogos.config` menang).
- **Gerbang 2** (setelah compile): error di `build.log` dikumpulkan semua,
  `.config` final diverifikasi (`KSU`, `KSU_MANUAL_SU`, `KPM`, `KALLSYMS_ALL`,
  tanpa SUSFS/manual hook), `drivers/kernelsu/built-in.a` tidak kosong, simbol
  `kernelsu_init` ada di `vmlinux`, lalu `kpimg` di-inject ke `Image` dan
  vermagic `6.1.145-android14-0-sedona` dicek pada image final.

## KPM: kenapa `CONFIG_KPM` saja tidak cukup

KPM di KazeSU terdiri dari dua lapis:

1. **Glue KazeSU** (`CONFIG_KPM=y`) - objek `extension/kpm*` yang menyediakan
   extension handler KPM. Tanpa ini manager langsung bilang tidak didukung.
2. **KernelPatch (`kpimg`)** - fondasi yang menanam handler supercall di kernel
   dengan mem-patch entry `__arm64_sys_truncate`. Glue KPM mem-probe handler itu
   dan hanya melaporkan "supported" kalau ABI-nya cocok (ABI v2).

Kalau hanya `CONFIG_KPM=y` yang diaktifkan, kernel tetap boot tapi manager
menampilkan **KPM: Unsupported** karena probe KernelPatch gagal.

Workflow ini meng-inject `kpimg` setelah kernel selesai di-build, dengan
perintah yang sama seperti manager KazeSU saat patch on-device:

```sh
kptools -p -s 123 -i Image -k kpimg -o Image.kpm
```

Sumber tool di-pin ke commit `4ee085a3…` dari `SukiSU-Nova/SukiSU_patch`
(`kpm/kptools-linux` dan `kpm/kpimg`). Karena KP menambah ~296 KB, `kernel_size`
hasil build jadi lebih besar dari OEM - tetap boleh di-flash, karena MBM-3.0
hanya menolak image yang kernelnya **lebih kecil** dari OEM.

Bukti berhasil di perangkat (dmesg):

```
KP KernelPatch Version: e00
KP KernelPatch Config: 2
KP sukisu_kpm_supercall_install done: 0
KernelSU: extension: registered handler for kpm (id=0, caps=0x0, min_api=0)
```

dan manager menampilkan KPM **supported**.

## Cara flash (WAJIB dibaca - fogos / MBM-3.0)

### Ringkas

Image build ini **bisa di-flash normal lewat fastboot**, asalkan satu syarat:

> **ukuran kernel di dalam image harus ≥ ukuran kernel OEM** —
> `34.777.600` byte pada `boot.img` ROM fogos.

Workflow sudah mem-pad kernel otomatis kalau hasil build lebih kecil, jadi:

```sh
fastboot flash boot boot-kazesu.img     # "boot" = boot_a (slot aktif)
fastboot reboot
```

Kalau image dibuat **tanpa padding**, MBM-3.0 menolak di tahap tulis:

```
Sending 'boot_a' (98304 KB)  OKAY
Writing 'boot_a'             (bootloader) Preflash validation failed
FAILED (remote: '')
```

### Kenapa: hasil uji sistematis di XT2363-9 (fogos, ColorOS 17)

| Uji | Hasil |
|---|---|
| kernel 34.580.992 (build kita, tanpa padding) | ❌ `Preflash validation failed` |
| kernel di-pad 34.777.600 (= kernel OEM) | ✅ OK, boot normal |
| kernel di-pad 35.210.080 (= kernel `boot-folkpatch.img`) | ✅ OK, boot normal |
| `boot-folkpatch.img` bawaan ROM | ✅ OK |
| image OEM `boot.img` dari ROM | ✅ OK |
| `fastboot flash boot` vs `flash boot_a` / `flash boot_b` | sama saja; `boot` dipetakan ke slot aktif |
| `fastboot boot` (RAM, tanpa tulis) | ✅ selalu OK |

Yang **bukan** penyebabnya (semua sudah diuji): slot, container image, dan
AVB/verifikasi (`vbmeta_a` device sudah `flags=3`). Kesimpulannya MBM-3.0
membandingkan ukuran kernel image dengan kernel OEM sebelum menulis.

### Langkah untuk pengguna

```sh
adb reboot bootloader
fastboot devices
fastboot flash boot boot-kazesu.img
fastboot reboot
```

Uji dulu tanpa menulis (opsional tapi disarankan):

```sh
fastboot boot boot-kazesu.img
adb shell cat /proc/version        # tanggal build image ini
adb shell id                      # uid=0(root)
```

### Cadangan: menulis tanpa fastboot (kalau validasi tetap menolak)

Butuh root (boot dari RAM sudah memberi root):

```sh
adb push boot-kazesu.img /data/local/tmp/kazesu.img
adb shell sha256sum /data/local/tmp/kazesu.img        # harus sama dengan sha256 di PC
adb shell dd if=/data/local/tmp/kazesu.img of=/dev/block/by-name/boot_a bs=4096 conv=fsync
adb shell dd if=/dev/block/by-name/boot_a | sha256sum # readback HARUS sama
adb shell rm -f /data/local/tmp/kazesu.img
adb reboot
```

Kalau readback SHA berbeda, **jangan reboot** — ulangi `dd` dulu.

### Manager yang benar

Kernel ini mengenali package **`com.kazesu.manager`**. Pasang APK resmi dari
release KazeSU (artifact `kazesu-manager` kalau workflow berhasil
mengunduhnya). Kernel mem-pin sertifikat manager resmi
(`KSU_EXPECTED_HASH`), jadi build debug/PR/CI KazeSU akan ditolak sebagai
unofficial.

## Rollback

Simpan backup partisi boot sebelum menulis apa pun:

```sh
adb shell dd if=/dev/block/by-name/boot_a of=/data/local/tmp/boot_a-backup.img
adb pull /data/local/tmp/boot_a-backup.img
```

**Lewat fastboot:**

```sh
fastboot flash boot boot-folkpatch.img   # root bawaan ROM ColorOS
fastboot reboot
```

atau image OEM dari ROM (`boot.img`, kernel 34.777.600 → lolos validasi).

**Lewat root/dd** (selalu bisa, termasuk untuk image tanpa padding):

```sh
adb push boot_a-backup.img /data/local/tmp/rb.img
adb shell dd if=/data/local/tmp/rb.img of=/dev/block/by-name/boot_a bs=4096 conv=fsync
adb shell dd if=/dev/block/by-name/boot_a | sha256sum   # cocokkan dengan backup
adb reboot
```

Kalau device tidak bisa boot dan `adb` tidak tersedia: masuk bootloader
(Volume Down + Power), lalu `fastboot flash boot boot.img` (image OEM dari
ROM ColorOS). **Jangan** `fastboot set_active b` pada unit ini.

## Input workflow

| Input | Default | Keterangan |
|---|---|---|
| `kazesu_ref` | `v1.0.1` | tag/branch KazeSU |
| `kazesu_sha` | `3dbb958a…` | pin commit; mismatch = gagal dalam hitungan detik |

Perkiraan: repo sync ~10 GB, compile ~1,5–3 jam. Timeout 355 menit.

## Catatan

- **KPM aktif**: `CONFIG_KPM=y` + injeksi KernelPatch (`kpimg`, ABI v2) ke
  `Image`; kernel ROM sudah punya `KALLSYMS_ALL=y`. Karena KP menambah ~296 KB,
  `kernel_size` hasil build ~35,07 MB (di atas OEM 34.777.600 B) — ini tetap,
  aman di-flash: di XT2363-9 ukuran 35.210.080 B terbukti lolos dan boot.
- **SUSFS belum bisa masuk:** KazeSU `v1.0.1` tidak mengimplementasikan SUSFS di
  kernel (tidak ada `CONFIG_KSU_SUSFS`). Patch `susfs4ksu` generik untuk 6.1
  memanggil 18 simbol KSU dan hanya 8 yang tersedia di KazeSU, jadi patch itu
  gagal link. SUSFS butuh porting khusus (menyambung ke tracepoint dispatcher
  KazeSU), bukan sekadar mengaktifkan config.
- `MODULE_SIG_PROTECT` dimatikan karena modul vendor di `vendor_dlkm` ditandatangani
  kunci lain; kalau tidak dimatikan, Wi-Fi/Bluetooth mati (`-EPERM`).
