# Bitchat LoRa Bridge — Implementation Plan

## 1. Goal

Build firmware for **two Heltec WiFi LoRa 32 V3** boards that relay Bitchat BLE mesh packets over LoRa radio, enabling Bitchat communication between phones that are kilometers apart instead of the 30m BLE limit.

```
Phone A ←BLE→ [ESP32 Bridge A] ←LoRa 868MHz→ [ESP32 Bridge B] ←BLE→ Phone B
  30m range                    1-5km range                      30m range
```

---

## 2. Research Findings — What We Know

### 2.1 Bitchat BLE Protocol (Verified from 4 independent sources)

**Sources:** pogen300 Medium security writeup (Wireshark captures), ESP-IDF issue #18034, bitchat-web repo, DeepWiki/BLEService.swift analysis.

| Parameter | Value |
|-----------|-------|
| Service UUID | `F47B5E2D-4A9E-4C5A-9B3F-8E1D2C3A4B5C` |
| Characteristic UUID | `A1B2C3D4-E5F6-4A5B-8C9D-0E1F2A3B4C5D` |
| Characteristic Properties | WriteWithoutResponse (0x04) \| Notify (0x10) |
| Max fragment size | ~512 bytes (device MTU dependent) |
| TTL default | 7 hops, decremented per relay |
| Relay jitter | 8-25ms random delay |
| Deduplication | Bloom filter + content hash + ingress tracking |
| Ingress expiry | 3 seconds |
| Fragment stall timeout | 250ms |

**BitchatPacket binary layout** (from Wireshark captures):

```
┌─────────┬──────┬───────┬───────────┬───────┬──────────┬─────────┬──────────────────┐
│ Version │ Type │ TTL   │ Timestamp │ Flags │ SenderID │ [RecipID]│ Content/Payload  │
│ 1 byte  │1 byte│1 byte │ 8 bytes   │1 byte │ 8 bytes  │ optional │ variable         │
└─────────┴──────┴───────┴───────────┴───────┴──────────┴─────────┴──────────────────┘
```

- **Flags byte**: 0x01=hasRecipient, 0x02=hasSignature, 0x04=isCompressed
- **Typical packet size**: ~164 bytes (observed in hackerhouse debug logs)
- **Signature**: Ed25519 over Content field only (optional, header unprotected)
- **Private messages**: AES-GCM encrypted payload using session key from handshake

**BLE Operations Flow:**
1. **Advertise** service UUID with PeerID as device name
2. **Scan** filtering on service UUID
3. **Connect** to discovered GATT servers
4. **Handshake**: Exchange public keys via GATT write/notify → derive session key
5. **Relay**: Forward packets via write-without-response, decrement TTL

**Critical insight for bridge design**: Relay nodes forward opaque encrypted packets WITHOUT decrypting them. The bridge never needs to understand payload contents — it only reads the header to manage TTL and deduplication, then passes the binary blob onward. This is explicitly confirmed by ScreamingEagle's relay: "No Encryption/Decryption: Relay doesn't touch content—pure forwarding for privacy."

### 2.2 Existing ESP32 Bitchat Implementations

| Repo | What It Does | Platform | Stars | Relevance |
|------|-------------|----------|-------|-----------|
| **ScreamingEagleUSA/bitchat-esp32** | Arduino BLE relay — scan, connect, forward packets, TTL mgmt, dedup, store-and-forward, fragmentation | ESP32-WROOM-32, Arduino IDE | 20 | **PRIMARY BASE** — our starting point |
| **hackerhouse-opensource/bitchat-esp32** | Full Bitchat client — Noise XX handshake, decrypt, IRC terminal, packet dissector | ESP32-C6, Zephyr RTOS | 13 | **Protocol reference** — packet format, handshake flow |
| **bitchatz/bitchatz-cpp** | Cross-platform C++ client with architecture docs | Desktop (CMake), macOS/Linux | 57 | **Architecture reference** — clean protocol docs |
| **ervan0707/bitchat-web** | Web Bluetooth Bitchat client | Browser (Web BLE API) | — | **UUID confirmation** — same UUIDs verified |

