"""Talks to the SD card on an ESP32-DIV v2 directly, without the firmware.

Usage: python sd_check.py COM12      (needs: pip install esptool)

Read only: it asks the card for its status and identity. Nothing is written to
the card or to the board's flash. The board restarts at the end.
"""
import sys
import time
from esptool.cmds import detect_chip

GPIO, IOMUX = 0x60004000, 0x60009000
SCK, MOSI, MISO, SD_CS, CARD_DETECT = 12, 11, 13, 10, 38
OTHER_CS, NRF_CE = (5, 4, 48, 21), (15, 47, 14)


class Pins:
    def __init__(self, esp):
        self.esp = esp

    def _bit(self, low, high, pin):                    # registers split at pin 32
        self.esp.write_reg(GPIO + (low if pin < 32 else high), 1 << (pin % 32))

    def set(self, pin, on):
        self._bit(0x08 if on else 0x0C, 0x14 if on else 0x18, pin)

    def output(self, pin, level):
        self.set(pin, level)                           # level first, so it never glitches
        self.esp.write_reg(GPIO + 0x554 + 4 * pin, 0x100)
        self.esp.write_reg(IOMUX + 4 + 4 * pin, 1 << 12 | 2 << 10 | 1 << 9)
        self._bit(0x24, 0x30, pin)

    def input_pullup(self, pin):
        self._bit(0x28, 0x34, pin)
        self.esp.write_reg(IOMUX + 4 + 4 * pin, 1 << 12 | 1 << 9 | 1 << 8)

    def get(self, pin):
        return self.esp.read_reg(GPIO + 0x3C) >> pin & 1

    def transfer(self, cs, data):                      # SPI mode 0, most significant bit first
        self.set(cs, 0)
        out = []
        for byte in data:
            got = 0
            for i in range(7, -1, -1):
                self.set(MOSI, byte >> i & 1)
                got = got << 1 | self.get(MISO)
                self.set(SCK, 1)
                self.set(SCK, 0)
            out.append(got)
        self.set(cs, 1)
        return out


def main():
    esp = detect_chip(sys.argv[1], connect_mode=sys.argv[2] if len(sys.argv) > 2 else "default-reset")
    try:
        p = Pins(esp)
        for cs in (SD_CS,) + OTHER_CS:
            p.output(cs, 1)
        for ce in NRF_CE:
            p.output(ce, 0)
        p.output(SCK, 0)
        p.output(MOSI, 1)
        p.input_pullup(MISO)
        p.input_pullup(CARD_DETECT)
        print("Card-detect pin:", p.get(CARD_DETECT), "(0 usually means a card is in)")
        start = time.time()
        p.set(MOSI, 1)
        for _ in range(100):                           # wake-up clocks with the card deselected
            p.set(SCK, 1)
            p.set(SCK, 0)
        print(f"Clock: about {100 / (time.time() - start):.0f} Hz")

        def raw(data):                                 # like transfer(), but leaves chip select alone
            out = []
            for byte in data:
                got = 0
                for i in range(7, -1, -1):
                    if byte != 0xFF:
                        p.set(MOSI, byte >> i & 1)
                    got = got << 1 | p.get(MISO)
                    p.set(SCK, 1)
                    p.set(SCK, 0)
                if byte != 0xFF:
                    p.set(MOSI, 1)
                out.append(got)
            return out

        def command(n, arg=0, crc=0xFF, extra=0, block=0):
            p.set(SD_CS, 0)
            raw([0xFF, 0x40 | n, arg >> 24 & 255, arg >> 16 & 255, arg >> 8 & 255, arg & 255, crc])
            r = 0xFF
            for _ in range(10):
                r = raw([0xFF])[0]
                if not r & 0x80:
                    break
            data = raw([0xFF] * extra)
            if block and r == 0:
                seen = []
                for _ in range(100):
                    seen += raw([0xFF])
                    if seen[-1] != 0xFF:
                        break
                if seen[-1] == 0xFE:
                    data = raw([0xFF] * (block + 2))   # two checksum bytes follow
                else:
                    print(f"  command {n}: no data, last bytes", bytes(seen[-8:]).hex())
            elif block:
                print(f"  command {n}: refused, reply {r:02X}")
            p.set(SD_CS, 1)
            raw([0xFF])
            return r, data

        for attempt in range(1, 5):
            r, _ = command(0, 0, 0x95)
            print(f"Reset, try {attempt}: {r:02X}", "(01 is right, FF is no answer)")
            if r == 1:
                break
        if r != 1:
            print("RESULT: the card did not answer")
            return
        r, v = command(8, 0x1AA, 0x87, extra=4)
        print(f"Voltage check: {r:02X}", bytes(v).hex())
        for attempt in range(1, 40):
            command(55, 0, 0x65)
            r, _ = command(41, 0x40000000, 0x77)
            if r == 0:
                break
        print(f"Start-up: {r:02X} after {attempt} tries (00 is right)")
        if r:
            print("RESULT: the card answered but did not start up")
            return
        r, v = command(58, extra=4)
        print("Card status:", bytes(v).hex())
        def crc16(d):
            c = 0
            for byte in d:
                c ^= byte << 8
                for _ in range(8):
                    c = (c << 1 ^ 0x1021 if c & 0x8000 else c << 1) & 0xFFFF
            return c

        def block(n, arg, size):
            for _ in range(2):
                _, d = command(n, arg, block=size)
                if len(d) == size + 2 and crc16(d[:size]) == d[size] << 8 | d[size + 1]:
                    return d[:size]
                if d:
                    print(f"  command {n}: checksum error")
            return None

        csd = block(9, 0, 16)
        if csd and csd[0] >> 6 == 1:
            size = ((csd[7] & 0x3F) << 16 | csd[8] << 8 | csd[9]) + 1
            print(f"Size: {size * 512 / 1024 / 1024:.1f} GiB")
        first = block(17, 0, 512)
        if not first:
            print("RESULT: the card starts up, but data reads fail")
            return
        print("Partition table signature:", bytes(first[510:]).hex(), "(55aa is right)")
        for i in range(4):
            e = first[446 + 16 * i:462 + 16 * i]
            if e[4]:
                start = int.from_bytes(bytes(e[8:12]), "little")
                print(f"  partition {i + 1}: type {e[4]:02X}, starts at sector {start}")
                if e[4] in (0x0B, 0x0C):
                    boot = block(17, start, 512)
                    if boot:
                        print("  FAT32 label field:", bytes(boot[82:90]), "signature", bytes(boot[510:]).hex())
        print("RESULT: the card works and its data reads correctly")
    finally:
        esp.hard_reset()
        print("Board restarted.")


main()
