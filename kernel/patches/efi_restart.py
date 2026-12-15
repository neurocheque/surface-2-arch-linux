#!/usr/bin/env python3
"""arm32: restart through EFI ResetSystem when runtime services are available.

arm64 calls efi_reboot() from machine_restart(); arm32 never does, so a Surface 2 restart
falls through to the Tegra PMC's chip soft-reset (the handler of last resort), which skips
the firmware's own reset path. Register EFI ResetSystem as a firmware-priority restart
handler, the restart counterpart of efi_poweroff_required(). Usage: efi_restart.py <tree>
"""
import sys, os
p = os.path.join(sys.argv[1], "arch/arm/kernel/efi.c")
s = open(p).read()
if "efi_restart_handler" in s:
    sys.exit(0)
s = s.replace("#include <linux/efi.h>\n", "#include <linux/efi.h>\n#include <linux/reboot.h>\n", 1)
s += '''
static int efi_restart_handler(struct sys_off_data *data)
{
	efi_reboot(reboot_mode, NULL);
	return NOTIFY_DONE;
}

static int __init arm_efi_restart_init(void)
{
	if (efi_enabled(EFI_RUNTIME_SERVICES))
		register_sys_off_handler(SYS_OFF_MODE_RESTART,
					 SYS_OFF_PRIO_FIRMWARE,
					 efi_restart_handler, NULL);
	return 0;
}
late_initcall(arm_efi_restart_init);
'''
open(p, "w").write(s)
print("efi restart applied")
