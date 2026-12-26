#!/usr/bin/env python3
import struct
import sys

QUESTIONS = bytes([0xF7, 0xF6, 0xDF, 0x3C, 0x67, 0x42, 0x55, 0x45, 0xAD, 0x05, 0xB3, 0x0A, 0x3D, 0x89, 0x38, 0xDE])


def wrap(op, body):
    n = len(body)
    if n < 0x3F:
        size = bytes([n + 1])
    elif n < 0xFFE:
        size = bytes([0x40 | (n + 2) & 15, (n + 2) >> 4])
    else:
        size = bytes([0x80 | (n + 3) & 15, (n + 3) >> 4 & 255, (n + 3) >> 12])
    return op + size + body


def seg(name):
    return name.ljust(4, "_").encode()


def text(s):
    return b"\x0d" + s.encode() + b"\0"


def number(v):
    return b"\x0a" + bytes([v]) if v > 1 else bytes([v])


def buffer(b):
    return wrap(b"\x11", number(len(b)) + b)


def name(n, v):
    return b"\x08" + seg(n) + v


def device(n, *body):
    return wrap(b"\x5b\x82", seg(n) + b"".join(body))


def method(n, args, *body):
    return wrap(b"\x14", seg(n) + bytes([args]) + b"".join(body))


def resources(*parts):
    return buffer(b"".join(parts) + b"\x79\0")


def memory(at, size):
    return struct.pack("<BHBII", 0x86, 9, 1, at, size)


def i2c(address, speed, source):
    body = struct.pack("<BBBBHBHIH", 1, 0, 1, 2, 0, 1, 6, speed, address) + source.encode() + b"\0"
    return struct.pack("<BH", 0x8E, len(body)) + body


def pin(n, source):
    body = struct.pack("<BBHHBHHHBHHH", 1, 0, 1, 2, 0, 0, 0, 23, 0, 25, 0, 0) + struct.pack("<H", n) + source.encode() + b"\0"
    return struct.pack("<BH", 0x8C, len(body)) + body


def table():
    body = wrap(b"\x10", b"\\" + seg("_SB") + b"".join([
        device("GPIO", name("_HID", text("AMDI0030")), name("_CRS", resources(memory(0xFED81500, 0x400)))),
        device("I2CA", name("_HID", text("AMDI0010")), name("_CRS", resources(memory(0xFEDC2000, 0x1000))),
               device("TPAD", name("_HID", text("TEST0001")), name("_CID", text("PNP0C50")),
                      name("_CRS", resources(i2c(0x15, 400000, "\\_SB.I2CA"), pin(9, "\\_SB.GPIO"))),
                      method("_DSM", 4, wrap(b"\xa0", b"\x93\x68" + buffer(QUESTIONS) + b"\xa4" + number(0x20)), b"\xa4\x00"))),
    ]))
    head = struct.pack("<4sIBB6s8sI4sI", b"SSDT", 36 + len(body), 2, 0, b"APHELI", b"TOUCH   ", 1, b"APHE", 1)
    whole = bytearray(head + body)
    whole[9] = -sum(whole) & 255
    return bytes(whole)


if __name__ == "__main__":
    with open(sys.argv[1], "wb") as f:
        f.write(table())
