/*
 * BitBridge Test 01 — Board Alive
 * 
 * First test: proves USB/Serial chain works.
 * Result: TTGO LoRa32 V1, ESP32-D0WDQ6, 351KB free heap
 * Tested: 2025-02-16
 *
 * To use: copy this file to firmware/src/main.cpp and flash
 */

#include <Arduino.h>

void setup() {
    Serial.begin(115200);
    delay(2000);
    Serial.println();
    Serial.println("=========================");
    Serial.println("  BitBridge Board Test");
    Serial.println("  TTGO LoRa32 is ALIVE!");
    Serial.println("=========================");
}

void loop() {
    Serial.printf("Uptime: %lu seconds | Free heap: %lu bytes\n",
                  millis() / 1000, (unsigned long)ESP.getFreeHeap());
    delay(2000);
}
