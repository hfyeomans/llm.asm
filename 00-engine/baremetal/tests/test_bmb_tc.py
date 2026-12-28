"""Exercise the BMB engine HTTP tool-call path (tests/native_bmb_tc.asm).

The harness assembles the real net/http_openai.inc with -DBMB_ENGINE and runs
http_try_handle() against a stdin request with a fixture engine, like
tests/test_http_security.py does for the QWEN35 engine build.
"""
import json
import subprocess
import sys
import unittest
from pathlib import Path

BIN = Path(sys.argv.pop(1) if len(sys.argv) > 1 else "build/native_bmb_tc").resolve()
HOST = b"Host: 10.0.0.1:8080"
TOKEN = b"0123456789abcdef0123456789abcdef"
AUTH = b"Authorization: Bearer " + TOKEN
CT = b"Content-Type: application/json"
CHAT = b"POST /v1/chat/completions HTTP/1.1"
USER = [{"role": "user", "content": "read the code"}]
TOOLS = [{
    "type": "function",
    "function": {
        "name": "read_code",
        "description": "Return the current read-only code.",
        "parameters": {"type": "object", "properties": {}},
    },
}]
REPLY_TOOL = 'Hello <tool_call>{"name":"read_code","arguments":{}}</tool_call>'
REPLY_BADCALL = "Hi <tool_call>{}</tool_call> and more"
BIG_PREFIX = 16000
BIG_SLASHES = 16000


def body(**extra):
    payload = {"messages": USER}
    payload.update(extra)
    return json.dumps(payload).encode()


class BmbToolCall(unittest.TestCase):
    def exchange_raw(self, mode, payload, status=200):
        wire = b"\r\n".join((
            CHAT, HOST, AUTH, CT,
            b"Content-Length: " + str(len(payload)).encode(),
            b"", payload,
        ))
        out = subprocess.run([BIN, mode], input=wire, stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, timeout=10)
        self.assertEqual(out.returncode, 0, out.stderr)
        headers, resp = out.stdout.split(b"\r\n\r\n", 1)
        self.assertEqual(int(headers.split()[1]), status, out.stdout[:300])
        return headers, resp

    def exchange(self, mode, payload, status=200):
        _, resp = self.exchange_raw(mode, payload, status)
        return json.loads(resp)

    def message(self, r):
        choice = r["choices"][0]
        return choice["message"], choice["finish_reason"]

    def test_no_tools_leaves_text(self):
        msg, finish = self.message(self.exchange("tool", body()))
        self.assertEqual(msg.get("content"), REPLY_TOOL)
        self.assertNotIn("tool_calls", msg)
        self.assertEqual(finish, "stop")

    def test_tools_detects_call(self):
        msg, finish = self.message(self.exchange("tool", body(tools=TOOLS)))
        self.assertEqual(finish, "tool_calls")
        self.assertEqual(msg.get("content"), "Hello")
        call = msg["tool_calls"][0]
        self.assertEqual(call["type"], "function")
        self.assertTrue(call["id"].startswith("call_"))
        self.assertEqual(call["function"]["name"], "read_code")
        self.assertEqual(call["function"]["arguments"], "{}")

    def test_tool_choice_none_leaves_text(self):
        msg, finish = self.message(
            self.exchange("tool", body(tools=TOOLS, tool_choice="none")))
        self.assertEqual(msg.get("content"), REPLY_TOOL)
        self.assertNotIn("tool_calls", msg)
        self.assertEqual(finish, "stop")

    def test_empty_tools_list_leaves_text(self):
        msg, finish = self.message(self.exchange("tool", body(tools=[])))
        self.assertEqual(msg.get("content"), REPLY_TOOL)
        self.assertNotIn("tool_calls", msg)
        self.assertEqual(finish, "stop")

    def test_rejected_call_keeps_full_reply(self):
        msg, finish = self.message(self.exchange("badcall", body(tools=TOOLS)))
        self.assertEqual(msg.get("content"), REPLY_BADCALL)
        self.assertNotIn("tool_calls", msg)
        self.assertEqual(finish, "stop")

    def test_big_call_fits_with_prefix(self):
        # Escaped full reply + escaped args would exceed the 64 KiB response
        # buffer; the settled content is the 16000-byte prefix plus the call,
        # which fits.
        msg, finish = self.message(self.exchange("big", body(tools=TOOLS)))
        self.assertEqual(finish, "tool_calls")
        self.assertEqual(msg.get("content"), "a" * BIG_PREFIX)
        call = msg["tool_calls"][0]
        self.assertEqual(call["function"]["name"], "read_code")
        self.assertEqual(json.loads(call["function"]["arguments"]),
                         {"x": "\\" * (BIG_SLASHES // 2)})

    def test_engine_error_returns_400(self):
        r = self.exchange("fail", body(), status=400)
        self.assertIn("context window", r["error"]["message"])

    def test_truncated_tail_keeps_tool_call(self):
        # A complete call followed by 33 KiB of text overflows the 32 KiB
        # collector; the accepted call must keep finish_reason=tool_calls.
        msg, finish = self.message(self.exchange("over", body(tools=TOOLS)))
        self.assertEqual(finish, "tool_calls")
        self.assertEqual(msg.get("content"), "Hello")
        self.assertEqual(msg["tool_calls"][0]["function"]["name"], "read_code")

    def test_stream_sends_text(self):
        headers, raw = self.exchange_raw("tool", body(stream=True))
        self.assertIn(b"text/event-stream", headers.lower())
        text = raw.decode()
        pieces = []
        finish = None
        for line in text.splitlines():
            if line.startswith("data: ") and line != "data: [DONE]":
                choice = json.loads(line[6:])["choices"][0]
                pieces.append(choice.get("delta", {}).get("content") or "")
                if choice.get("finish_reason"):
                    finish = choice["finish_reason"]
        self.assertEqual("".join(pieces), REPLY_TOOL)
        self.assertEqual(finish, "stop")
        self.assertIn("data: [DONE]", text)

    def test_stream_engine_error_returns_400(self):
        r = self.exchange("fail", body(stream=True), status=400)
        self.assertIn("context window", r["error"]["message"])

    def test_engine_failure_returns_503(self):
        r = self.exchange("fault", body(), status=503)
        self.assertIn("engine failed", r["error"]["message"])

    def test_stream_engine_failure_returns_503(self):
        r = self.exchange("fault", body(stream=True), status=503)
        self.assertIn("engine failed", r["error"]["message"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
