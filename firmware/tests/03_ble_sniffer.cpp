// ============================================================================
// BitBridge BLE Sniffer v0.3
//
// This program runs on an ESP32 and acts as a BLE (Bluetooth Low Energy)
// client that connects to a phone running the Bitchat app. Once connected,
// it subscribes to notifications on a specific BLE characteristic and
// prints incoming packets (messages) to the serial monitor.
//
// Flow: Scan for Bitchat device -> Connect -> Find service -> Subscribe
//       -> Print incoming packets to Serial
// ============================================================================

#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEScan.h>
#include <BLEClient.h>

// UUIDs that identify the Bitchat BLE service and its message characteristic.
// These must match what the Bitchat app advertises on the phone.
static BLEUUID serviceUUID("F47B5E2D-4A9E-4C5A-9B3F-8E1D2C3A4B5C");
static BLEUUID charUUID("A1B2C3D4-E5F6-4A5B-8C9D-0E1F2A3B4C5D");

// Global state flags and counters
static bool doConnect = false;                    // Set to true when a target device is found and we should connect
static bool connected = false;                    // True when we're actively connected and subscribed
static uint32_t packetsRX = 0;                    // Running count of received packets
static BLEAdvertisedDevice* targetDevice = nullptr; // The Bitchat device we found during scanning
static BLEClient* pClient = nullptr;              // Our BLE client instance

// ---------------------------------------------------------------------------
// Notification callback — called every time the phone sends us a BLE
// notification (i.e., a Bitchat message packet).
// ---------------------------------------------------------------------------
static void notifyCallback(BLERemoteCharacteristic* pChar,
                           uint8_t* pData, size_t length, bool isNotify) {
    packetsRX++;

    // Print packet number and size
    Serial.printf("\n[PKT] #%lu | %d bytes\n",
                  (unsigned long)packetsRX, (int)length);

    // Dump raw bytes as hex (up to 80 bytes to avoid flooding the serial)
    Serial.print("  HEX: ");
    for (size_t i = 0; i < length && i < 80; i++)
        Serial.printf("%02X ", pData[i]);
    Serial.println();

    // If the packet is at least 20 bytes, parse the Bitchat header fields:
    //   byte 0  = protocol version
    //   byte 1  = message type
    //   byte 2  = TTL (time-to-live / hop count)
    //   byte 11 = flags
    //   bytes 12-19 = 8-byte sender ID (little-endian)
    if (length >= 20) {
        Serial.printf("  Version=%d Type=0x%02X TTL=%d Flags=0x%02X\n",
                      pData[0], pData[1], pData[2], pData[11]);

        // Reconstruct the 64-bit sender ID from 8 consecutive bytes (little-endian)
        uint64_t sid = 0;
        for (int i = 0; i < 8; i++)
            sid |= ((uint64_t)pData[12 + i]) << (i * 8);
        Serial.printf("  SenderID=%016llX\n", (unsigned long long)sid);
    }
    Serial.println();
}

// ---------------------------------------------------------------------------
// BLE client callbacks — handles connect/disconnect events at the BLE layer.
// ---------------------------------------------------------------------------
class ClientCB : public BLEClientCallbacks {
    void onConnect(BLEClient* c) override {
        Serial.println("[BLE] Connected");
    }
    void onDisconnect(BLEClient* c) override {
        Serial.println("[BLE] DISCONNECTED");
        connected = false; // Mark as disconnected so the main loop restarts scanning
    }
};

