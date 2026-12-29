"""Smoke-test the built 0.4 plugin with Unicorn, in-memory SDK services and a
synthetic v3 menu bridge. Run after build.py with arm-none-eabi-nm on PATH.
No camera firmware, card dump or filesystem service is used.
"""
import struct
import subprocess
import zlib
from pathlib import Path

from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (
    UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC, UC_ARM_REG_LR, UC_ARM_REG_PC,
    UC_ARM_REG_R0, UC_ARM_REG_SP,
)

if not __debug__:
    raise RuntimeError("Run without -O so assertions are enabled")

root = Path(__file__).resolve().parent
base, api, end = 0x100000, 0x109000, 0x15f000
ctx, event, bridge = 0x108000, 0x112000, 0x10f000
recording = 0x0b3939d8
elf = root / "build" / "plg_lquick.elf"
nm = subprocess.check_output(["arm-none-eabi-nm", "--defined-only", elf])
sym = {p[2]: base + int(p[0], 16) for line in nm.decode().splitlines()
       if len(p := line.split()) == 3}
u = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
u.reg_write(UC_ARM_REG_C1_C0_2, 0xf00000)
u.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
u.mem_map(base, 0x60000)
u.mem_map(recording & ~4095, 4096)


def rd(p):
    return int.from_bytes(u.mem_read(p, 4), "little")


def wr(p, value):
    u.mem_write(p, struct.pack("<I", value & 0xffffffff))


def val(name):
    return rd(sym[name])


def cstr(p):
    return bytes(u.mem_read(p, 256)).split(b"\0", 1)[0].decode("utf8")


def run(fn, *args):
    sp = end - 4096
    u.reg_write(UC_ARM_REG_SP, sp)
    u.reg_write(UC_ARM_REG_LR, end | 1)
    for i, arg in enumerate(args):
        u.reg_write(UC_ARM_REG_R0 + i, arg & 0xffffffff)
    u.emu_start(fn | 1, end, count=2_000_000)
    assert u.reg_read(UC_ARM_REG_PC) == end and u.reg_read(UC_ARM_REG_SP) == sp
    return u.reg_read(UC_ARM_REG_R0)


data = (root / "mods" / "lquick.s5p").read_bytes()
magic, abi, entry, size, bss, count, crc, _ = struct.unpack_from("<8I", data)
assert magic == 0x33503553 and abi == 3 and entry & 1 and entry < size
assert len(data) == 32 + size + 4 * count and zlib.crc32(data[32:]) == crc
assert sym["__s5_bss_start"] == base + size
assert sym["__s5_bss_end"] == base + size + bss <= ctx
u.mem_write(base, data[32:32 + size])
for off, in struct.iter_unpack("<I", data[32 + size:]):
    assert off % 4 == 0 and off + 4 <= size
    wr(base + off, base + rd(base + off))

VIDEO, PHOTO, GROUP = 0x54554c56, 0x3731544c, 65536
HOTKEY, ACTION = 0x20000a, 0x400002
ids = [HOTKEY, ACTION, 0x100003, 0x100004, 0x100005]
tables = {}
for i, name in enumerate([b"SYS3", b"SCH3", b"KV3 ", b"UI3 ", b"KEY3"]):
    table = base + 0xa000 + 256 * i
    tables[int.from_bytes(name, "little")] = table
    wr(table, 2)
    wr(table + 4, 256)
    for j in range(8, 256, 4):
        wr(table + j, api + 5)  # no-op service
wr(ctx + 16, api + 1)
# Byte offsets in ARM32 S5SysSvc, S5SchedSvc, S5KvSvc, S5UiSvc, S5KeySvc.
for name, offsets in {
    b"SYS3": {24: 8}, b"SCH3": {20: 12}, b"KV3 ": {48: 16, 52: 20},
    b"UI3 ": {44: 24, 16: 28, 20: 32, 12: 36, 80: 40, 88: 44},
    b"KEY3": {32: 48},
}.items():
    for offset, stub in offsets.items():
        wr(tables[int.from_bytes(name, "little")] + offset, api + stub + 1)
for i, stub in enumerate([52, 4, 56, 4, 60, 64]):
    wr(bridge + 4 * i, api + stub + 1)

