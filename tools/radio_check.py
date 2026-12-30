"""Asks each radio on an ESP32-DIV v2 to identify itself.

Usage: python radio_check.py COM12      (needs: pip install esptool)

It puts the ESP32-S3 in its built-in loader and works the shield's SPI pins from
the PC. Nothing is written to flash, only ID registers are read from the radios,
and nothing is transmitted. The board restarts into its firmware at the end.
"""
import sys
from esptool.cmds import detect_chip

GPIO, IOMUX = 0x60004000, 0x60009000
SCK, MOSI, MISO, SD_CS, CC_CS = 12, 11, 13, 10, 5
NRF = {1: (15, 4), 2: (47, 48), 3: (14, 21)}          # number: (CE, CSN)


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
        print("Chip:", esp.get_chip_description())
        if esp.CHIP_NAME != "ESP32-S3":
            raise SystemExit("This check is only for the ESP32-DIV v2.")
        p = Pins(esp)
        for cs in [SD_CS, CC_CS] + [csn for _, csn in NRF.values()]:
            p.output(cs, 1)
        for ce, _ in NRF.values():
            p.output(ce, 0)                            # keeps the nRF24s in standby
        p.output(SCK, 0)
        p.output(MOSI, 0)
        p.input_pullup(MISO)
        idle = [p.get(MISO) for _ in range(4)]
        print("Bus idle:", idle, "(ones are normal)")
        for n, (_, csn) in NRF.items():
            # CONFIG, SETUP_AW, RF_CH, RF_SETUP, FIFO_STATUS, each read twice
            runs = [[p.transfer(csn, [r, 0xFF]) for r in (0x00, 0x03, 0x05, 0x06, 0x17)] for _ in range(2)]
            width = runs[0][1][1]
            ok = runs[0] == runs[1] and width in (1, 2, 3) and runs[0][0][0] & 0x80 == 0
            print(f"nRF24 #{n}: {'responding' if ok else 'NO VALID REPLY'}  raw", [f"{a:02X}:{b:02X}" for a, b in runs[0]])
        cc = [p.transfer(CC_CS, [r, 0x00]) for r in (0xF0, 0xF1, 0xF1)]
        ok = cc[0][1] == 0 and cc[1][1] == cc[2][1] and cc[1][1] in (0x04, 0x14, 0x07, 0x17)
        print(f"CC1101: {'responding' if ok else 'NO VALID REPLY'}  raw", [f"{a:02X}:{b:02X}" for a, b in cc])
    finally:
        esp.hard_reset()
        print("Board restarted.")


main()
