/*
 * BitBridge Test 02 — LoRa Scanner
 *
 * Initializes SX1276 and listens for LoRa packets on EU 868MHz.
 * Result: SX1276 init OK, no packets received (expected — different
 *         sync word/SF from LoRaWAN infrastructure)
 * Tested: 2025-02-16
 *
 * To use: copy this file to firmware/src/main.cpp and flash
 * Requires: RadioLib in platformio.ini lib_deps
 */

#include <Arduino.h>
#include <SPI.h>
#include <RadioLib.h>

// TTGO LoRa32 V1 SX1276 pin mapping
#define LORA_CS    18
#define LORA_RST   14
#define LORA_DIO0  26

SX1276 radio = new Module(LORA_CS, LORA_DIO0, LORA_RST);

uint32_t packetsReceived = 0;

void setup() {
    Serial.begin(115200);
    delay(2000);

    Serial.println("================================");
    Serial.println("  BitBridge LoRa Scanner");
    Serial.println("  Listening on EU 868MHz band");
    Serial.println("================================");

    Serial.print("[LORA] Initializing SX1276... ");
    int state = radio.begin(
        868.1,    // frequency MHz
        125.0,    // bandwidth kHz
        9,        // spreading factor
        7,        // coding rate 4/7
        0x12,     // sync word (LoRa default)
        10,       // output power dBm
        8         // preamble length
    );

    if (state == RADIOLIB_ERR_NONE) {
        Serial.println("OK!");
    } else {
        Serial.printf("FAILED! Error code: %d\n", state);
        Serial.println("Check: Is this board really a LoRa model?");
        Serial.println("Halting.");
        while (true) delay(1000);
    }

    Serial.printf("[LORA] Frequency : 868.1 MHz\n");
    Serial.printf("[LORA] Bandwidth : 125 kHz\n");
    Serial.printf("[LORA] SF        : 9\n");
    Serial.println();
    Serial.println("Listening for LoRa packets...");
    Serial.println("(If nothing appears in 2-3 min, we'll try other frequencies)");
    Serial.println();
}

void loop() {
    byte data[256];
    int state = radio.receive(data, 0);

    if (state == RADIOLIB_ERR_NONE) {
        packetsReceived++;
        int len = radio.getPacketLength();
        float rssi = radio.getRSSI();
        float snr = radio.getSNR();

        Serial.println("========== PACKET RECEIVED ==========");
        Serial.printf("  Count : #%lu\n", (unsigned long)packetsReceived);
        Serial.printf("  Length: %d bytes\n", len);
        Serial.printf("  RSSI  : %.1f dBm\n", rssi);
        Serial.printf("  SNR   : %.1f dB\n", snr);
        Serial.print("  Hex   : ");
        for (int i = 0; i < len && i < 64; i++) {
            Serial.printf("%02X ", data[i]);
        }
        Serial.println();
        Serial.println("=====================================");
        Serial.println();

    } else if (state == RADIOLIB_ERR_RX_TIMEOUT) {
        static uint32_t dots = 0;
        if (dots++ % 12 == 0) {
            Serial.printf("[SCAN] Listening... (%lu sec, %lu packets so far)\n",
                          millis() / 1000, (unsigned long)packetsReceived);
        }
    } else {
        Serial.printf("[LORA] Receive error: %d\n", state);
    }
}
