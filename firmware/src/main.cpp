/*
 * BitBridge Test 03 — BLE Sniffer v0.3
 *
 * Scans for Bitchat devices, connects, subscribes to notifications,
 * captures and parses live Bitchat packets.
 *
 * Results (2025-02-16):
 *   - Detects Bitchat phones reliably
 *   - Connects and subscribes without disconnection
 *   - Captures Type 0x01 (HANDSHAKE) every ~30-60s
 *   - Captures Type 0x21 (MESSAGE) on chat activity
 *   - All packets 20 bytes (MTU limitation — needs fix)
 *   - Stable connection 6+ minutes
 *   - Confirmed: Version=1, TTL=7, Flags=0x02 (HAS_SIGNATURE)
 *   - Confirmed: SenderID is consistent per phone
 *
 * Known issue: MTU stuck at 23 → packets truncated to 20 bytes.
 *              Full Bitchat packets are ~164 bytes.
 *
 * To use: copy this file to firmware/src/main.cpp and flash
 * No external BLE library needed — uses built-in ESP32 Bluedroid.
 */

#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEScan.h>
#include <BLEClient.h>

static BLEUUID serviceUUID("F47B5E2D-4A9E-4C5A-9B3F-8E1D2C3A4B5C");
static BLEUUID charUUID("A1B2C3D4-E5F6-4A5B-8C9D-0E1F2A3B4C5D");

static bool doConnect = false;
static bool connected = false;
static uint32_t packetsRX = 0;
static BLEAdvertisedDevice* targetDevice = nullptr;
static BLEClient* pClient = nullptr;

static void notifyCallback(BLERemoteCharacteristic* pChar,
                           uint8_t* pData, size_t length, bool isNotify) {
    packetsRX++;
    Serial.printf("\n[PKT] #%lu | %d bytes\n",
                  (unsigned long)packetsRX, (int)length);
    Serial.print("  HEX: ");
    for (size_t i = 0; i < length && i < 80; i++)
        Serial.printf("%02X ", pData[i]);
    Serial.println();

    if (length >= 20) {
        Serial.printf("  Version=%d Type=0x%02X TTL=%d Flags=0x%02X\n",
                      pData[0], pData[1], pData[2], pData[11]);
        uint64_t sid = 0;
        for (int i = 0; i < 8; i++)
            sid |= ((uint64_t)pData[12 + i]) << (i * 8);
        Serial.printf("  SenderID=%016llX\n", (unsigned long long)sid);
    }
    Serial.println();
}

class ClientCB : public BLEClientCallbacks {
    void onConnect(BLEClient* c) override {
        Serial.println("[BLE] Connected");
    }
    void onDisconnect(BLEClient* c) override {
        Serial.println("[BLE] DISCONNECTED");
        connected = false;
    }
};

bool connectToPeer() {
    Serial.printf("[CONN] Connecting to %s (RSSI=%d)...\n",
                  targetDevice->getAddress().toString().c_str(),
                  targetDevice->getRSSI());

    if (pClient) delete pClient;
    pClient = BLEDevice::createClient();
    pClient->setClientCallbacks(new ClientCB());

    if (!pClient->connect(targetDevice)) {
        Serial.println("[CONN] Connect FAILED");
        return false;
    }

    pClient->setMTU(517);
    delay(150);
    Serial.printf("[CONN] MTU after negotiation: %d\n", pClient->getMTU());

    BLERemoteService* pSvc = pClient->getService(serviceUUID);
    if (!pSvc) {
        Serial.println("[CONN] Service NOT found");
        pClient->disconnect();
        return false;
    }

    BLERemoteCharacteristic* pChar = pSvc->getCharacteristic(charUUID);
    if (!pChar) {
        Serial.println("[CONN] Char NOT found");
        pClient->disconnect();
        return false;
    }

    if (!pClient->isConnected()) {
        Serial.println("[CONN] Lost connection before subscribe!");
        return false;
    }

    Serial.println("[CONN] Service+Char found, subscribing NOW...");

    if (pChar->canNotify()) {
        pChar->registerForNotify(notifyCallback);

        if (pClient->isConnected()) {
            connected = true;
            Serial.println();
            Serial.println("==========================================");
            Serial.println("  SUBSCRIBED! Send a message in Bitchat!");
            Serial.println("==========================================");
            Serial.println();
            return true;
        }
    }

    Serial.println("[CONN] Subscribe failed or disconnected");
    return false;
}

class ScanCB : public BLEAdvertisedDeviceCallbacks {
    void onResult(BLEAdvertisedDevice dev) override {
        if (dev.haveServiceUUID() && dev.isAdvertisingService(serviceUUID)) {
            Serial.printf("\n[FOUND] Bitchat @ %s RSSI=%d\n",
                          dev.getAddress().toString().c_str(), dev.getRSSI());
            BLEDevice::getScan()->stop();
            if (targetDevice) delete targetDevice;
            targetDevice = new BLEAdvertisedDevice(dev);
            doConnect = true;
        }
    }
};

void setup() {
    Serial.begin(115200);
    delay(2000);

    Serial.println();
    Serial.println("================================");
    Serial.println("  BitBridge BLE Sniffer v0.3");
    Serial.println("================================");
    Serial.println("Phone RIGHT NEXT to board!");
    Serial.println();

    BLEDevice::init("BB-Sniff");
    BLEDevice::setMTU(517);

    BLEScan* pScan = BLEDevice::getScan();
    pScan->setAdvertisedDeviceCallbacks(new ScanCB());
    pScan->setActiveScan(true);
    pScan->setInterval(100);
    pScan->setWindow(99);
}

void loop() {
    if (doConnect) {
        doConnect = false;
        if (!connectToPeer()) {
            Serial.println("[RETRY] Will retry in 3s...");
            delay(3000);
        }
    }

    if (!connected && !doConnect) {
        Serial.println("[SCAN] Scanning...");
        BLEDevice::getScan()->start(8, false);
        delay(500);
    }

    if (connected) {
        static uint32_t last = 0;
        if (millis() - last > 10000) {
            last = millis();
            bool still = pClient && pClient->isConnected();
            Serial.printf("[STATUS] %lus | Packets=%lu | Connected=%s\n",
                          millis() / 1000, (unsigned long)packetsRX,
                          still ? "YES" : "LOST");
            if (!still) connected = false;
        }
    }

    delay(50);
}
