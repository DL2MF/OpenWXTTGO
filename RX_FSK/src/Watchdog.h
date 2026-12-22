/*
 * Watchdog.h
 * Task watchdog for the main loop and the sx1278 task, plus a reboot when
 * the heap stays too fragmented to recover.
 *
 * The Arduino core starts the task watchdog for the idle tasks only, so a
 * main loop or rx task stuck in an SPI transfer or a network read was never
 * noticed. A receiver that runs unattended for weeks is better off rebooting.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#ifndef Watchdog_h
#define Watchdog_h

/* Generous on purpose: loopWifiBackground() can spend a long time on the
   RS92 ephemeris download, and a false reboot is worse than a late one. */
#define WATCHDOG_TIMEOUT_S 120

/* Largest free heap block below which the receiver counts as starved, and
   how long it may stay there before it reboots. */
#define WATCHDOG_MIN_BLOCK 10240
#define WATCHDOG_STARVED_MS (10 * 60 * 1000UL)

/* Arm the watchdog and subscribe the calling task. Call at the end of
   setup() (that is the main loop task). */
void watchdogSetup();

/* Subscribe the calling task, e.g. at the start of sx1278Task. */
void watchdogAddTask();

/* Tell the watchdog the calling task is alive. */
void watchdogFeed();

/* Call from loop(): feeds the main loop task and checks the heap. */
void watchdogTick();

#endif
