#!/usr/bin/env python3
# Read NCT6779D fan RPM via AST2510 iLPC2AHB bridge. Run as root.
import os, sys, time

if os.geteuid() != 0:
    sys.exit("Must run as root")

def port_read(port):
    with open('/dev/port', 'r+b', buffering=0) as f:
        f.seek(port); return ord(f.read(1))

def port_write(port, val):
    with open('/dev/port', 'r+b', buffering=0) as f:
        f.seek(port); f.write(bytes([val & 0xff]))

def ahb_read32(addr):
    port_write(0x4e, 0xa5); port_write(0x4e, 0xa5)          # unlock
    port_write(0x4e, 0x07); port_write(0x4f, 0x0d)          # select LDN 0x0d
    port_write(0x4e, 0xf8); port_write(0x4f, port_read(0x4f) & 0xfe)  # read mode
    port_write(0x4e, 0xf0); port_write(0x4f, (addr>>24)&0xff)
    port_write(0x4e, 0xf1); port_write(0x4f, (addr>>16)&0xff)
    port_write(0x4e, 0xf2); port_write(0x4f, (addr>> 8)&0xff)
    port_write(0x4e, 0xf3); port_write(0x4f,  addr     &0xff)
    port_write(0x4e, 0xfe); port_read(0x4f)                  # trigger
    port_write(0x4e, 0xf4); b3 = port_read(0x4f)
    port_write(0x4e, 0xf5); b2 = port_read(0x4f)
    port_write(0x4e, 0xf6); b1 = port_read(0x4f)
    port_write(0x4e, 0xf7); b0 = port_read(0x4f)
    port_write(0x4e, 0xaa)                                    # exit
    return (b3<<24)|(b2<<16)|(b1<<8)|b0

FAN_STATUS = 0x1e72150c
FAN_BASE   = 0x1e721510
FAN_STRIDE = 24

try:
    while True:
        status = ahb_read32(FAN_STATUS)
        for i in range(6):
            bits = (status >> (i*2)) & 0x3
            if bits & 1:
                rpm = ahb_read32(FAN_BASE + i * FAN_STRIDE)
                print(f"Fan{i+1}: {rpm} RPM")
            elif bits & 2:
                print(f"Fan{i+1}: 0 RPM (stalled)")
            else:
                print(f"Fan{i+1}: N/A")
        time.sleep(2)
        print()
except KeyboardInterrupt:
    pass
