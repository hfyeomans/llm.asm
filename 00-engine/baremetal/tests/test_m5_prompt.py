"""Check the M5 (Qwen3.5) prompt builder and HTTP message serialization.

Uses the REAL m5/m5_prompt.inc via build/native_m5_prompt and the REAL M5 HTTP
parser via build/native_bmb_tc_m5 (dump mode). For each request the parsed
messages from the HTTP harness are fed to the prompt builder and compared with
an independent rendering of the Qwen3.5 tokenizer.chat_template text tokenized
through encode_raw.

Usage: python3 tests/test_m5_prompt.py NATIVE_M5_PROMPT NATIVE_BMB_TC_M5 GGUF
The GGUF is normally the small synthetic 2-layer fixture (tests/mk_synth_qwen35.py).
When the real Qwen3.5-35B-A3B-Q4_K_M.gguf is present (or M5_REAL_GGUF points at
it), the three reference prompts are also checked against pinned token ids.
"""
import json
import os
import struct
import subprocess
import sys
import unittest
from pathlib import Path

BIN = Path(sys.argv.pop(1) if len(sys.argv) > 1 else "build/native_m5_prompt").resolve()
BMB = Path(sys.argv.pop(1) if len(sys.argv) > 1 else "build/native_bmb_tc_m5").resolve()
GGUF = Path(sys.argv.pop(1) if len(sys.argv) > 1 else "build/m5sim/synth-qwen35-moe.gguf").resolve()

HOST = b"Host: 10.0.0.1:8080"
TOKEN = b"0123456789abcdef0123456789abcdef"
AUTH = b"Authorization: Bearer " + TOKEN
CT = b"Content-Type: application/json"
CHAT = b"POST /v1/chat/completions HTTP/1.1"

TOOLS = [{
    "type": "function",
    "function": {
        "name": "read_code",
        "description": "Read the current one-time code from the read-only test fixture.",
        "parameters": {"type": "object", "properties": {}, "required": []},
    },
}]
USER_MSG = "Call the read_code tool to read the current one-time code, then tell me the code."
TOOL_JSON = json.dumps(TOOLS[0], separators=(",", ":"))
TOOLS_PRE = "# Tools\n\nYou have access to the following functions:\n\n<tools>"
TOOLS_POST = (
    "\n</tools>\n\nIf you choose to call a function ONLY reply in the following format with NO suffix:\n\n"
    "<tool_call>\n<function=example_function_name>\n<parameter=example_parameter_1>\nvalue_1\n</parameter>\n"
    "<parameter=example_parameter_2>\nThis is the value for the second parameter\nthat can span\nmultiple lines\n"
    "</parameter>\n</function>\n</tool_call>\n\n<IMPORTANT>\nReminder:\n"
    "- Function calls MUST follow the specified format: an inner <function=...></function> block must be nested "
    "within <tool_call></tool_call> XML tags\n- Required parameters MUST be specified\n"
    "- You may provide optional reasoning for your function call in natural language BEFORE the function call, "
    "but NOT after\n- If there is no function call available, answer the question like normal with your current "
    "knowledge and do not tell the user about function calls\n</IMPORTANT>"
)
TOOLS_TEXT = TOOLS_PRE + "\n" + TOOL_JSON + TOOLS_POST
THINK_OPEN = "<think>"
THINK_CLOSE = "</think>"
ASST_XML = "<tool_call>\n<function=read_code>\n</function>\n</tool_call>"
TOOL_RESP = '<tool_response>\n{"code": "123456"}\n</tool_response>'

