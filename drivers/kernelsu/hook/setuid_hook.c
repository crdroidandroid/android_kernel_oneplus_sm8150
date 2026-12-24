#include <linux/compiler.h>
#include <linux/version.h>
#if LINUX_VERSION_CODE >= KERNEL_VERSION(4, 11, 0)
#include <linux/sched/signal.h>
#endif
#include <linux/slab.h>
#include <linux/task_work.h>
#include <linux/thread_info.h>
#include <linux/seccomp.h>
#include <linux/printk.h>
#include <linux/sched.h>
#include <linux/string.h>
#include <linux/types.h>
#include <linux/uaccess.h>
#include <linux/uidgid.h>

#include "policy/app_profile.h"
#include "policy/allowlist.h"
#include "policy/app_profile.h"
#include "hook/setuid_hook.h"
#include "klog.h" // IWYU pragma: keep
#include "manager/manager_identity.h"
#include "infra/seccomp_cache.h"
#include "supercall/supercall.h"
#include "hook/hook_manager.h"
#include "feature/kernel_umount.h"
#include "compat/kernel_compat.h"
#ifdef CONFIG_KSU_SUSFS
#include <linux/susfs_def.h>
#include <linux/workqueue.h>
#include "selinux/selinux.h"

extern struct work_struct susfs_extra_works;
#endif

#ifdef CONFIG_KSU_SUSFS
/*
 * Flag the processes zygote spawns, which is what the SUSFS hooks key on.
 * Runs from task_fix_setuid, so current_cred() is still zygote's.
 */
static void ksu_susfs_mark_zygote_child(uid_t uid)
{
	bool zygote_next;

	if (current_uid().val != 0)
		return;

	if (susfs_is_sid_equal(current_cred(), susfs_zygote_sid))
		zygote_next = false;
	else if (susfs_is_sid_equal(current_cred(), susfs_zygote_next_sid))
		zygote_next = true;
	else
		return;

	/* Isolated services are always treated as to-be-umounted. */
	if (!is_isolated_process(uid)) {
		if (is_uid_manager(uid))
			return;

		if (!is_appuid(uid) || !ksu_uid_should_umount(uid)) {
			if (!ksu_is_allow_uid_for_current(uid))
				susfs_set_current_proc_no_su();
			return;
		}
	}

	susfs_set_current_proc_no_su();
	susfs_set_current_proc_umounted();
	if (zygote_next)
		susfs_set_current_proc_umounted_for_zygote_next();
	schedule_work(&susfs_extra_works);
}
#endif

int ksu_handle_setresuid(uid_t old_uid, uid_t new_uid)
{
#ifdef CONFIG_KSU_SUSFS
	ksu_susfs_mark_zygote_child(new_uid);
#endif

    // we rely on the fact that zygote always call setresuid(3) with same uids

    pr_info("handle_setresuid from %d to %d\n", old_uid, new_uid);

    if (unlikely(is_uid_manager(new_uid))) {

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0)
        if (current->seccomp.mode == SECCOMP_MODE_FILTER && current->seccomp.filter) {
            ksu_seccomp_allow_cache(current->seccomp.filter, __NR_reboot);
        }
#else
		disable_seccomp();
#endif

#ifdef KSU_KPROBES_HOOK
        ksu_set_task_tracepoint_flag(current);
#endif

        pr_info("install fd for manager: %d\n", new_uid);
        ksu_install_fd();
        return 0;
    }

    if (ksu_is_allow_uid_for_current(new_uid)) {
#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0)
        if (current->seccomp.mode == SECCOMP_MODE_FILTER && current->seccomp.filter) {
            ksu_seccomp_allow_cache(current->seccomp.filter, __NR_reboot);
        }
#else
		disable_seccomp();
#endif

#ifdef KSU_KPROBES_HOOK
		ksu_set_task_tracepoint_flag(current);
#endif
	} else {
#ifdef KSU_KPROBES_HOOK
		ksu_clear_task_tracepoint_flag_if_needed(current);
#endif
    }

    // Handle kernel umount
    ksu_handle_umount(old_uid, new_uid);

    return 0;
}

void __init ksu_setuid_hook_init(void)
{
	ksu_kernel_umount_init();
}

void __exit ksu_setuid_hook_exit(void)
{
	pr_info("ksu_core_exit\n");
	ksu_kernel_umount_exit();
}