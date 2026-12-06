// SPDX-License-Identifier: GPL-2.0
/*
 * susfs_kz_compat.c - jembatan SUSFS (susfs4ksu, GKI android14-6.1) ke
 * driver KazeSU v1.0.1.
 *
 * Patch kernel 50_add_susfs_in_gki-android14-6.1.patch memanggil sejumlah
 * simbol yang di BakaSU hidup di dalam driver KSU. KazeSU tidak punya simbol
 * itu (atau punya dengan signature lain), jadi file ini menyediakannya.
 * Simbol yang sudah ada di KazeSU dengan signature sama tidak disentuh.
 *
 * Dipasang oleh susfs/apply-susfs.sh ke:
 *   drivers/kernelsu/extension/susfs_kz_compat.c
 *
 * Ringkasan pemetaan:
 *   - SUS_PATH / SUS_MOUNT / SUS_KSTAT / SPOOF_UNAME : jalur lengkap
 *   - sucompat execve/faccessat/stat/execveat          : adapter no-op
 *     (KazeSU menangani sucompat lewat hook syscall sendiri, bukan lewat
 *      pemanggilan statik dari fs/*.c seperti BakaSU)
 *   - setresuid                                        : diteruskan ke
 *     ksu_handle_setresuid() milik KazeSU (2 argumen)
 *   - input hook                                       : pakai milik KazeSU
 */

#ifdef CONFIG_KSU_SUSFS

#include <linux/binfmts.h>
#include <linux/cred.h>
#include <linux/errno.h>
#include <linux/fs.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/static_key.h>
#include <linux/types.h>
#include <linux/uaccess.h>
#include <linux/susfs.h>
#include <linux/susfs_def.h>

#include "ksu.h"
#include "selinux/selinux.h"

/* Magic install KSU dipakai juga oleh reboot(2) SUSFS. */
#ifndef KSU_INSTALL_MAGIC1
#define KSU_INSTALL_MAGIC1 0xDEADBEEF
#endif

/*
 * Static key yang di BakaSU didefinisikan oleh driver-nya sendiri.
 * Patch kernel memakai static_branch_*() pada key ini, jadi harus berupa
 * struct static_key_true, bukan bool seperti ksu_su_compat_enabled di KazeSU.
 */
DEFINE_STATIC_KEY_TRUE(susfs_kz_su_compat_key);
DEFINE_STATIC_KEY_TRUE(susfs_kz_input_hook_key);
DEFINE_STATIC_KEY_TRUE(susfs_kz_init_rc_key);

/*
 * SID domain ksu/priv_app. Di BakaSU diisi saat init lewat
 * security_secctx_to_secid(); di sini dibiarkan 0 karena dipakai hanya
 * untuk audit-log spoofing AVC, bukan untuk keputusan akses.
 */
u32 susfs_ksu_sid;
u32 susfs_priv_app_sid;

bool susfs_is_current_ksu_domain(void)
{
	return is_ksu_domain();
}

/*
 * Patch kernel meminta simbol global ini dari security/selinux/selinuxfs.c.
 * KazeSU menyimpan versi static di feature/selinux_hide.c, jadi sediakan
 * salinan sendiri: default false, initialize dianggap no-op.
 */
DEFINE_STATIC_KEY_FALSE(fake_status_initialize_key);

void initialize_fake_status(void)
{
}

/* ------------------------- dispatcher reboot(2) ------------------------- */

