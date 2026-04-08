# nct6779_ahb
Information and code to read nct6779d fan RPMs via AST2510 iLPC2AHB

**The problem:** nct6779d fan RPMs are unavailable with linux hwmon nct6775 driver on motherboards pairing a Nuvoton NCT6779D Super I/O chip with an
Aspeed AST2510 VGA chip. These boards are kinda lite versions of server/workstation boards where full Aspeed BMC chip like AST2500 is sustituted with the "only VGA" AST2510 variant.
One such motherboard is the ASRock Rack B450D4U-V1L / B450D4U-V1LQ5

### Why nct6775 reports 0 RPM

The NCT6779D supports two separate interfaces for reading sensor data:

1. **Port-mapped ISA registers** at the chip's I/O base address (e.g. `0x290`) — the
   traditional method used by the Linux `nct6775` driver
2. **AHB memory-mapped RAM cache** accessible via the Aspeed chip's iLPC2AHB bridge

On these boards the BIOS HW Monitor section uses the second method, reading fan RPM from the
NCT6779D's internal RAM cache through the AST2510's iLPC2AHB bridge at I/O ports
`0x4E/0x4F`. The fan tachometer hardware is configured to write counts only
into this RAM cache — the traditional port-mapped fan count registers remain zero. The
`nct6775` driver reads the port-mapped registers and therefore always sees 0 RPM, even
though the chip is functioning correctly.

Voltage and temperature readings are unaffected because those sensors are accessible
through both interfaces.

### How to read fan RPM

Fan RPM can be read by replicating the BIOS's own register access method — writing a
32-bit AHB address to the AST2510 bridge via ports `0x4E/0x4F` and reading back the
result. The relevant addresses are:

| Address      | Content                                          |
|--------------|--------------------------------------------------|
| `0x1e72150c` | Fan status register (2 bits per fan: present/spinning) |
| `0x1e721510` | Fan 1 RPM                                        |
| `0x1e721528` | Fan 2 RPM                                        |
| `0x1e721540` | Fan 3 RPM                                        |
| `0x1e721558` | Fan 4 RPM                                        |
| `0x1e721570` | Fan 5 RPM                                        |
| `0x1e721588` | Fan 6 RPM                                        |

The values returned are direct RPM integers, not tachometer period counts.

> **Note:** The AHB addresses and stride values were determined by cross-referencing the
> motherboard BIOS disassembly with live register probing and may differ on other boards
> using this chip combination.

## nct6779_ahb.py
This is an example python script to run as root that reads the RPM data through /dev/port and then displays the fan RPMs every 2 seconds

## nct6779_ahb.c
This is a custom hwmon kernel module that exposes the AHB bridge readings as a proper hwmon device, so that the fan RPMS can be shown for example with the sensors command.

To compile this you must have the kernel headers installed and then:
```
make
insmod nct6779_ahb.ko
sensors
```
## Note:
> Claude AI was used to troubleshoot the problem and to generate the code to read sensors.
