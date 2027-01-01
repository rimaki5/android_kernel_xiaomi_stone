#ifndef QUIET_LOGS_H
#define QUIET_LOGS_H

#include <linux/kernel.h>

/*
 * no_printk: evaluates format and args like printk, but does nothing.
 * Safe for variadic macros.
 */

#ifndef no_printk
#define no_printk(fmt, ...) ({ if (0) printk(fmt, ##__VA_ARGS__); 0; })
#endif

/* Disable pr_* macros */
#undef pr_err
#define pr_err(fmt, ...)     no_printk(fmt, ##__VA_ARGS__)

#undef pr_warn
#define pr_warn(fmt, ...)    no_printk(fmt, ##__VA_ARGS__)

#undef pr_info
#define pr_info(fmt, ...)    no_printk(fmt, ##__VA_ARGS__)

#undef pr_debug
#define pr_debug(fmt, ...)   no_printk(fmt, ##__VA_ARGS__)

/* Disable dev_* macros */
#undef dev_err
#define dev_err(dev, fmt, ...)   no_printk(fmt, ##__VA_ARGS__)

#undef dev_warn
#define dev_warn(dev, fmt, ...)  no_printk(fmt, ##__VA_ARGS__)

#undef dev_info
#define dev_info(dev, fmt, ...)  no_printk(fmt, ##__VA_ARGS__)

#undef dev_dbg
#define dev_dbg(dev, fmt, ...)   no_printk(fmt, ##__VA_ARGS__)

/* Disable adapter_* macros */
#undef adapter_err
#define adapter_err(fmt, ...) do { } while (0)

#undef adapter_info
#define adapter_info(fmt, ...) do { } while (0)

#undef adapter_dbg
#define adapter_dbg(fmt, ...) do { } while (0)

/* Disable class_* macros */
#undef class_err
#define class_err(fmt, ...) do { } while (0)

#undef class_info
#define class_info(fmt, ...) do { } while (0)

#undef class_dbg
#define class_dbg(fmt, ...) do { } while (0)


/* Disable ds_* macros */
#undef ds_info
#define ds_info(fmt, ...)    no_printk(fmt, ##__VA_ARGS__)

#undef ds_dbg
#define ds_dbg(fmt, ...)     no_printk(fmt, ##__VA_ARGS__)

#undef ds_err
#define ds_err(fmt, ...)     no_printk(fmt, ##__VA_ARGS__)

#undef ds_log
#define ds_log(fmt, ...)     no_printk(fmt, ##__VA_ARGS__)

/* Disable ow_* macros */
#undef ow_info
#define ow_info(fmt, ...)    no_printk(fmt, ##__VA_ARGS__)

#undef ow_dbg
#define ow_dbg(fmt, ...)     no_printk(fmt, ##__VA_ARGS__)

#undef ow_err
#define ow_err(fmt, ...)     no_printk(fmt, ##__VA_ARGS__)

#undef ow_log
#define ow_log(fmt, ...)     no_printk(fmt, ##__VA_ARGS__)

/* Disable ln_* macros */
#undef ln_err
#define ln_err(fmt, ...)     no_printk(fmt, ##__VA_ARGS__)

#undef ln_info
#define ln_info(fmt, ...)    no_printk(fmt, ##__VA_ARGS__)

#undef ln_dbg
#define ln_dbg(fmt, ...)     no_printk(fmt, ##__VA_ARGS__)

/* Disable TCPC_INFO macro */
#undef TCPC_INFO
#define TCPC_INFO(fmt, ...)  no_printk(fmt, ##__VA_ARGS__)

#undef dev_notice
#define dev_notice(dev, fmt, ...) no_printk(fmt, ##__VA_ARGS__)

#undef FTS_DEBUG
#define FTS_DEBUG(fmt, args...) no_printk(fmt, ##args)

#undef FTS_FUNC_ENTER
#define FTS_FUNC_ENTER() do { } while (0)

#undef FTS_FUNC_EXIT
#define FTS_FUNC_EXIT() do { } while (0)

#undef FTS_INFO
#define FTS_INFO(fmt, args...) no_printk(fmt, ##args)

#undef FTS_ERROR
#define FTS_ERROR(fmt, args...) no_printk(fmt, ##args)

#endif /* QUIET_LOGS_H */