### 2.3 Hardware Selection

**Recommended: Heltec WiFi LoRa 32 V3 (868MHz EU version)**

| Spec | Value |
|------|-------|
| MCU | ESP32-S3FN8 (dual-core 240MHz, 512KB SRAM, 8MB Flash) |
| LoRa | Semtech SX1262 (863-928MHz) |
| BLE | Bluetooth 5.0 LE (built-in) |
| Display | 0.96" OLED SSD1306 (128x64) |
| Power | USB-C + LiPo battery charging (SH1.25 connector) |
| Deep sleep | ~24µA |

**Why V3 over V4:**
- V3 is cheaper (~€20-25 per board vs ~€30-35 for V4)
- V3 has 623-star community library (`heltec_unofficial`) with battle-tested examples
- V4's main upgrade is 2MB PSRAM (needed for WiFi+BLE simultaneous, but we only use BLE+LoRa)
- V4's 28dBm TX power exceeds EU 868MHz limit (14dBm/25mW) — wasted capability in Germany
- V3 and V4 are pin-compatible — firmware works on both

**Availability on Amazon.de:**
Sparkleiot 2-pack with 868MHz SMA antennas — available via Amazon Fulfillment (DE warehouse). Reviews confirm Meshtastic compatibility (same SX1262+ESP32-S3 stack we use).

**Heltec V3 pin mapping for LoRa (SX1262):**

| Signal | GPIO |
|--------|------|
| NSS (CS) | 8 |
| RST (NRST) | 12 |
| DIO1 (IRQ) | 14 |
| BUSY | 13 |
| SCK | 9 |
| MISO | 11 |
| MOSI | 10 |

**OLED pin mapping:**

| Signal | GPIO |
|--------|------|
| SCL | 18 |
| SDA | 17 |
| RST | 21 |

**Shopping list:**

| Item | Qty | Est. Price |
|------|-----|-----------|
| Heltec LoRa32 V3 868MHz (2-pack with antennas) | 1 | ~€45-55 |
| USB-C cables | 2 | ~€8 |
| 3.7V LiPo battery 1100mAh (optional, for field test) | 2 | ~€12 |
| **Total** | | **~€65-75** |

### 2.4 LoRa Constraints (EU 868MHz)

| Parameter | Value | Impact |
|-----------|-------|--------|
| Max packet size | **256 bytes** | Bitchat packets ~164 bytes → **fits in ONE LoRa packet** ✅ |
| EU power limit | 25mW (14dBm) ERP | Heltec V3 max 22dBm, must configure to 14dBm |
| Duty cycle (ETSI) | **1%** on 868.0-868.6MHz sub-band | ~36 seconds TX per hour. At SF7/BW125: one 164-byte packet ≈ 100ms → ~360 packets/hour max |
| Spreading Factor | SF7 (fastest) to SF12 (longest range) | SF7: ~5.5kbps, range 2-3km urban. SF9: ~1kbps, 3-5km. SF12: ~300bps, 5-10km |
| Bandwidth | 125kHz (standard) | Lower BW = more range but slower |
| License | **None required** (ETSI EN 300 220) | Free to use in Germany |

**LoRa SF selection for Bitchat:**
- SF7/BW125: 164 bytes ≈ 72ms airtime → ~500 msgs/hour within duty cycle → **best for high-traffic urban**
- SF9/BW125: 164 bytes ≈ 250ms airtime → ~144 msgs/hour → **good balance range/throughput**
- SF12/BW125: 164 bytes ≈ 1.8s airtime → ~20 msgs/hour → **max range, low throughput**

Default recommendation: **SF9** as default (3-5km range, reasonable throughput). Configurable.

### 2.5 Software Stack

