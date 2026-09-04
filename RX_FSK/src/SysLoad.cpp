/*
 * SysLoad.cpp - see SysLoad.h
 * SPDX-License-Identifier: GPL-2.0+
 */

#include <Arduino.h>
#include <esp_freertos_hooks.h>

#include "SysLoad.h"

/* The hooks run on the idle task of their own core, so each counter is only
   ever touched by one core. Nothing else writes them, so no lock is needed;
   volatile keeps the compiler from caching them across the sample. */
static volatile uint32_t idleTicks[2] = { 0, 0 };

static bool IRAM_ATTR idleHook0() { idleTicks[0]++; return true; }
static bool IRAM_ATTR idleHook1() { idleTicks[1]++; return true; }

#define SAMPLE_MS 1000

static uint32_t lastSample = 0;
static uint32_t idlePeak[2] = { 0, 0 };   /* highest ticks/s seen per core */
static int      coreLoad[2] = { -1, -1 };
static int      samples = 0;

void sysLoadSetup() {
  esp_register_freertos_idle_hook_for_cpu(idleHook0, 0);
  esp_register_freertos_idle_hook_for_cpu(idleHook1, 1);
  lastSample = millis();
}

void sysLoadTick() {
  uint32_t now = millis();
  uint32_t dt = now - lastSample;
  if (dt < SAMPLE_MS) return;
  lastSample = now;

  for (int c = 0; c < 2; c++) {
    uint32_t n = idleTicks[c];
    idleTicks[c] = 0;
    /* scale to ticks per second, so a late sample does not read as load */
    uint32_t rate = (uint32_t)((uint64_t)n * 1000 / dt);
    if (rate > idlePeak[c]) idlePeak[c] = rate;
    if (idlePeak[c] == 0) { coreLoad[c] = -1; continue; }
    int load = 100 - (int)((uint64_t)rate * 100 / idlePeak[c]);
    if (load < 0) load = 0;
    if (load > 100) load = 100;
    coreLoad[c] = load;
  }
  /* One sample cannot tell a busy core from a slow one: the first rate seen
     is by definition the peak, so it reads as 0 % until a quieter second
     turns up. Two samples is enough to stop reporting that first zero. */
  if (samples < 3) samples++;
}

int sysLoadCorePercent(int core) {
  if (core < 0 || core > 1 || samples < 3) return -1;
  return coreLoad[core];
}

int sysLoadCpuPercent() {
  if (samples < 3) return -1;
  int a = coreLoad[0], b = coreLoad[1];
  if (a < 0 && b < 0) return -1;
  if (a < 0) return b;
  if (b < 0) return a;
  return (a + b + 1) / 2;
}
