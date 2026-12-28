"""Exercise the M5 (Qwen3.5) BMB engine HTTP tool-call and history path.

The harness (build/native_bmb_tc_m5) assembles net/http_openai.inc with
-DBMB_ENGINE -DBM_M5 and runs http_try_handle() against a stdin request with a
fixture engine. M5 replies are the Qwen3.5 XML tool-call form inside
<tool_call> tags; the JSON form used by M3 is not accepted by the M5 parser.
The "dump" fixture writes the parsed/rendered http_msgs to stderr so the test
can compare them with the Qwen3.5 chat template.
"""
import json
import struct
import subprocess
import sys
import unittest
from pathlib import Path

BIN = Path(sys.argv.pop(1) if len(sys.argv) > 1 else "build/native_bmb_tc_m5").resolve()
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
USER_MSG = "Call the read_code tool to read the current one-time code, then tell me the code."
REPLY_M5TOOL = "Hello <tool_call>\n<function=read_code>\n</function>\n</tool_call>"
REPLY_M5WS = "Hi <tool_call>  \n\t<function=read_code> \n </function>\n  </tool_call>"
REPLY_M5PARAMS = (
    "<tool_call>\n<function=read_code>\n<parameter=code>\n1\n</parameter>\n</function>\n</tool_call>"
)
REPLY_M5JSON = 'Hi <tool_call>\n{"name":"read_code","arguments":{}}\n</tool_call>'
REPLY_M5EMPTY = "<tool_call>\n</tool_call>"
REPLY_M5UNCLOSED = "<tool_call>\n<function=read_code>\n</tool_call>"
REPLY_M5TAIL = "<tool_call>\n<function=read_code>\n</function>\nJUNK\n</tool_call>"
REPLY_M5SUFFIX = "Hello <tool_call>\n<function=read_code>\n</function>\n</tool_call>JUNK"


def body(messages, **extra):
    payload = {"messages": messages}
    payload.update(extra)
    return json.dumps(payload, separators=(",", ":")).encode()


def parse_dump(raw):
    count, = struct.unpack("<I", raw[:4])
    off = 4
    msgs = []
    for _ in range(count):
        role, length = struct.unpack("<II", raw[off:off + 8])
        off += 8
        msgs.append((role, raw[off:off + length].decode()))
        off += length
    assert off == len(raw), (off, len(raw))
    return msgs


