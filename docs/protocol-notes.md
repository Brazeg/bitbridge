# BitBridge Protocol Notes

## Bitchat BLE Protocol (Verified)

### UUIDs
- Service: `F47B5E2D-4A9E-4C5A-9B3F-8E1D2C3A4B5C`
- Characteristic: `A1B2C3D4-E5F6-4A5B-8C9D-0E1F2A3B4C5D`
- Sources: bitchat-web, pogen300 Wireshark, ESP-IDF #18034, hackerhouse

### Characteristic Properties
Confirmed via live connection:
- Read ✅
- Write ✅
- WriteWithoutResponse ✅
- Notify ✅
- Indicate ❌

### Packet Header (Binary)
```
Offset  Size  Field
0       1     Version (always 1)
1       1     Type
2       1     TTL
3       8     Timestamp (ms, little-endian)
11      1     Flags
12      8     SenderID (little-endian)
20+     var   Payload (encrypted)
```
Minimum header: 20 bytes

### Packet Types (Observed)
| Hex  | Name      | TTL | Frequency        |
|------|-----------|-----|------------------|
| 0x01 | HANDSHAKE | 7   | Every ~30-60s    |
| 0x21 | MESSAGE   | 0   | On chat activity |

### Flags (Observed)
| Bit  | Meaning       |
|------|---------------|
| 0x01 | HAS_RECIPIENT |
| 0x02 | HAS_SIGNATURE |
| 0x04 | IS_COMPRESSED |

All observed packets had Flags=0x02 (signed).

### Behavior Observations
- Packets always arrive in pairs (relay broadcast)
- SenderID consistent per phone across sessions
- Handshake packets sent automatically (app just needs to be open)
- No Noise handshake required for relay — just connect and subscribe
- Bitchat disconnects idle peers after ~1.5s if you don't discover services fast enough
- Phone uses BLE random address (changes between sessions)

## Connection Timing (Critical)
Order matters — go fast or get disconnected:
1. connect() 
2. setMTU(517) + delay(150ms)
3. getService()
4. getCharacteristic()
5. registerForNotify()

Total time budget: < 2 seconds from connect to subscribe.

## Known Issues
- MTU negotiation not taking effect — packets still 20 bytes
- Full Bitchat packets are ~164 bytes per Wireshark captures
- Need to investigate if Bluedroid MTU exchange is actually executing

## LoRa Radio (Verified)
- SX1276 initializes OK at 868.1 MHz, SF9, BW125, 14dBm
- No LoRa packets received (expected — different sync word from LoRaWAN)
- RadioLib 7.5.0 works with TTGO LoRa32 V1

## Hardware Notes
- Board: TTGO LoRa32 V1
- MCU: ESP32-D0WDQ6 rev 1.0, 240MHz dual-core
- USB: CP2102 (Silicon Labs driver needed on Windows)
- MAC: 84:0d:8e:07:3e:f0
- Flash: 4MB
- Free heap: ~351KB (before BLE), ~220KB (with BLE active)
- LoRa pins: NSS=18, RST=14, DIO0=26
- Crystal: 26MHz
