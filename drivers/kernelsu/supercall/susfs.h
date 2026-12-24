#ifndef __KSU_H_SUPERCALL_SUSFS
#define __KSU_H_SUPERCALL_SUSFS

#include <linux/compiler_types.h>

void ksu_handle_susfs_cmd(unsigned int cmd, void __user **arg);

#endif
