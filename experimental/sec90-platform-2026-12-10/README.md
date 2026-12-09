# SM-N976N clock, input, wireless and storage research

The SM-N976N reached 1,950 MHz on the Cortex-A55 cluster under Windows and returned to 1,053 MHz after the controlled load ended. Later Wi-Fi testing reached association with the intended access point. The first receive completion needed to carry the WPA2 handshake to Windows remained unobserved. These results concern separate driver builds and separate boots.

## Device observations

| Area and build | Recorded on the SM-N976N | Open question |
| --- | --- | --- |
| A55 clock control, WIN2 FIX1 | One Windows load cycle showed 1,053 → 1,950 → 1,053 MHz from the shared PLL at 0%, 100% and 2% load. The three displayed LITTLE temperatures were 47, 46 and 46 °C. | Thermal limiting at high temperature, sustained load and suspend/resume remain unqualified by that cycle. |
| Touch GPIO, TRACE1 | A captured shutdown stop showed an I²C sensor read ending in NODEV, input quarantine, then a deferred GPIO clear on a masked pin. The GPIO callback failed and Windows stopped with 0x138. | CLEARFIX1 handled that callback sequence in host tests. A later shutdown report did not identify a stack. Offline file checks found the earlier GPIO driver still registered on that installation. A device shutdown with the candidate is unverified in these records. |
| Wi-Fi .4.16 | After reboot the target AP association was recorded; 96 receive buffers were posted and the device consumed all 96 postings. During 5,337 ms the host successfully sampled completion positions 42 times. The last producer, IRQ and consumer positions were all zero. Five received frames were counted in firmware. | Firmware counters aggregate traffic. No host data completion, first EAPOL key message, key installation or open data port was observed in that join. The first-boot driver bind also recorded a failure. |
| UFS HIDDEN1 .18 | After installation and return to Full Windows, the tester reported that Explorer displayed only C: and the previous Samsung drive letters were gone. | The observation establishes volume visibility for that boot. Per-partition attributes and a device rollback to .17 were not measured in the cited run. |

The [manifest](manifest.json) records the origin and SHA-256 of the research records for each observation. Those records stay in the research archive. Full device logs, network identifiers and screenshots are omitted here.

## Selected source

| Component | Included code and dependencies |
| --- | --- |
| A55 offline DVFS inspection | [Bounded metadata reader](source/a55-dvfs/Dvfs.c), [types](source/a55-dvfs/Dvfs.h), [synthetic tests](source/a55-dvfs/tests.c) and [host file reader](source/a55-dvfs/inspect.c). The file reader uses external libfdt and expects a user-supplied DTB and its matching input. The in-memory tests only need a C compiler. |
| A55 Windows control | [Demand and thermal policy](source/a55-control/Policy.c), [load sampling policy](source/a55-control/LoadPolicy.c), [host load cases](source/a55-control/tests/TestLoadPolicy.c) and the [DPLL measurement implementation](source/a55-control/Pll.c). The DPLL translation unit uses the Windows Driver Kit and the platform ACPI method. |
| Touch GPIO CLEARFIX1 | [Pin state machine](source/touch-gpio/Pin.c), its [interface](source/touch-gpio/Pin.h) and [host callback cases](source/touch-gpio/tests/PinCases.c). The test uses mock register reads and writes. The header is the TRACE1 version used when the candidate driver was built. |
| Wi-Fi .4.16 | [Counter record](source/wifi-counters/FwCounts.h) and [bounded firmware counter parser](source/wifi-counters/FwCounts.inc). The parser decodes the supplied buffer; it does not collect packets. Its byte identity matches both the retained .4.16 driver build input and the historical host counter-layout test. |

Each selected source carries an MIT identifier. The [project MIT license](../../LICENSE) applies to this selection. Fourteen files reproduce the research sources byte for byte. The Wi-Fi parser reproduces the composed driver input from its marked base source and the project's FIX15 edit. The manifest records both inputs and the resulting hash.

The source selection preserves reviewable components of the historical drivers. The supported [SEC68 build](../../README.md) remains separate. Windows driver packaging, proprietary inputs, signing material, firmware, device captures and installation media are outside this snapshot. The publication checks compare source identities and check document links. The historical device and host observations above retain their original test scope.