| Library | Purpose | Why |
|---------|---------|-----|
| **heltec_unofficial** (`ropg/heltec_esp32_lora_v3`) | Board init, RadioLib wrapper, OLED, power management | 623 stars, handles all Heltec V3 pin config, auto-installs RadioLib |
| **NimBLE-Arduino** (`h2zero/NimBLE-Arduino`) | BLE Central + Peripheral simultaneously | 50% less flash/RAM than default BLE stack. Supports all 4 roles concurrently. Drop-in API replacement. |
| **RadioLib** (via heltec_unofficial) | SX1262 LoRa radio control | Industry standard, all RadioLib SX1262 examples work with heltec_unofficial |

**Why NimBLE over default ESP32 BLE:**
- Default `BLEDevice.h` uses Bluedroid — heavy, no true simultaneous Central+Peripheral
- NimBLE supports all 4 BLE roles concurrently (Broadcaster, Observer, Peripheral, Central)
- Up to 32 simultaneous connections
- ScreamingEagle's relay uses default BLEDevice.h — we'll port to NimBLE for reliability

**PlatformIO configuration:**
```ini
[env:heltec_wifi_lora_32_V3]
platform = espressif32
board = heltec_wifi_lora_32_V3
framework = arduino
lib_deps =
    ropg/Heltec ESP32 LoRa v3
    h2zero/NimBLE-Arduino
monitor_speed = 115200
```

---

## 3. Architecture

### 3.1 System Overview

```
                    BRIDGE A                                    BRIDGE B
┌──────────────────────────────────┐      ┌──────────────────────────────────┐
│                                  │      │                                  │
│  ┌──────────┐    ┌───────────┐   │ LoRa │   ┌───────────┐    ┌──────────┐ │
│  │BLE Module│    │Packet Queue│───│──────│───│Packet Queue│    │BLE Module│ │
│  │(NimBLE)  │───▶│  + Dedup   │   │868MHz│   │  + Dedup   │◀──│(NimBLE)  │ │
│  │          │◀──│           │   │      │   │           │───▶│          │ │
│  │Central + │    │BLE→LoRa   │   │      │   │LoRa→BLE   │    │Central + │ │
│  │Peripheral│    │LoRa→BLE   │   │      │   │BLE→LoRa   │    │Peripheral│ │
│  └──────────┘    └───────────┘   │      │   └───────────┘    └──────────┘ │
│                                  │      │                                  │
│  ┌──────────┐    ┌───────────┐   │      │   ┌───────────┐    ┌──────────┐ │
│  │LoRa Radio│    │   OLED    │   │      │   │   OLED    │    │LoRa Radio│ │
│  │(SX1262)  │    │  Status   │   │      │   │  Status   │    │(SX1262)  │ │
│  └──────────┘    └───────────┘   │      │   └───────────┘    └──────────┘ │
└──────────────────────────────────┘      └──────────────────────────────────┘
```

### 3.2 LoRa Frame Format

The bridge wraps raw Bitchat BLE packets in a minimal LoRa envelope:

```
┌────────┬─────────┬──────────┬────────────────────────────┐
│ MAGIC  │ FLAGS   │ LENGTH   │ BITCHAT_PACKET (raw bytes) │
│ 0xBC4C │ 1 byte  │ 2 bytes  │ variable (max 251 bytes)   │
│ 2 bytes│         │ (LE)     │                            │
└────────┴─────────┴──────────┴────────────────────────────┘
Total overhead: 5 bytes → 256 - 5 = 251 bytes max payload
```

- **MAGIC** `0xBC4C` ("BC" for BitChat + "LC" for LoRa Channel): Identifies bridge packets, prevents processing non-bridge LoRa traffic
- **FLAGS**: Bit 0 = fragmented (for future use), Bits 1-7 = reserved
- **LENGTH**: Actual Bitchat packet length (little-endian)
- **BITCHAT_PACKET**: Raw binary, byte-for-byte identical to what was received over BLE