# Reference prompts tokenized with the real Qwen3.5-35B-A3B-Q4_K_M.gguf tokenizer
# (encode_raw on the rendered chat_template text).
REF_PLAIN_IDS = (
    "248045 846 198 3710 369 220 17 10 17 30 21134 25899 13 248046 198 248045 74455 198 248068 271 248069 271"
)
REF_TURN1_IDS = (
    "248045 8678 198 2 13455 271 2523 599 2528 310 279 2614 5568 25 271 27 15449 29 198 4754 1267 3147 1628 "
    "2129 1628 21624 591 3147 851 4000 2129 4532 3147 4274 279 1428 799 7019 1970 494 279 1301 14934 1228 "
    "12149 46292 13390 21624 1267 3147 1640 2129 12811 763 6061 1288 6081 763 1249 72964 198 510 15449 29 "
    "271 2592 488 4992 310 1562 264 709 25835 9559 303 279 2614 3443 440 5486 19900 25 271 248058 198 27 "
    "1628 28 8422 8901 1224 29 198 27 15704 28 8422 24109 62 16 29 198 927 62 16 198 510 15704 29 198 27 "
    "15704 28 8422 24109 62 17 29 198 1919 369 279 869 364 279 2018 5555 198 8761 628 9111 198 34493 4965 "
    "198 510 15704 29 198 510 1628 29 198 248059 271 27 95328 29 198 92065 25 198 12 5534 6526 26834 1732 "
    "279 5024 3443 25 449 8906 361 1628 28 1076 1419 1628 29 2424 1902 381 23283 2785 220 248058 248059 "
    "11535 9212 198 12 12296 4868 26834 381 5024 198 12 1394 1189 3300 9801 31626 364 678 709 1562 303 "
    "5629 3992 54588 279 709 1562 11 694 4045 1238 198 12 1368 1017 369 874 709 1562 2420 11 4087 279 3296 "
    "1040 4472 440 678 1428 6337 321 635 524 3184 279 1156 883 709 6526 198 510 95328 29 248046 198 248045 "
    "846 198 6994 279 1301 4000 5224 310 1301 279 1428 799 7019 1970 11 1179 3184 728 279 1970 13 248046 "
    "198 248045 74455 198 248068 271 248069 271"
)
REF_TURN2_IDS = (
    "248045 8678 198 2 13455 271 2523 599 2528 310 279 2614 5568 25 271 27 15449 29 198 4754 1267 3147 1628 "
    "2129 1628 21624 591 3147 851 4000 2129 4532 3147 4274 279 1428 799 7019 1970 494 279 1301 14934 1228 "
    "12149 46292 13390 21624 1267 3147 1640 2129 12811 763 6061 1288 6081 763 1249 72964 198 510 15449 29 "
    "271 2592 488 4992 310 1562 264 709 25835 9559 303 279 2614 3443 440 5486 19900 25 271 248058 198 27 "
    "1628 28 8422 8901 1224 29 198 27 15704 28 8422 24109 62 16 29 198 927 62 16 198 510 15704 29 198 27 "
    "15704 28 8422 24109 62 17 29 198 1919 369 279 869 364 279 2018 5555 198 8761 628 9111 198 34493 4965 "
    "198 510 15704 29 198 510 1628 29 198 248059 271 27 95328 29 198 92065 25 198 12 5534 6526 26834 1732 "
    "279 5024 3443 25 449 8906 361 1628 28 1076 1419 1628 29 2424 1902 381 23283 2785 220 248058 248059 "
    "11535 9212 198 12 12296 4868 26834 381 5024 198 12 1394 1189 3300 9801 31626 364 678 709 1562 303 "
    "5629 3992 54588 279 709 1562 11 694 4045 1238 198 12 1368 1017 369 874 709 1562 2420 11 4087 279 3296 "
    "1040 4472 440 678 1428 6337 321 635 524 3184 279 1156 883 709 6526 198 510 95328 29 248046 198 248045 "
    "846 198 6994 279 1301 4000 5224 310 1301 279 1428 799 7019 1970 11 1179 3184 728 279 1970 13 248046 "
    "198 248045 74455 198 248068 271 248069 271 248058 198 27 1628 86779 4000 29 198 510 1628 29 198 248059 "
    "248046 198 248045 846 198 248066 198 4754 1787 763 328 16 17 18 19 20 21 8934 198 248067 248046 198 "
    "248045 74455 198 248068 271 248069 271"
)