class BmbM5ToolCall(unittest.TestCase):
    def run_harness(self, mode, payload):
        wire = b"\r\n".join((
            CHAT, HOST, AUTH, CT,
            b"Content-Length: " + str(len(payload)).encode(),
            b"", payload,
        ))
        out = subprocess.run([BIN, mode], input=wire, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, timeout=10)
        self.assertEqual(out.returncode, 0, out.stderr)
        headers, resp = out.stdout.split(b"\r\n\r\n", 1)
        self.assertEqual(int(headers.split()[1]), 200, out.stdout[:300])
        return json.loads(resp), out.stderr

    def message(self, r):
        choice = r["choices"][0]
        return choice["message"], choice["finish_reason"]

    def test_xml_call_detected(self):
        msg, finish = self.message(self.run_harness(
            "m5tool", body([{"role": "user", "content": USER_MSG}], tools=TOOLS))[0])
        self.assertEqual(finish, "tool_calls")
        self.assertEqual(msg.get("content"), "Hello")
        call = msg["tool_calls"][0]
        self.assertEqual(call["type"], "function")
        self.assertTrue(call["id"].startswith("call_"))
        self.assertEqual(call["function"]["name"], "read_code")
        self.assertEqual(call["function"]["arguments"], "{}")

    def test_xml_call_whitespace_variant(self):
        msg, finish = self.message(self.run_harness(
            "m5ws", body([{"role": "user", "content": USER_MSG}], tools=TOOLS))[0])
        self.assertEqual(finish, "tool_calls")
        self.assertEqual(msg.get("content"), "Hi")
        self.assertEqual(msg["tool_calls"][0]["function"]["name"], "read_code")
        self.assertEqual(msg["tool_calls"][0]["function"]["arguments"], "{}")

    def test_json_call_rejected(self):
        msg, finish = self.message(self.run_harness(
            "m5json", body([{"role": "user", "content": USER_MSG}], tools=TOOLS))[0])
        self.assertEqual(finish, "stop")
        self.assertEqual(msg.get("content"), REPLY_M5JSON)
        self.assertNotIn("tool_calls", msg)

    def test_parameterized_call_rejected(self):
        msg, finish = self.message(self.run_harness(
            "m5params", body([{"role": "user", "content": USER_MSG}], tools=TOOLS))[0])
        self.assertEqual(finish, "stop")
        self.assertEqual(msg.get("content"), REPLY_M5PARAMS)
        self.assertNotIn("tool_calls", msg)

    def test_empty_call_rejected(self):
        msg, finish = self.message(self.run_harness(
            "m5empty", body([{"role": "user", "content": USER_MSG}], tools=TOOLS))[0])
        self.assertEqual(finish, "stop")
        self.assertEqual(msg.get("content"), REPLY_M5EMPTY)
        self.assertNotIn("tool_calls", msg)

    def test_unclosed_call_rejected(self):
        msg, finish = self.message(self.run_harness(
            "m5unclosed", body([{"role": "user", "content": USER_MSG}], tools=TOOLS))[0])
        self.assertEqual(finish, "stop")
        self.assertEqual(msg.get("content"), REPLY_M5UNCLOSED)
        self.assertNotIn("tool_calls", msg)

    def test_trailing_text_rejected(self):
        msg, finish = self.message(self.run_harness(
            "m5tail", body([{"role": "user", "content": USER_MSG}], tools=TOOLS))[0])
        self.assertEqual(finish, "stop")
        self.assertEqual(msg.get("content"), REPLY_M5TAIL)
        self.assertNotIn("tool_calls", msg)

    def test_outer_suffix_rejected(self):
        msg, finish = self.message(self.run_harness(
            "m5suffix", body([{"role": "user", "content": USER_MSG}], tools=TOOLS))[0])
        self.assertEqual(finish, "stop")
        self.assertEqual(msg.get("content"), REPLY_M5SUFFIX)
        self.assertNotIn("tool_calls", msg)

    def test_no_tools_leaves_xml_text(self):
        msg, finish = self.message(self.run_harness(
            "m5tool", body([{"role": "user", "content": USER_MSG}]))[0])
        self.assertEqual(finish, "stop")
        self.assertEqual(msg.get("content"), REPLY_M5TOOL)
        self.assertNotIn("tool_calls", msg)

    def test_tools_system_text(self):
        _, err = self.run_harness(
            "dump", body([{"role": "user", "content": USER_MSG}], tools=TOOLS))
        msgs = parse_dump(err)
        self.assertEqual(msgs, [(0, TOOLS_TEXT), (1, USER_MSG)])

    def test_caller_system_content_follows_tools(self):
        _, err = self.run_harness(
            "dump", body([{"role": "system", "content": "Be concise."},
                          {"role": "user", "content": USER_MSG}], tools=TOOLS))
        msgs = parse_dump(err)
        self.assertEqual(msgs, [(0, TOOLS_TEXT + "\n\nBe concise."), (1, USER_MSG)])

    def test_empty_system_content_skips_separator(self):
        for content in ("", None):
            _, err = self.run_harness(
                "dump", body([{"role": "system", "content": content},
                              {"role": "user", "content": USER_MSG}], tools=TOOLS))
            msgs = parse_dump(err)
            self.assertEqual(msgs, [(0, TOOLS_TEXT), (1, USER_MSG)], content)

    def test_tool_history_rendered(self):
        messages = [
            {"role": "user", "content": USER_MSG},
            {"role": "assistant", "content": None, "tool_calls": [{
                "id": "call_0", "type": "function",
                "function": {"name": "read_code", "arguments": "{}"},
            }]},
            {"role": "tool", "tool_call_id": "call_0", "content": '{"code": "123456"}'},
        ]
        _, err = self.run_harness("dump", body(messages, tools=TOOLS))
        msgs = parse_dump(err)
        self.assertEqual(msgs, [
            (0, TOOLS_TEXT),
            (1, USER_MSG),
            (2, "<tool_call>\n<function=read_code>\n</function>\n</tool_call>"),
            (3, '<tool_response>\n{"code": "123456"}\n</tool_response>'),
        ])

    def test_assistant_content_with_two_calls(self):
        messages = [
            {"role": "user", "content": USER_MSG},
            {"role": "assistant", "content": "Checking.",
             "tool_calls": [
                 {"id": "call_0", "type": "function",
                  "function": {"name": "read_code", "arguments": {}}},
                 {"id": "call_1", "type": "function",
                  "function": {"name": "now", "arguments": {}}},
             ]},
        ]
        _, err = self.run_harness("dump", body(messages, tools=TOOLS))
        msgs = parse_dump(err)
        self.assertEqual(msgs[2], (2, (
            "Checking.\n\n<tool_call>\n<function=read_code>\n</function>\n</tool_call>\n"
            "<tool_call>\n<function=now>\n</function>\n</tool_call>")))

    def test_assistant_tool_calls_before_content(self):
        # JSON object field order must not change the rendered message: content
        # always precedes the tool calls in the Qwen3.5 template.
        messages = [
            {"role": "user", "content": USER_MSG},
            {"role": "assistant",
             "tool_calls": [{"id": "call_0", "type": "function",
                             "function": {"name": "read_code", "arguments": "{}"}}],
             "content": "Checking."},
        ]
        _, err = self.run_harness("dump", body(messages, tools=TOOLS))
        msgs = parse_dump(err)
        self.assertEqual(msgs[2], (2, (
            "Checking.\n\n<tool_call>\n<function=read_code>\n</function>\n</tool_call>")))


if __name__ == "__main__":
    unittest.main(verbosity=2)