The bridge does NOT modify the Bitchat packet in any way — it's an opaque transport tunnel. TTL management happens at the BLE layer when the packet re-enters the mesh.

### 3.3 Packet Flow (BLE → LoRa → BLE)

```
Phone A sends message
    │
    ▼
Bridge A BLE Peripheral receives write-without-response
    │
    ▼
Parse Bitchat header: extract senderID + timestamp + type for dedup
    │
    ├── Already seen? → DROP
    │
    ▼
Add to dedup cache (key = hash(senderID + timestamp + type), TTL = 30s)
    │
    ▼
Wrap in LoRa frame: MAGIC + FLAGS + LENGTH + raw_packet
    │
    ▼
Queue for LoRa TX (respect duty cycle timer)
    │
    ▼
SX1262 transmits on 868.1MHz
    │
    ▼ (1-5km over air)
    │
Bridge B SX1262 receives LoRa packet
    │
    ▼
Validate MAGIC bytes (0xBC4C)
    │
    ├── Invalid magic? → DROP (not our protocol)
    │
    ▼
Extract Bitchat packet, check dedup cache
    │
    ├── Already seen? → DROP
    │
    ▼
Forward to all connected BLE peers via write-without-response
    │
    ▼
Phone B receives message via BLE notification
```

### 3.4 Deduplication Strategy

Three-layer dedup to prevent echo loops:

1. **BLE-side dedup** (from ScreamingEagle): Hash of senderID + timestamp + type, 30s cache
2. **LoRa-side dedup**: Same hash, separate cache — prevents LoRa→BLE→LoRa echo
3. **Ingress tracking**: Tag each packet with source (BLE or LoRa), never retransmit to same medium it arrived from

```
BLE packet arrives → check BLE dedup cache → add to LoRa TX queue
                                            → do NOT add to BLE relay queue

LoRa packet arrives → check LoRa dedup cache → add to BLE relay queue
                                              → do NOT add to LoRa TX queue
```

---

## 4. Implementation Phases

### Phase 0: Environment Setup (Day 1)

**Goal:** Development environment ready, boards flashing.

1. Install PlatformIO (VS Code extension) or Arduino IDE 2.x
2. Add ESP32 board support URL: `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
3. Install board: "Heltec WiFi LoRa 32(V3)"
4. Install libraries: `heltec_unofficial`, `NimBLE-Arduino`
5. Flash "Hello World" — OLED displays text, Serial prints
6. Flash LoRa TX/RX test — two boards ping each other

**Validation:** Both boards show text on OLED, Serial monitor shows debug, LoRa ping works.

### Phase 1: BLE Sniffer (Days 2-4)

**Goal:** Prove ESP32-S3 can detect Bitchat phones and receive packets.

**Tasks:**
1. Initialize NimBLE in Central (scanner) role
2. Scan for BLE advertisements filtering on service UUID `F47B5E2D-...`
3. Connect to discovered Bitchat peripheral
4. Discover GATT service and characteristic
5. Subscribe to notifications on characteristic `A1B2C3D4-...`
6. Log received raw bytes to Serial (hex dump)
7. Parse Bitchat header: version, type, TTL, timestamp, senderID
8. Display on OLED: "Found: [PeerID]", "PKT: [type] TTL=[n]"

**Key code structure:**
```cpp
#include <heltec_unofficial.h>
#include <NimBLEDevice.h>

static BLEUUID serviceUUID("F47B5E2D-4A9E-4C5A-9B3F-8E1D2C3A4B5C");
static BLEUUID charUUID("A1B2C3D4-E5F6-4A5B-8C9D-0E1F2A3B4C5D");