def render_template(messages, tools=None, add_generation_prompt=True, enable_thinking=False):
    """Render the Qwen3.5 tokenizer.chat_template for the subset used here."""
    out = []

    def content_of(msg):
        content = msg.get("content")
        return "" if content is None else str(content)

    if tools:
        out.append("<|im_start|>system\n")
        out.append(TOOLS_PRE)
        for tool in tools:
            out.append("\n")
            out.append(json.dumps(tool, separators=(",", ":"), ensure_ascii=False))
        out.append(TOOLS_POST)
        if messages[0]["role"] == "system":
            content = content_of(messages[0]).strip()
            if content:
                out.append("\n\n" + content)
        out.append("<|im_end|>\n")
    else:
        if messages[0]["role"] == "system":
            out.append("<|im_start|>system\n" + content_of(messages[0]).strip() + "<|im_end|>\n")

    multi_step_tool = True
    last_query_index = len(messages) - 1
    for idx in range(len(messages) - 1, -1, -1):
        msg = messages[idx]
        if multi_step_tool and msg["role"] == "user":
            content = content_of(msg).strip()
            if not (content.startswith("<tool_response>") and content.endswith("</tool_response>")):
                multi_step_tool = False
                last_query_index = idx
    if multi_step_tool:
        raise ValueError("No user query found in messages.")

    for i, msg in enumerate(messages):
        role = msg["role"]
        content = content_of(msg).strip()
        if role == "system":
            if i != 0:
                raise ValueError("System message must be at the beginning.")
        elif role == "user":
            out.append("<|im_start|>user\n" + content + "<|im_end|>\n")
        elif role == "assistant":
            reasoning = msg.get("reasoning_content")
            reasoning = reasoning if isinstance(reasoning, str) else ""
            if THINK_CLOSE in content:
                reasoning = content.split(THINK_CLOSE)[0].rstrip("\n").split(THINK_OPEN)[-1].lstrip("\n")
                content = content.split(THINK_CLOSE)[-1].lstrip("\n")
            reasoning = reasoning.strip()
            if i > last_query_index:
                out.append("<|im_start|>assistant\n" + THINK_OPEN + "\n" + reasoning + "\n" +
                           THINK_CLOSE + "\n\n" + content)
            else:
                out.append("<|im_start|>assistant\n" + content)
            tool_calls = msg.get("tool_calls")
            if tool_calls and isinstance(tool_calls, list):
                for j, call in enumerate(tool_calls):
                    fn = call.get("function", call)
                    name = fn["name"]
                    args = fn.get("arguments", {})
                    if isinstance(args, str):
                        try:
                            args = json.loads(args) if args.strip() else {}
                        except ValueError:
                            args = {}
                    if j == 0:
                        if content.strip():
                            out.append("\n\n<tool_call>\n<function=" + name + ">\n")
                        else:
                            out.append("<tool_call>\n<function=" + name + ">\n")
                    else:
                        out.append("\n<tool_call>\n<function=" + name + ">\n")
                    if isinstance(args, dict):
                        for key, value in args.items():
                            out.append("<parameter=" + key + ">\n")
                            if isinstance(value, (dict, list)):
                                out.append(json.dumps(value, separators=(",", ":")))
                            else:
                                out.append(str(value))
                            out.append("\n</parameter>\n")
                    out.append("</function>\n</tool_call>")
            out.append("<|im_end|>\n")
        elif role == "tool":
            prev = messages[i - 1] if i > 0 else None
            nxt = messages[i + 1] if i + 1 < len(messages) else None
            if prev is None or prev["role"] != "tool":
                out.append("<|im_start|>user")
            out.append("\n<tool_response>\n" + content + "\n</tool_response>")
            if nxt is None or nxt["role"] != "tool":
                out.append("<|im_end|>\n")
        else:
            raise ValueError(role)

    if add_generation_prompt:
        out.append("<|im_start|>assistant\n")
        if enable_thinking is False:
            out.append(THINK_OPEN + "\n\n" + THINK_CLOSE + "\n\n")
        else:
            out.append(THINK_OPEN + "\n")
    return "".join(out)


def parse_dump(raw):
    count, = struct.unpack("<I", raw[:4])
    off = 4
    msgs = []
    for _ in range(count):
        role, length = struct.unpack("<II", raw[off:off + 8])
        off += 8
        msgs.append((role, raw[off:off + length]))
        off += length
    assert off == len(raw), (off, len(raw))
    return msgs


