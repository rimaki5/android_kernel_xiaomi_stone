// SPDX-License-Identifier: GPL-2.0
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/utsname.h>

static int version_proc_show(struct seq_file *m, void *v)
{
#ifdef CONFIG_FAKE_UNAME_ZYGOTE
	if (unlikely(spoof_art_daemon(current))) {
		if (sizeof(CONFIG_FAKE_UNAME_ZYGOTE_PROC_VERSION) > 1) {
			seq_puts(m, CONFIG_FAKE_UNAME_ZYGOTE_PROC_VERSION);
			seq_putc(m, '\n');
			return 0;
		} else {
			const char *release = CONFIG_FAKE_UNAME_ZYGOTE_VERSION;
			const char *version = (sizeof(CONFIG_FAKE_UNAME_ZYGOTE_UTS_VERSION) > 1) ?
				CONFIG_FAKE_UNAME_ZYGOTE_UTS_VERSION : utsname()->version;

			seq_printf(m, linux_proc_banner,
				utsname()->sysname,
				release,
				version);
			return 0;
		}
	}
#endif
	seq_printf(m, linux_proc_banner,
		utsname()->sysname,
		utsname()->release,
		utsname()->version);
	return 0;
}

static int __init proc_version_init(void)
{
	proc_create_single("version", 0, NULL, version_proc_show);
	return 0;
}
fs_initcall(proc_version_init);