// Scan callback — when Bitchat device found
// Connect callback — discover service → subscribe to characteristic
// Notify callback — raw packet received → parse header → log
```

**Risk: Bitchat may require handshake before sending relay packets.**
- Test first in stealth/passive mode — just subscribe and listen
- If no packets received without handshake, check if public channel broadcast packets flow without handshake (they should, per the relay design — relay nodes don't handshake with every peer)
- Fallback: Implement minimal key exchange (copy from hackerhouse repo)

**Validation:** Serial monitor shows hex dumps of Bitchat packets when phone is nearby with Bitchat open.

### Phase 2: LoRa Transport (Days 5-7)

**Goal:** Two ESP32s relay raw bytes over LoRa.

**Tasks:**
1. Configure SX1262 via heltec_unofficial/RadioLib:
   - Frequency: 868.1 MHz
   - Spreading Factor: 9
   - Bandwidth: 125 kHz
   - Coding Rate: 4/5
   - TX Power: 14 dBm (EU legal max)
   - Preamble: 8 symbols
   - CRC: enabled
2. Implement LoRa frame encoding: MAGIC + FLAGS + LEN + payload
3. Board A: Serial input → wrap in LoRa frame → transmit
4. Board B: Receive → validate magic → extract payload → Serial output
5. Add RSSI/SNR display on OLED
6. Implement duty cycle tracker (1% enforcement)

**Duty cycle enforcement:**
```cpp
class DutyCycleTracker {
    uint32_t txTimeMs = 0;        // TX time in current window
    uint32_t windowStartMs = 0;   // Start of current 1-hour window
    static const uint32_t WINDOW_MS = 3600000;  // 1 hour
    static const uint32_t MAX_TX_MS = 36000;    // 1% of 1 hour

    bool canTransmit(uint32_t packetAirtimeMs) {
        rollWindow();
        return (txTimeMs + packetAirtimeMs) <= MAX_TX_MS;
    }
};
```

**Validation:** Type message on Board A serial → appears on Board B serial. OLED shows RSSI. Boards 10m apart, then 100m, then 500m+.

### Phase 3: BLE Peripheral — Re-broadcast (Days 8-12)

**Goal:** Bridge acts as a Bitchat peer that phones can discover and receive packets from.

This is the **hardest phase** — the ESP32 must act as a convincing Bitchat BLE peripheral.

**Tasks:**
1. Initialize NimBLE in dual role (Central + Peripheral simultaneously)
2. Create GATT server advertising service UUID `F47B5E2D-...`
3. Create characteristic `A1B2C3D4-...` with WriteWithoutResponse + Notify
4. Handle incoming writes (packets from phones) → queue for LoRa TX
5. When LoRa packet received → notify all connected BLE clients
6. Implement dedup across both BLE and LoRa paths
7. Set device name to a bridge identifier (e.g., "BC-LR-XXXX" where XXXX is random)

**NimBLE simultaneous Central+Peripheral:**
```cpp
// Start as peripheral (server)
NimBLEServer* pServer = NimBLEDevice::createServer();
NimBLEService* pService = pServer->createService(serviceUUID);
NimBLECharacteristic* pChar = pService->createCharacteristic(
    charUUID,
    NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::NOTIFY
);
pChar->setCallbacks(new BridgeCharCallbacks());  // handle writes
pService->start();

NimBLEAdvertising* pAdv = NimBLEDevice::getAdvertising();
pAdv->addServiceUUID(serviceUUID);
pAdv->start();