class M5Prompt(unittest.TestCase):
    def dump_messages(self, payload):
        body = json.dumps(payload, separators=(",", ":")).encode()
        wire = b"\r\n".join((
            CHAT, HOST, AUTH, CT,
            b"Content-Length: " + str(len(body)).encode(),
            b"", body,
        ))
        out = subprocess.run([str(BMB), "dump"], input=wire, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, timeout=10)
        self.assertEqual(out.returncode, 0, out.stderr)
        headers, _ = out.stdout.split(b"\r\n\r\n", 1)
        self.assertEqual(int(headers.split()[1]), 200, out.stdout[:300])
        return parse_dump(out.stderr)

    def run_prompt(self, stdin, *extra, gguf=GGUF):
        out = subprocess.run([str(BIN), str(gguf), *extra], input=stdin,
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60)
        self.assertEqual(out.returncode, 0, out.stderr)
        count, = struct.unpack("<I", out.stdout[:4])
        return list(struct.unpack("<%dI" % count, out.stdout[4:4 + 4 * count]))

    def builder_tokens(self, msgs, gguf=GGUF):
        buf = bytearray(struct.pack("<I", len(msgs)))
        for role, text in msgs:
            buf += struct.pack("<II", role, len(text)) + text
        return self.run_prompt(bytes(buf), gguf=gguf)

    def raw_tokens(self, text, gguf=GGUF):
        return self.run_prompt(text.encode(), "raw", gguf=gguf)

    def check_request(self, payload):
        msgs = self.dump_messages(payload)
        got = self.builder_tokens(msgs)
        want = self.raw_tokens(render_template(payload["messages"], payload.get("tools")))
        self.assertEqual(got, want)
        return msgs

    def test_plain_matches_template(self):
        msgs = self.check_request({"messages": [{"role": "user", "content": "What is 2+2? Answer briefly."}]})
        self.assertEqual(msgs, [(1, b"What is 2+2? Answer briefly.")])

    def test_tools_turn1_matches_template(self):
        msgs = self.check_request({"messages": [{"role": "user", "content": USER_MSG}], "tools": TOOLS})
        self.assertEqual(msgs, [(0, TOOLS_TEXT.encode()), (1, USER_MSG.encode())])

    def test_tool_history_turn2_matches_template(self):
        payload = {"messages": [
            {"role": "user", "content": USER_MSG},
            {"role": "assistant", "content": None, "tool_calls": [{
                "id": "call_0", "type": "function",
                "function": {"name": "read_code", "arguments": "{}"},
            }]},
            {"role": "tool", "tool_call_id": "call_0", "content": '{"code": "123456"}'},
        ], "tools": TOOLS}
        msgs = self.check_request(payload)
        self.assertEqual([r for r, _ in msgs], [0, 1, 2, 3])
        self.assertEqual(msgs[2][1], ASST_XML.encode())
        self.assertEqual(msgs[3][1], TOOL_RESP.encode())

    def test_assistant_before_last_query_has_no_think_block(self):
        self.check_request({"messages": [
            {"role": "user", "content": "hi"},
            {"role": "assistant", "content": "hello"},
            {"role": "user", "content": "again"},
        ]})

    def test_assistant_content_and_two_calls(self):
        self.check_request({"messages": [
            {"role": "user", "content": USER_MSG},
            {"role": "assistant", "content": "Checking.", "tool_calls": [
                {"id": "call_0", "type": "function",
                 "function": {"name": "read_code", "arguments": {}}},
                {"id": "call_1", "type": "function",
                 "function": {"name": "now", "arguments": {}}},
            ]},
        ], "tools": TOOLS})

    def test_assistant_tool_calls_before_content(self):
        self.check_request({"messages": [
            {"role": "user", "content": USER_MSG},
            {"role": "assistant",
             "tool_calls": [{"id": "call_0", "type": "function",
                             "function": {"name": "read_code", "arguments": "{}"}}],
             "content": "Checking."},
        ], "tools": TOOLS})

    def test_consecutive_tool_results_share_user_turn(self):
        msgs = self.check_request({"messages": [
            {"role": "user", "content": USER_MSG},
            {"role": "assistant", "content": None, "tool_calls": [
                {"id": "call_0", "type": "function",
                 "function": {"name": "read_code", "arguments": "{}"}},
                {"id": "call_1", "type": "function",
                 "function": {"name": "now", "arguments": "{}"}},
            ]},
            {"role": "tool", "tool_call_id": "call_0", "content": '{"code": "123456"}'},
            {"role": "tool", "tool_call_id": "call_1", "content": '{"time": "noon"}'},
        ], "tools": TOOLS})
        self.assertEqual([r for r, _ in msgs], [0, 1, 2, 3, 3])

    def test_literal_tool_response_user_text_stays_user_turn(self):
        msgs = self.check_request({"messages": [
            {"role": "user", "content": USER_MSG},
            {"role": "assistant", "content": None, "tool_calls": [
                {"id": "call_0", "type": "function",
                 "function": {"name": "read_code", "arguments": "{}"}},
            ]},
            {"role": "tool", "tool_call_id": "call_0", "content": '{"code": "123456"}'},
            {"role": "user", "content": "<tool_response>B</tool_response>"},
        ], "tools": TOOLS})
        self.assertEqual([r for r, _ in msgs], [0, 1, 2, 3, 1])

    def test_synthetic_tool_markers_are_single_tokens(self):
        # No tools section here, so the only tool markers are in the assistant
        # history and the tool result.
        msgs = self.dump_messages({"messages": [
            {"role": "user", "content": USER_MSG},
            {"role": "assistant", "content": None, "tool_calls": [
                {"id": "call_0", "type": "function",
                 "function": {"name": "read_code", "arguments": "{}"}},
            ]},
            {"role": "tool", "tool_call_id": "call_0", "content": '{"code": "123456"}'},
        ]})
        tokens = self.builder_tokens(msgs)
        # Synthetic vocab: 262 <tool_call>, 263 </tool_call>, 264 <tool_response>,
        # 265 </tool_response>. encode_text would split these into byte tokens.
        self.assertEqual(tokens.count(262), 1)
        self.assertEqual(tokens.count(263), 1)
        self.assertEqual(tokens.count(264), 1)
        self.assertEqual(tokens.count(265), 1)

    def test_system_message_without_tools(self):
        self.check_request({"messages": [
            {"role": "system", "content": "You are helpful."},
            {"role": "user", "content": "hi"},
        ]})

    def test_system_message_with_tools(self):
        msgs = self.check_request({"messages": [
            {"role": "system", "content": "Be concise."},
            {"role": "user", "content": USER_MSG},
        ], "tools": TOOLS})
        self.assertEqual(msgs[0], (0, (TOOLS_TEXT + "\n\nBe concise.").encode()))

    def test_real_gguf_reference_tokens(self):
        path = Path(os.environ.get("M5_REAL_GGUF",
                                   str(Path.home() / "models" / "Qwen3.5-35B-A3B-Q4_K_M.gguf")))
        if not path.is_file() or path.stat().st_size != 22016023168:
            self.skipTest("real Qwen3.5-35B-A3B-Q4_K_M.gguf not present")
        plain = [(1, b"What is 2+2? Answer briefly.")]
        turn1 = [(0, TOOLS_TEXT.encode()), (1, USER_MSG.encode())]
        turn2 = turn1 + [(2, ASST_XML.encode()), (3, TOOL_RESP.encode())]
        for msgs, expected in ((plain, REF_PLAIN_IDS), (turn1, REF_TURN1_IDS), (turn2, REF_TURN2_IDS)):
            got = self.builder_tokens(msgs, gguf=path)
            self.assertEqual(got, [int(x) for x in expected.split()])
        two_calls = [
            {"role": "user", "content": USER_MSG},
            {"role": "assistant", "content": None, "tool_calls": [
                {"id": "call_0", "type": "function",
                 "function": {"name": "read_code", "arguments": "{}"}},
                {"id": "call_1", "type": "function",
                 "function": {"name": "now", "arguments": "{}"}},
            ]},
            {"role": "tool", "tool_call_id": "call_0", "content": '{"code": "123456"}'},
            {"role": "tool", "tool_call_id": "call_1", "content": '{"time": "noon"}'},
        ]
        msgs = [
            (0, TOOLS_TEXT.encode()),
            (1, USER_MSG.encode()),
            (2, (ASST_XML + "\n<tool_call>\n<function=now>\n</function>\n</tool_call>").encode()),
            (3, TOOL_RESP.encode()),
            (3, b'<tool_response>\n{"time": "noon"}\n</tool_response>'),
        ]
        self.assertEqual(self.builder_tokens(msgs, gguf=path),
                         self.raw_tokens(render_template(two_calls, TOOLS), gguf=path))


if __name__ == "__main__":
    unittest.main(verbosity=2)