settings, jobs, labels, rects, visits, jumps, saves = [], [], [], [], [], [], []
layout = None
fail_write = menu_open = False
live = True
now = 9000
value = 0


def service(cpu, pc, size, user):
    global layout, menu_open, value
    a, b, c, d = (cpu.reg_read(UC_ARM_REG_R0 + i) for i in range(4))
    stack = cpu.reg_read(UC_ARM_REG_SP)
    op = pc - api
    result = 0
    if op == 0:
        if a == 0x3342514c:
            assert b == 3
        result = tables.get(a, 0)
    elif op == 8:
        result = now
    elif op == 12:
        assert a in (1, 35) and not jobs
        jobs.append((c, d))
    elif op in (16, 20):
        assert cstr(b) == "tiles1" and d == 36 * 8
        if op == 16:
            if layout is None:
                result = -1
            else:
                cpu.mem_write(c, layout)
                wr(rd(stack), len(layout))
        elif fail_write:
            result = -1
        else:
            layout = bytes(cpu.mem_read(c, d))
    elif op == 24:
        settings.append(rd(b + 4) & 0xffff)
        result = len(settings)
    elif op == 28:
        labels.append(cstr(rd(stack)))
    elif op == 32:
        result = 9 * len(cstr(b))
    elif op == 36:
        rects.append((a, b, c, d))
    elif op == 40:
        result = menu_open
    elif op == 44:
        menu_open = False
    elif op == 48:
        result = live
    elif op == 52:
        jumps.append(a)
        result = 1
    elif op == 56:
        saves.append(value)
    elif op == 60:
        rows = [VIDEO, PHOTO] if a == 0 else ids
        assert len(rows) <= c
        for i, item in enumerate(rows):
            wr(b + 4 * i, item)
        result = len(rows)
    elif op == 64:
        cmd = c if c < 0x80000000 else c - 0x100000000
        visits.append((a, b, cmd))
        editable = b not in (GROUP, ACTION)
        if cmd in (-2, 2, 3):
            assert editable
            value = rd(d + 224) if cmd == 3 else (value + cmd // 2) % 3
        else:
            assert cmd in (0, 1, 4)
        cpu.mem_write(d, struct.pack("<80s64s80siiiII", b"Option", b"Section",
                                    str(value).encode(), value, 0, 2,
                                    1 if editable else 3, 0x300 if editable else 0x100))
        result = 1
    else:
        assert op == 4
    cpu.reg_write(UC_ARM_REG_R0, result & 0xffffffff)
    cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))


u.hook_add(UC_HOOK_CODE, service, begin=api, end=api + 66)
desc = run(base + entry)
assert rd(desc) == 0x33443553
assert run(rd(desc + 16), ctx) != 0
wr(ctx, 3)
assert run(rd(desc + 16), ctx) == 0
assert settings == [1, 2, 3, 4, 5, 30, 31, 32, 33, 34, 35]
ready = rd(desc + 20)
run(ready, ctx)
print("PASS header, CRC, relocations, ABI and 11 registered settings")


def drain():
    if jobs:
        run(*jobs.pop())
    assert not val("busy")


def key(code, ident=0, flags=1, mask=0, defer=False):
    u.mem_write(event, struct.pack("<7I", ident, code, flags, 1, 0x1001, 0, mask) + bytes(96))
    result = run(sym["key"], 0, event)
    if not defer:
        drain()
    return result


def show():
    assert key(18, 10, 8) == 2 and val("opened")


def draw(w, h, expected):
    labels.clear()
    rects.clear()
    run(sym["draw"], 0, w, h)
    assert len(labels) == expected, labels
    assert all(x + width <= w and y + height <= h for x, y, width, height in rects)


def tick(timestamp):
    run(sym["tick"], 0, timestamp)


GRID, BROWSE, PICK, MEMBERS, PIN, EDIT = range(6)
assert key(29, 11) == 0 and not val("opened")  # No v3 bridge.
tables[0x3342514c] = bridge
tick(now)
assert key(18, 10) == key(30, 18) == key(15, 16) == 0
for mask in (0x100, 0x200, 0x800, 0x20000):
    assert key(18, 10, 8, mask) == 0 and not val("opened")