// Simultaneously start as central (client)
NimBLEScan* pScan = NimBLEDevice::getScan();
pScan->setAdvertisedDeviceCallbacks(new ScanCallbacks());
pScan->setActiveScan(true);
pScan->start(0, false);  // scan forever
```

**Open question: Does Bitchat require Noise handshake before accepting relay?**
- Public channel messages and relay packets appear to flow without per-peer handshake
- The bridge acts as a "dumb relay" — phones see it as another mesh node
- If Bitchat rejects packets from non-handshaked peers, we need to implement minimal handshake response (the hackerhouse repo has this in C)
- **Test early in Phase 1** — if sniffing works without handshake, relay will too

**Validation:** End-to-end test: Phone A → BLE → Bridge A → LoRa → Bridge B → BLE → Phone B. Both phones see each other's messages in Bitchat.

### Phase 4: Integration & Field Test (Days 13-15)

**Goal:** Reliable operation in real Berlin conditions.

**Tasks:**
1. Combine BLE sniffer + LoRa transport + BLE peripheral into single firmware
2. Add OLED status dashboard:
   ```
   ┌──────────────────────┐
   │ BC-LR Bridge  SF9    │
   │ BLE: 2 peers  LoRa OK│
   │ TX: 47  RX: 52       │
   │ RSSI:-87 SNR:7.2     │
   │ Duty: 12%/36s used   │
   │ Uptime: 2h 14m       │
   └──────────────────────┘
   ```
3. Field test locations in Berlin:
   - Short range: Two ends of a park (500m)
   - Medium range: Across Spree river (1-2km)
   - Long range: Elevated point (Teufelsberg?) to city (3-5km)
4. Measure: delivery rate, latency, RSSI at distance, battery life
5. Tune SF/BW based on results

**Validation:** Sustained Bitchat conversation between two phones 1km+ apart using bridge pair.

### Phase 5: Polish & Release (Days 16-20)

**Goal:** Open-source release-ready code + documentation.

**Tasks:**
1. Clean code: consistent naming, comments, license headers
2. Configuration system: SF, frequency, TX power, bridge name via Serial commands or `#define`
3. GitHub repo:
   - README with photos, wiring (none needed — all on-board), flash instructions
   - Architecture diagram
   - Range test results with photos
   - BOM and Amazon.de/AliExpress links
4. 3D-printable case design (optional — Heltec V3 cases already exist on Thingiverse)
5. Post results on Bitchat Issue #180 with working code
6. Write blog post / tweet thread

---

## 5. Risk Register

| Risk | Probability | Impact | Mitigation |
|------|-------------|--------|------------|
| Bitchat requires Noise handshake before relay | Medium | High | Test in Phase 1. Fallback: implement minimal handshake from hackerhouse code |
| NimBLE Central+Peripheral unstable on ESP32-S3 | Low | High | NimBLE explicitly supports all 4 roles. Meshtastic runs NimBLE on same chip. Fallback: use default BLEDevice.h |
| Bitchat rejects non-phone peers | Medium | High | Set device name format to match Bitchat PeerID pattern. If still rejected, study BLEService.swift filtering logic |
| LoRa packet too large (>256 bytes) | Low | Medium | Typical Bitchat packets are ~164 bytes. Fragments would need LoRa-level fragmentation (add in Phase 5) |
| EU duty cycle limits throughput | Certain | Low | 360+ msgs/hour at SF7 is more than enough for chat. Display remaining duty budget on OLED |
| BLE+LoRa radio contention on ESP32-S3 | Low | Medium | BLE uses 2.4GHz, LoRa uses 868MHz — completely separate radios, no interference. SPI bus shared but arbitrated by software |

---

## 6. What We Take From Each Repo

### From ScreamingEagleUSA/bitchat-esp32 (BASE):
- ✅ Full BLE relay logic: scan → connect → parse → dedup → TTL → forward
- ✅ Service UUID and characteristic UUID (confirmed correct)
- ✅ Fragmentation handling for large packets
- ✅ Store-and-forward cache (12hr, 100 msgs)
- ✅ Arduino framework — same as our target
- ⚠️ Port from `BLEDevice.h` to NimBLE for dual-role support
- ⚠️ Port from ESP32-WROOM to ESP32-S3 (pin differences)

### From hackerhouse-opensource/bitchat-esp32 (REFERENCE):
- ✅ Exact Bitchat packet binary format (hex dumps in README)
- ✅ GATT characteristic handle discovery flow
- ✅ Noise XX handshake implementation (if needed)
- ✅ Stealth mode concept (monitor without advertising)
- ❌ Don't use Zephyr RTOS — too complex for this project
- ❌ Don't use ESP32-C6 — no LoRa radio

