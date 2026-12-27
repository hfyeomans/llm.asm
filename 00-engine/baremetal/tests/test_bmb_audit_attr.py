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
print("PASS bmb_audit attr_call: final register values, overwritten masks and unsupported writes")
