"""Regression tests for bmb_audit.py's PciIo->Attributes window analysis."""
import ast
import re
from pathlib import Path

src = Path(__file__).with_name("bmb_audit.py").read_text()
tree = ast.parse(src)
fn = next(n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name == "attr_call")
ns = {"re": re}
exec(compile(ast.Module(body=[fn], type_ignores=[]), "<attr_call>", "exec"), ns)
attr_call = ns["attr_call"]

assert attr_call(["mov esi, 0x0", "xor edx, edx"]) == ("mov esi, 0x0", "mov edx, 0x0")
assert attr_call(["mov esi, 0x3", "mov edx, 0x8000"]) == ("mov esi, 0x3", "mov edx, 0x8000")
# A later write wins; an overwritten mask must not be reported as the first value.
assert attr_call(["mov esi, 0x3", "mov edx, 0x8000", "mov edx, 0x8400"]) == (
    "mov esi, 0x3", "mov edx, 0x8400")
# Unsupported writes and missing/malformed values are rejected.
assert attr_call(["mov esi, 0x3", "mov edx, 0x8000", "add edx, 4"]) is None
assert attr_call(["mov esi, 0x3", "mov edx, dword ptr [rdi]"]) is None
assert attr_call(["mov esi, 0x3"]) is None
assert attr_call(["xor edx, edx"]) is None
# Aliases of esi/edx are writes too, even when they set the same bits.
for bad in (
    "mov rsi, 0x4", "mov si, 0x4", "mov sil, 0x4",
    "mov rdx, 0x8400", "mov dx, 0x400", "mov dl, 0x1", "mov dh, 0x1",
    "xor rsi, rsi", "xor rdx, rdx", "add esi, 4", "lea rdx, [rsi + 0x8]",
    "pop rdx", "xchg esi, eax", "xchg eax, edx", "setne dl",
):
    assert attr_call(["mov esi, 0x3", "mov edx, 0x8000", bad]) is None, bad
# Implicit writers: sign extension, mul/div/idiv/one-operand imul, CPU and
# timestamp reads, and string moves that advance rsi.
for bad in (
    "cdq", "cwd", "cqo", "mul ecx", "div rcx", "idiv ecx", "imul ecx",
    "cpuid", "rdtsc", "rdtscp", "xgetbv",
    "rep movs byte ptr es:[rdi], byte ptr ds:[rsi]",
    "movs byte ptr es:[rdi], byte ptr ds:[rsi]", "cmpsb",
):
    assert attr_call(["mov esi, 0x3", "mov edx, 0x8000", bad]) is None, bad
# Reads of esi/edx, memory stores and other destination registers are fine.
for ok in (
    "cmp esi, 0x4", "test edx, edx", "push rdx", "mov [rdi], esi",
    "mov dword ptr [rdi], edx", "imul eax, ecx, 0x3",
    "movsd xmm0, qword ptr [rsi]",
):
    assert attr_call(["mov esi, 0x3", "mov edx, 0x8000", ok]) == (
        "mov esi, 0x3", "mov edx, 0x8000"), ok
print("PASS bmb_audit attr_call: final register values, overwritten masks and unsupported writes")
