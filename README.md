# BitBridge 🌉📡

**Transparent LoRa bridge for Bitchat — extend mesh range from 30m to kilometers.**

No extra hardware for users. Just install Bitchat. Bridges are community infrastructure.

```
Phone A ←BLE→ [Bridge A] ═══LoRa 868MHz═══ [Bridge B] ←BLE→ Phone B
  30m              Works transparently              30m
```

## Project Structure

```
bitbridge/
├── firmware/
│   ├── platformio.ini              # Build config (TTGO + Heltec)
│   ├── src/
│   │   └── main.cpp                # Active firmware (currently: BLE sniffer)
│   └── tests/                      # Standalone test sketches
│       ├── 01_board_alive.cpp      # Basic Serial test
│       ├── 02_lora_scanner.cpp     # SX1276 init + LoRa RX scan
│       └── 03_ble_sniffer.cpp      # Bitchat BLE packet capture
├── docs/
│   ├── implementation-plan.md      # Full 5-phase plan
│   ├── protocol-notes.md           # Bitchat protocol findings
│   └── hardware.md                 # Board pinouts and shopping list
├── LICENSE                         # Unlicense (public domain)
└── README.md                       # This file
```

## Tested & Working

| Test | Board | Status |
|------|-------|--------|
| Board alive (Serial) | TTGO LoRa32 V1 | ✅ |
| SX1276 LoRa init 868MHz | TTGO LoRa32 V1 | ✅ |
| BLE scan → find Bitchat | TTGO LoRa32 V1 | ✅ |
| BLE connect + subscribe | TTGO LoRa32 V1 | ✅ |
| Live packet capture | TTGO LoRa32 V1 | ✅ |

## Hardware

| Board | Chip | Status |
|-------|------|--------|
| TTGO LoRa32 V1 (ESP32 + SX1276) | CP2102 on COM5 | ✅ Active |
| Heltec WiFi LoRa 32 V3 (ESP32-S3 + SX1262) | — | 🔜 To order |

## Quick Start

```bash
cd firmware
pio run -e ttgo_lora32 -t upload
pio device monitor
```

## License

Unlicense (public domain) — matching Bitchat's open philosophy.
