"""620 msgq v2 transport: rpc_wire/rpc_validate round trip and multi-slot rings.

Runs against build/rpc620.so (tests/rpc620.asm: r610_rpc.asm with QV2=1 and
stubbed PGSP queue registers).
"""
import ctypes as C
import struct
import sys

lib = C.CDLL("build/rpc620.so")


def buf(n, fill=0):
    return (C.c_ubyte * n)(*([fill] * n))


def inp(data):
    return (C.c_ubyte * len(data)).from_buffer_copy(data)


def asm(name, *args):
    fn = getattr(lib, name)
    fn.restype = C.c_uint64
    fn.argtypes = [C.c_uint64] * len(args)
    return fn(*(arg if isinstance(arg, int) else C.addressof(arg) for arg in args))


def dword(name, value=None):
    cell = C.c_uint32.in_dll(lib, name)
    if value is not None:
        cell.value = value
    return cell.value


def pattern(n, seed):
    return bytes((i * 37 + seed) & 0xff for i in range(n))


def check_wire(scratch, n, body, function, seq):
    assert struct.unpack_from("<I", scratch, 0)[0] == 0x4d435450
    assert struct.unpack_from("<I", scratch, 4)[0] == 24 + 32 + len(body)
    assert struct.unpack_from("<I", scratch, 8)[0] == 0xc0000001
    assert struct.unpack_from("<I", scratch, 12)[0] == 0x2510de7e
    assert struct.unpack_from("<I", scratch, 16)[0] == 32 + len(body)
    assert struct.unpack_from("<I", scratch, 20)[0] == 0
    assert struct.unpack_from("<I", scratch, 24)[0] == 0x03000000
    assert struct.unpack_from("<I", scratch, 28)[0] == 0x43505256
    assert struct.unpack_from("<I", scratch, 32)[0] == 32 + len(body)
    assert struct.unpack_from("<I", scratch, 36)[0] == function
    assert struct.unpack_from("<Q", scratch, 40)[0] == 0xffffffffffffffff
    assert struct.unpack_from("<I", scratch, 48)[0] == seq
    assert struct.unpack_from("<I", scratch, 52)[0] == 0
    assert bytes(scratch[56:56 + len(body)]) == body
    assert all(b == 0 for b in bytes(scratch[56 + len(body):n]))


def wire_validate_tests():
    scratch = buf(65536)
    for length in (0, 1, 7, 24, 4072, 4089, 4096, 8192, 65480):
        body = pattern(length, length)
        n = asm("rpc_wire", scratch, inp(body), length, 103, 0x10, 0x20)
        assert n == (length + 56 + 7) & ~7, (length, n)
        check_wire(scratch, n, body, 103, 0x20)
        assert asm("rpc_validate", scratch, n, 0x10, 103, 0x20)
        assert not asm("rpc_validate", scratch, n - 1, 0x10, 103, 0x20)
        assert not asm("rpc_validate", scratch, n, 0x10, 104, 0x20)
        assert not asm("rpc_validate", scratch, n, 0x10, 103, 0x21)
        corrupt = bytearray(scratch[:n])
        corrupt[0] ^= 1
        assert not asm("rpc_validate", inp(bytes(corrupt)), n, 0x10, 103, 0x20)
        corrupt = bytearray(scratch[:n])
        struct.pack_into("<I", corrupt, 16, 32 + length + 1)
        assert not asm("rpc_validate", inp(bytes(corrupt)), n, 0x10, 103, 0x20)
    assert asm("rpc_wire", scratch, inp(b""), 65481, 103, 0x10, 0x20) == 0
    print("PASS 620 wire: element/RPC headers, padding, sizes up to 65480, validate rejects bad input")


def reply_tests():
    scratch = buf(65536)
    for func, length, status_off in ((76, 40, 12), (103, 32, 16)):
        n = asm("rpc_wire", scratch, inp(bytes(length)), length, func, 0x10, 0x20)
        assert n == (length + 56 + 7) & ~7
        struct.pack_into("<Q", scratch, 40, 0)   # rpc_result + private result
        assert asm("rpc_reply_ok", scratch, n, 0x10, func, 0x20)
        struct.pack_into("<Q", scratch, 40, 1)
        assert not asm("rpc_reply_ok", scratch, n, 0x10, func, 0x20)
        struct.pack_into("<Q", scratch, 40, 0)
        struct.pack_into("<I", scratch, 56 + status_off, 1)
        assert not asm("rpc_reply_ok", scratch, n, 0x10, func, 0x20)
        struct.pack_into("<I", scratch, 56 + status_off, 0)
        assert asm("rpc_reply_ok", scratch, n, 0x10, func, 0x20)
        short = length - 1
        n = asm("rpc_wire", scratch, inp(bytes(short)), short, func, 0x10, 0x20)
        struct.pack_into("<Q", scratch, 40, 0)
        assert not asm("rpc_reply_ok", scratch, n, 0x10, func, 0x20)
    print("PASS 620 reply: QV2 result and inline RM status offsets")