// ---------------------------------------------------------------------------
// connectToPeer()
//
// Attempts to connect to the discovered Bitchat device, find its service
// and characteristic, and subscribe for notifications. Returns true on
// success, false if any step fails.
// ---------------------------------------------------------------------------
bool connectToPeer() {
    Serial.printf("[CONN] Connecting to %s (RSSI=%d)...\n",
                  targetDevice->getAddress().toString().c_str(),
                  targetDevice->getRSSI());

    // Clean up any previous client before creating a new one
    if (pClient) delete pClient;
    pClient = BLEDevice::createClient();
    pClient->setClientCallbacks(new ClientCB());

    // Attempt the actual BLE connection to the phone
    if (!pClient->connect(targetDevice)) {
        Serial.println("[CONN] Connect FAILED");
        return false;
    }

    // Request a larger MTU (Maximum Transmission Unit) so we can receive
    // bigger packets in a single BLE transfer instead of fragmented chunks.
    // 517 is the max allowed by the BLE spec.
    pClient->setMTU(517);

    // Brief pause to let the MTU negotiation handshake complete
    delay(250);

    Serial.printf("[CONN] MTU after negotiation: %d\n", pClient->getMTU());

    // RACE THE CLOCK — Bitchat disconnects idle peers fast.
    // No delays, no reads, go straight to service -> char -> subscribe.

    // Look up the Bitchat service on the remote device
    BLERemoteService* pSvc = pClient->getService(serviceUUID);
    if (!pSvc) {
        Serial.println("[CONN] Service NOT found");
        pClient->disconnect();
        return false;
    }

    // Look up the message characteristic within the service
    BLERemoteCharacteristic* pChar = pSvc->getCharacteristic(charUUID);
    if (!pChar) {
        Serial.println("[CONN] Char NOT found");
        pClient->disconnect();
        return false;
    }

    // Verify we haven't been dropped before we try to write the CCCD
    // (Client Characteristic Configuration Descriptor — needed to enable notifications)
    if (!pClient->isConnected()) {
        Serial.println("[CONN] Lost connection before subscribe!");
        return false;
    }

    Serial.println("[CONN] Service+Char found, subscribing NOW...");

    // Subscribe to notifications if the characteristic supports them
    if (pChar->canNotify()) {
        pChar->registerForNotify(notifyCallback);

        // Final connection check — if we're still connected, we're good to go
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

// ---------------------------------------------------------------------------
// BLE scan callback — called for every BLE advertisement the ESP32 hears.
// We only care about devices advertising the Bitchat service UUID.
// ---------------------------------------------------------------------------
class ScanCB : public BLEAdvertisedDeviceCallbacks {
    void onResult(BLEAdvertisedDevice dev) override {
        // Check if this device is advertising the Bitchat service
        if (dev.haveServiceUUID() && dev.isAdvertisingService(serviceUUID)) {
            Serial.printf("\n[FOUND] Bitchat @ %s RSSI=%d\n",
                          dev.getAddress().toString().c_str(), dev.getRSSI());

            BLEDevice::getScan()->stop();  // Stop scanning, we found our target

            // Save a copy of the discovered device for connectToPeer() to use
            if (targetDevice) delete targetDevice;
            targetDevice = new BLEAdvertisedDevice(dev);
            doConnect = true; // Signal the main loop to initiate connection
        }
    }
};

// ---------------------------------------------------------------------------
// setup() — runs once at boot. Initializes serial output and BLE scanning.
// ---------------------------------------------------------------------------
void setup() {
    Serial.begin(115200); // Start serial at 115200 baud for debug output
    delay(2000);          // Wait for serial monitor to connect

    Serial.println();
    Serial.println("================================");
    Serial.println("  BitBridge BLE Sniffer v0.3");
    Serial.println("================================");
    Serial.println("Phone RIGHT NEXT to board!");
    Serial.println();

    // Initialize BLE with a device name (visible to other BLE devices)
    BLEDevice::init("BB-Sniff");
    BLEDevice::setMTU(517); // Set our preferred MTU globally

    // Configure BLE scanning parameters
    BLEScan* pScan = BLEDevice::getScan();
    pScan->setAdvertisedDeviceCallbacks(new ScanCB()); // Register our scan callback
    pScan->setActiveScan(true);  // Active scan gets more info (scan response data)
    pScan->setInterval(100);     // Scan interval in ms (how often to scan)
    pScan->setWindow(99);        // Scan window in ms (nearly continuous scanning)
}

// ---------------------------------------------------------------------------
// loop() — main loop. Handles three states:
//   1. doConnect is true  -> attempt to connect to the discovered device
//   2. not connected      -> keep scanning for Bitchat devices
//   3. connected          -> print a status update every 10 seconds
// ---------------------------------------------------------------------------
void loop() {
    // State 1: A device was found during scanning, try to connect
    if (doConnect) {
        doConnect = false;
        if (!connectToPeer()) {
            Serial.println("[RETRY] Will retry in 3s...");
            delay(3000); // Wait before rescanning
        }
    }

    // State 2: Not connected and no pending connection — keep scanning
    if (!connected && !doConnect) {
        Serial.println("[SCAN] Scanning...");
        BLEDevice::getScan()->start(8, false); // Scan for 8 seconds, don't clear previous results
        delay(500);
    }

    // State 3: Connected — periodically print status every 10 seconds
    if (connected) {
        static uint32_t last = 0; // Tracks when we last printed status
        if (millis() - last > 10000) {
            last = millis();
            bool still = pClient && pClient->isConnected();
            Serial.printf("[STATUS] %lus | Packets=%lu | Connected=%s\n",
                          millis() / 1000, (unsigned long)packetsRX,
                          still ? "YES" : "LOST");
            if (!still) connected = false; // Connection lost, will rescan next loop
        }
    }

    delay(50); // Small delay to avoid busy-looping and give BLE stack breathing room
}