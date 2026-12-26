# Ideas

Not started. For this app or [Tower Compare](../esp32-tower-compare), on the CoreS3's own antenna.

- **Zigbee and Thread** (2405-2480 MHz, 16 channels 5 MHz apart): smart bulbs, plugs, sensors and
  Matter devices. First, which channels are busy. Then read the start of each message, which isn't
  encrypted: the network's number and the devices' short addresses, so a count of each. What they say
  is encrypted. The CoreS3 has no Zigbee radio, so it means decoding raw samples, and messages are
  short and rare, so it would need to listen for a while.
- **Phones nearby** (1920-1980 and 2500-2570 MHz): when a phone close by transmits, not whose.
- **Cordless home phones** (DECT, 1880-1900 MHz): how many bases are around.
- **Starshield** (2025-2110 MHz): log signals that drift as a satellite passes. Needs open sky.
- **NavIC**, India's GPS (2492 MHz): find NVS-01 by its published code. Needs open sky.
- **Harmonics**: transmitters below our range leak faint copies at multiples of their frequency. Within
  a few metres, look for UHF CB (477 MHz) at 1908 and 2385, 433 MHz remotes at 2603, LoRa (915-928)
  at 2745-2784, 70 cm ham handhelds at 2150-2250 and 2580-2700, and aircraft transponders (1090) at
  2180. It shows that something is transmitting, not what it says. LoRa would also test above 2700.
- **Nearby towers**: a page from ACMA's licence register.
- **Range test**: the board's own 40 MHz crystal leaks at every multiple, and all of them from 1840 to
  2760 MHz showed up in the right place (26 December 2026), so tuning works that far. Still unknown:
  below 1831, above 2760, and how sensitive it is across the range.