def queue_tests():
    cmdq, statq = buf(0x40000), buf(0x80000)
    out = buf(65536)
    asm("queue_init", cmdq)
    asm("queue_init_stat", statq)
    assert struct.unpack_from("<HHIIII", cmdq, 0) == (2, 0, 0x40000, 4096, 63, 4096)
    assert struct.unpack_from("<HHIIII", statq, 0) == (2, 0, 0x80000, 4096, 127, 4096)
    dword("q_tx_write", 0)
    dword("q_rx_read", 0)
    dword("test_tail", 0)
    dword("test_head", 0)
    scratch = buf(65536)
    body = pattern(9000, 3)
    n = asm("rpc_wire", scratch, inp(body), len(body), 76, 0x30, 0x40)
    wire = bytes(scratch[:n])
    slots = (n + 4095) // 4096
    assert slots == 3
    # Multi-slot push: each slot holds its own 4 KiB chunk, not a repeat of slot 0.
    assert asm("queue_push", cmdq, 0, inp(wire), n) == slots
    assert dword("test_head") == slots and dword("q_tx_write") == slots
    ring = bytes(cmdq[0x1000:0x1000 + slots * 4096])
    assert ring[:len(wire)] == wire
    assert all(b == 0 for b in ring[len(wire):])
    assert ring[4096:8192] != ring[:4096] and ring[8192:12288] != ring[:4096]
    # Wrap: advance the write pointer to 62 with 62 one-slot pushes (GSP consumes
    # each one), then push the 3-slot message across slots 62, 0, 1.
    for i in range(62 - slots):
        small = buf(64)
        sn = asm("rpc_wire", small, inp(pattern(8, i)), 8, 76, 0, i)
        dword("test_tail", dword("q_tx_write"))
        assert asm("queue_push", cmdq, 0, inp(bytes(small[:sn])), sn) == 1
    assert dword("q_tx_write") == 62
    dword("test_tail", 62)
    assert asm("queue_push", cmdq, 0, inp(wire), n) == slots
    assert dword("test_head") == 65
    slot = lambda i: bytes(cmdq[0x1000 + i * 4096:0x1000 + (i + 1) * 4096])
    assert slot(62)[:4096] == wire[:4096]
    assert slot(0)[:4096] == wire[4096:8192]
    assert slot(1)[:4096] == wire[8192:] + bytes(4096 - (len(wire) - 8192))
    # Multi-slot pop from the STATQ ring (127 slots), including a wrap.
    for i in range(125):
        sm = buf(64)
        sn = asm("rpc_wire", sm, inp(pattern(8, 100 + i)), 8, 76, 0, i)
        dst = 0x1000 + i * 4096
        statq[dst:dst + sn] = bytes(sm[:sn])
    dword("test_mhead", 125)
    for _ in range(125):
        assert asm("queue_pop", statq, 0, out, 65536) == 1
    assert dword("test_mtail") == 125 and dword("q_rx_read") == 125
    reply = wire + bytes(12288 - len(wire))    # 3 slots, wraps 125, 126, 0
    for k, i in enumerate((125, 126, 0)):
        dst = 0x1000 + i * 4096
        statq[dst:dst + 4096] = reply[k * 4096:(k + 1) * 4096]
    dword("test_mhead", 128)
    assert asm("queue_pop", statq, 0, out, 65536) == 3
    assert bytes(out[:12288]) == reply
    assert dword("test_mtail") == 128 and dword("q_rx_read") == 128
    assert asm("queue_pop", statq, 0, out, 65536) == 0
    print("PASS 620 queues: 3-slot push/pop, ring wrap at 63/127 slots, HEAD/TAIL registers")


wire_validate_tests()
reply_tests()
queue_tests()
print("PASS 620 transport")