int ksu_handle_sys_reboot(int magic1, int magic2, unsigned int cmd,
			  void __user **arg)
{
	if (magic1 != KSU_INSTALL_MAGIC1)
		return -EINVAL;

	/* perintah susfs hanya untuk root */
	if (magic2 != SUSFS_MAGIC || current_uid().val != 0)
		return -EINVAL;

	switch (cmd) {
#ifdef CONFIG_KSU_SUSFS_SUS_PATH
	case CMD_SUSFS_ADD_SUS_PATH:
		susfs_add_sus_path(arg);
		return 0;
	case CMD_SUSFS_ADD_SUS_PATH_LOOP:
		susfs_add_sus_path_loop(arg);
		return 0;
	case CMD_SUSFS_SET_SUS_PATH_UID_FILTER:
		susfs_set_sus_path_uid_filter(arg);
		return 0;
#endif
#ifdef CONFIG_KSU_SUSFS_SUS_MOUNT
	case CMD_SUSFS_HIDE_SUS_MNTS_FOR_NON_SU_PROCS:
		susfs_set_hide_sus_mnts_for_non_su_procs(arg);
		return 0;
#endif
#ifdef CONFIG_KSU_SUSFS_SUS_KSTAT
	case CMD_SUSFS_ADD_SUS_KSTAT:
		susfs_add_sus_kstat(arg);
		return 0;
	case CMD_SUSFS_UPDATE_SUS_KSTAT:
		susfs_update_sus_kstat(arg);
		return 0;
	case CMD_SUSFS_ADD_SUS_KSTAT_STATICALLY:
		susfs_add_sus_kstat(arg);
		return 0;
#endif
#ifdef CONFIG_KSU_SUSFS_SPOOF_UNAME
	case CMD_SUSFS_SET_UNAME:
		susfs_set_uname(arg);
		return 0;
#endif
#ifdef CONFIG_KSU_SUSFS_ENABLE_LOG
	case CMD_SUSFS_ENABLE_LOG:
		susfs_enable_log(arg);
		return 0;
#endif
#ifdef CONFIG_KSU_SUSFS_SPOOF_CMDLINE_OR_BOOTCONFIG
	case CMD_SUSFS_SET_CMDLINE_OR_BOOTCONFIG:
		susfs_set_cmdline_or_bootconfig(arg);
		return 0;
#endif
#ifdef CONFIG_KSU_SUSFS_SUS_MAP
	case CMD_SUSFS_ADD_SUS_MAP:
		susfs_add_sus_map(arg);
		return 0;
#endif
#ifdef CONFIG_KSU_SUSFS_PRIORITY_UID_FILTER
	case CMD_SUSFS_SET_PRIORITY_UID_FILTER:
		susfs_set_priority_uid_filter(arg);
		return 0;
#endif
#ifdef CONFIG_KSU_SUSFS_OPEN_REDIRECT
	case CMD_SUSFS_ADD_OPEN_REDIRECT:
		susfs_add_open_redirect(arg);
		return 0;
#endif
	case CMD_SUSFS_ENABLE_AVC_LOG_SPOOFING:
		susfs_set_avc_log_spoofing(arg);
		return 0;
	case CMD_SUSFS_SHOW_ENABLED_FEATURES:
		susfs_get_enabled_features(arg);
		return 0;
	case CMD_SUSFS_SHOW_VARIANT:
		susfs_show_variant(arg);
		return 0;
	case CMD_SUSFS_SHOW_VERSION:
		susfs_show_version(arg);
		return 0;
	default:
		return -EINVAL;
	}
}

/* --------------------- adapter sucompat (no-op) ------------------------- */
/*
 * KazeSU mendeteksi su lewat hook syscall (kprobe) di
 * feature/sucompat.c + hook/syscall_event_bridge.c, dengan signature
 * (const char __user **, int orig_nr, struct pt_regs *).
 * Patch kernel memanggil versi statik ala BakaSU dari dalam fs/*.c.
 * Untuk build pertama, panggilan itu dipertahankan sebagai no-op supaya
 * semantic KazeSU tidak berubah; fitur SUS_PATH/SUS_MOUNT/SUS_KSTAT/UNAME
 * tidak bergantung padanya.
 */

int susfs_kz_handle_execveat(int *fd, struct filename **filename_ptr,
			       void *argv, void *envp, int *flags)
{
	return 0;
}

int susfs_kz_handle_execveat_sucompat(int *fd, struct filename **filename_ptr,
					void *argv, void *envp, int *flags)
{
	return 0;
}

int susfs_kz_handle_post_execveat_sucompat(int *fd,
					     struct filename **filename_ptr,
					     void *argv, void *envp,
					     int *flags, int *retval)
{
	return 0;
}

int susfs_kz_setup_preinit_file(struct filename **filename_ptr,
				  struct user_arg_ptr *argv_user)
{
	return 0;
}

int susfs_kz_preinit_handle_post_execveat(int *fd,
					    struct filename **filename_ptr,
					    void *argv_user, void *envp_user,
					    int *flags, int *retval,
					    int *preinit_fd)
{
	return 0;
}

int susfs_kz_handle_faccessat(int *dfd, struct filename **filename,
				int *mode, int *__unused_flags)
{
	return 0;
}

int susfs_kz_handle_stat(int *dfd, struct filename **filename, int *flags)
{
	return 0;
}

/* KazeSU: int ksu_handle_setresuid(uid_t old_uid, uid_t new_uid) */
extern int ksu_handle_setresuid(uid_t old_uid, uid_t new_uid);

int susfs_kz_handle_setresuid(uid_t ruid, uid_t euid, uid_t suid)
{
	return ksu_handle_setresuid(ruid, euid);
}

/* KazeSU: static void ksu_handle_sys_read(unsigned int, char __user **, size_t *) */
void susfs_kz_handle_sys_read(unsigned int fd)
{
}

void susfs_kz_handle_vfs_fstat(int fd, loff_t *kstat_size_ptr)
{
}

#endif /* CONFIG_KSU_SUSFS */
