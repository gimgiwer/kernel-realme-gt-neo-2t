/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _ZRAM_SHIM_LINUX_BUG_H
#define _ZRAM_SHIM_LINUX_BUG_H

#ifndef BUILD_BUG_ON
#define BUILD_BUG_ON(condition) ((void)sizeof(char[1 - 2 * !!(condition)]))
#endif

#endif