### From bitchatz/bitchatz-cpp (DOCS):
- ✅ Protocol documentation (architecture.md, protocol.md)
- ✅ Clean code patterns for separating BLE from protocol logic
- ❌ Desktop-only BLE stacks (CoreBluetooth/BlueZ) — not portable to ESP32

### From pogen300 Medium writeup (PROTOCOL SPEC):
- ✅ BitchatPacket layout from Wireshark (most detailed source)
- ✅ Flags byte interpretation (hasRecipient, hasSignature, isCompressed)
- ✅ Handshake packet structure
- ✅ Channel command format
- ✅ Security limitations we should be aware of

### We build new:
- 🆕 LoRa frame format (MAGIC + FLAGS + LEN + payload)
- 🆕 LoRa TX/RX using RadioLib via heltec_unofficial
- 🆕 Bidirectional packet queue (BLE↔LoRa)
- 🆕 Three-layer deduplication (BLE, LoRa, ingress)
- 🆕 EU duty cycle enforcement
- 🆕 OLED status dashboard
- 🆕 Configuration system

---

## 7. Project Structure

```
bitchat-lora-bridge/
├── src/
│   ├── main.cpp              # Setup + main loop
│   ├── config.h              # All constants, pins, UUIDs
│   ├── ble_bridge.h/.cpp     # NimBLE Central+Peripheral logic
│   ├── lora_bridge.h/.cpp    # LoRa TX/RX, frame encode/decode
│   ├── packet_queue.h/.cpp   # Thread-safe queue, dedup cache
│   ├── duty_cycle.h/.cpp     # EU 868MHz duty cycle tracker
│   └── display.h/.cpp        # OLED status dashboard
├── platformio.ini
├── README.md
├── LICENSE                    # Unlicense (matching Bitchat)
├── docs/
│   ├── architecture.md
│   ├── protocol.md
│   ├── range-tests.md
│   └── build-your-own.md     # Hardware BOM + flash guide
└── hardware/
    └── case/                  # 3D print files (later)
```

---

## 8. Success Criteria

| Milestone | Definition of Done |
|-----------|-------------------|
| Phase 1 | Serial monitor shows Bitchat packet hex dumps when phone nearby |
| Phase 2 | Two boards exchange LoRa messages at 500m+ |
| Phase 3 | Phone A and Phone B exchange Bitchat messages through bridge pair |
| Phase 4 | 1km+ sustained conversation in Berlin, <5s message latency |
| Phase 5 | GitHub repo with README, working firmware, flash instructions |

---

## 9. Immediate Next Steps

1. **Order hardware**: 2x Heltec WiFi LoRa 32 V3 868MHz + antennas from Amazon.de
2. **Install Bitchat**: iOS App Store or Android (for testing)
3. **Set up PlatformIO**: VS Code + ESP32 board support
4. **Clone reference repos**: ScreamingEagle relay + hackerhouse client (read source)
5. **Start Phase 0**: Flash OLED test + LoRa ping test on both boards
6. **Start Phase 1**: Port ScreamingEagle's BLE scan logic to NimBLE

---

## 10. Business Path (Post-MVP)

**Open source firmware** → community adoption → hardware product:

1. **v1.0**: Basic bridge (this plan). Open source on GitHub.
2. **Post on Issue #180**: Show working demo, get community feedback.
3. **"Build Your Own" website**: BOM, flash guide, 3D case files. Donation button.
4. **Pre-flashed hardware kit**: Heltec V3 + antenna + case + battery, flashed and configured. Sell at €60-80 (vs €25 board cost). Margin covers assembly, testing, support, shipping.
5. **Expanded features**: Multi-hop LoRa mesh (bridges relay to bridges), message priority/voting system, web dashboard via WiFi, solar-powered outdoor enclosure.
