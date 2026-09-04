/*
 * SysLoad.h
 * CPU load of the two cores, measured from the FreeRTOS idle tasks.
 *
 * The Arduino build has neither run-time stats nor the trace facility
 * compiled in, so uxTaskGetSystemState() cannot be asked how busy the chip
 * is. What is available is an idle hook per core: it runs whenever that core
 * has nothing else to do, so counting how often it runs measures idleness
 * directly. Load is that count against the highest rate the core has ever
 * managed - self-calibrating, and honest as long as the core has been idle
 * at least once, which it is within seconds of boot.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef SysLoad_h
#define SysLoad_h

/* Register the idle hooks. Call once from setup(). */
void sysLoadSetup();

/* Sample the counters. Call from loop(); it does its own timing and returns
   immediately in between. */
void sysLoadTick();

/* Combined load of both cores, 0..100, or -1 while still calibrating. */
int sysLoadCpuPercent();

/* Per core, 0..100 or -1. core is 0 or 1. */
int sysLoadCorePercent(int core);

#endif