show()
assert key(29, 11) == 2 and val("opened")
for dims in [(720, 480), (480, 320), (960, 640)]:
    draw(*dims, 10)
for code, index in [(3, 1), (5, 5), (17, 0), (16, 5)]:
    assert key(code) == 2 and val("cursor") == index
assert key(7) == 2 and val("view") == BROWSE
assert key(15) == 2 and val("view") == GRID
assert key(15) == 2 and not val("opened")
for code in (19, 20, 21, 22, 8, 30):
    show()
    assert key(code) == 0 and not val("opened")
wr(recording, 1)
assert key(29, 11) == 0
wr(recording, 0)
live = False
assert key(29, 11) == 0
live = True
wr(sym["cursor"], 4)
for frame in (1, 2, 3, 4, 0):
    show()
    assert key(7) == 2 and val("frame") == frame and not val("opened")
    draw(720, 480, 0)
    assert len(rects) == (8 if frame == 3 else 4 if frame else 0)
print("PASS three HUD sizes, cursor wrap, markers, live and recording guards")

wr(sym["cursor"], 0)
show()
assert key(7) == 2 and val("view") == MEMBERS
assert key(12) == 2 and val("side")
draw(720, 480, 12)
assert key(5) == 2 and val("pos") == len(ids) and val("first") == 4
assert key(6) == 2 and not val("pos")
assert key(7) == 2 and val("view") == EDIT
assert key(4) == 2 and value == 1
draw(720, 480, 4)
assert key(15) == 2 and not value and not val("independent")
assert visits.count((VIDEO, HOTKEY, 3)) == 1
assert key(7) == key(4) == 2 and value == 1
tick(now - 1)
tick(now + 29999)
assert val("opened")
tick(now + 30000)
assert not val("opened") and not value and saves[-1] == 0
show()
assert key(7) == key(7) == key(4) == 2 and value == 1
assert key(15, defer=True) == 2 and val("undo_pending")
assert key(19, defer=True) == 0
drain()
assert not value and not val("undo_pending")
show()
assert key(7) == key(7) == key(4) == key(7) == 2
assert value == 1 and val("independent") and val("view") == MEMBERS
assert key(6) == key(7) == 2 and not val("opened")
assert visits[-1] == (VIDEO, ACTION, 4)
print("PASS scroll, DISP, timeout, Q undo, shutter race, SET and action focus")

run(sym["set"], sym["old_slots"], 99)
assert rd(sym["old_slots"]) == 1
run(sym["set"], sym["banks"], 5)
show()
for page in (1, 2, 3, 4, 5, 0):
    assert key(26) == 2 and val("bank") == page
visits.clear()
assert key(27) == 2 and val("view") == PICK
assert key(7) == 2 and val("view") == PIN
assert key(6) == 2
fail_write = True
assert key(7) == 2 and val("view") == PIN and layout is None
assert rd(sym["slots"] + 4) == GROUP
fail_write = False
assert key(7) == 2 and val("view") == GRID
assert layout[:8] == struct.pack("<II", VIDEO, HOTKEY)
assert all(cmd == 0 for _, _, cmd in visits)
assert key(15) == 2 and not val("opened")
u.mem_write(sym["slots"], bytes(288))
run(ready, ctx)
assert bytes(u.mem_read(sym["slots"], 288)) == layout
show()
assert key(7) == 2 and val("view") == EDIT
assert key(15) == key(15) == 2 and not val("opened")
menu_open = True
run(sym["assign_slot"], sym["old_slots"] + 4)
drain()
assert not menu_open and val("view") == PICK and val("cursor") == 1
assert key(15) == key(15) == 2 and not val("opened")
for mode, code, ident in [(1, 25, 20), (2, 15, 16)]:
    run(sym["set"], sym["trigger"], mode)
    assert key(code, ident) == key(code, ident, 2) == 2 and val("opened")
    assert key(18, 10) == 2 and not val("opened")
run(sym["set"], sym["trigger"], 3)
assert key(29, 11) == key(15, 16) == 0
print("PASS six pages, WB binding, KV rollback and reload, menu launch and remap")
