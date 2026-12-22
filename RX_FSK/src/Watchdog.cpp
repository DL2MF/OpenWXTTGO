/*
 * Watchdog.cpp
 * See Watchdog.h.
 *
 * SPDX-License-Identifier: GPL-2.0+
 */

#include <Arduino.h>
#include <esp_task_wdt.h>

#include "Watchdog.h"
#include "SondeStore.h"

static bool armed = false;

void watchdogSetup() {
  /* Already initialised by the core for the idle tasks; on ESP-IDF 4.4 a
     second init reconfigures the timeout and turns on the panic (= reboot). */
  esp_err_t err = esp_task_wdt_init(WATCHDOG_TIMEOUT_S, true);
  if (err != ESP_OK) {
    Serial.printf("Watchdog: init failed (%d), running without it\n", err);
    return;
  }
  armed = true;
  watchdogAddTask();
  Serial.printf("Watchdog: %d s for the main loop and the rx task\n", WATCHDOG_TIMEOUT_S);
}

void watchdogAddTask() {
  if (!armed) return;
  esp_err_t err = esp_task_wdt_add(NULL);
  if (err != ESP_OK && err != ESP_ERR_INVALID_ARG)   /* INVALID_ARG: already subscribed */
    Serial.printf("Watchdog: cannot subscribe task (%d)\n", err);
}

void watchdogFeed() {
  if (armed) esp_task_wdt_reset();
}

void watchdogTick() {
  watchdogFeed();

  static unsigned long starvedSince = 0;
  static unsigned long lastCheck = 0;
  if (millis() - lastCheck < 10000UL) return;
  lastCheck = millis();

  size_t block = ESP.getMaxAllocHeap();
  if (block >= WATCHDOG_MIN_BLOCK) { starvedSince = 0; return; }
  if (!starvedSince) {
    starvedSince = millis() ? millis() : 1;
    Serial.printf("Watchdog: largest free block only %u bytes\n", (unsigned)block);
    return;
  }
  if (millis() - starvedSince < WATCHDOG_STARVED_MS) return;

  Serial.printf("Watchdog: heap starved (largest block %u bytes) for %lu s, rebooting\n",
                (unsigned)block, (WATCHDOG_STARVED_MS / 1000));
  sondeStoreFlush(true);   /* keep the stored tracks */
  Serial.flush();
  ESP.restart();
}
