#!/usr/bin/env python3
"""TinyPlanet API 的 Python 客户端（只用标准库）。

游戏运行时（编辑器里点 Play，或者 -game 启动）会在本机开一个 HTTP 服务，默认 http://127.0.0.1:8765 。

在脚本里用：

    from tinyplanet import TinyPlanet
    tp = TinyPlanet()
    print(tp.state()["mode"])
    tp.teleport("沙发")            # 第一个参数就是指令的第一个位置参数（这里是 target）
    tp.sit("沙发")
    tp.turn_on("tv1")
    tp.move(forward=1, duration=2)
    tp.wait_idle()

指令失败（比如"太重了，搬不动"）会抛出 ApiError；想自己看结果就用 tp.call_raw("pickup", target="冰箱")。

在命令行里用：

    python3 tinyplanet.py commands
    python3 tinyplanet.py state
    python3 tinyplanet.py sit 沙发
    python3 tinyplanet.py move forward=1 duration=2
    python3 tinyplanet.py board_text target=白板 text="你好"
"""

import json
import os
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

DEFAULT_PORT = 8765


class ApiError(RuntimeError):
    """指令没有成功。.reply 是服务器返回的完整 JSON。"""

    def __init__(self, message, reply=None):
        super().__init__(message)
        self.reply = reply or {}


def _saved_port():
    """游戏启动时把实际端口写在 Saved/Api/port.txt（8765 被占用时会顺延）。"""
    here = os.path.dirname(os.path.abspath(__file__))
    path = os.path.join(here, "..", "..", "Saved", "Api", "port.txt")
    try:
        with open(path, "r", encoding="utf-8") as f:
            return int(f.read().strip())
    except (OSError, ValueError):
        return None


class TinyPlanet:
    def __init__(self, port=None, host="127.0.0.1", timeout=10.0):
        self.port = int(port or os.environ.get("TINYPLANET_PORT") or _saved_port() or DEFAULT_PORT)
        self.base = "http://%s:%d" % (host, self.port)
        self.timeout = timeout
        self._positional = None
        # 本机地址不走系统代理
        self._opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))

    # ------------------------------------------------------------------ 底层
    def _request(self, path, payload=None):
        data = None
        headers = {}
        if payload is not None:
            data = json.dumps(payload, ensure_ascii=False).encode("utf-8")
            headers["Content-Type"] = "application/json"
        req = urllib.request.Request(self.base + path, data=data, headers=headers)
        try:
            with self._opener.open(req, timeout=self.timeout) as resp:
                body = resp.read().decode("utf-8")
                kind = resp.headers.get("Content-Type", "")
        except urllib.error.HTTPError as e:
            body = e.read().decode("utf-8", "replace")
            try:
                reply = json.loads(body)
            except ValueError:
                reply = {"ok": False, "error": body or str(e)}
            raise ApiError(reply.get("error", str(e)), reply) from None
        except (urllib.error.URLError, ConnectionError, TimeoutError) as e:
            raise ApiError("连不上游戏（%s）：游戏在运行吗？%s" % (self.base, e)) from None
        return json.loads(body) if "json" in kind else body

    def call_raw(self, cmd, **args):
        """运行一条指令，原样返回 {"ok":..., "cmd":..., "result"/"error":..., "message"?:...}。"""
        args = {k: v for k, v in args.items() if v is not None}
        try:
            return self._request("/api/" + urllib.parse.quote(cmd), args)
        except ApiError as e:
            if e.reply:
                return e.reply
            raise

    def call(self, cmd, **args):
        """运行一条指令，返回它的 result；失败时抛出 ApiError。"""
        reply = self.call_raw(cmd, **args)
        if not reply.get("ok"):
            raise ApiError(reply.get("error", "failed"), reply)
        result = reply.get("result", {})
        if "message" in reply:
            result.setdefault("message", reply["message"])
        return result

    def batch(self, calls, stop_on_error=False):
        """一次请求里按顺序运行多条指令（同一帧内执行）。calls = [("sit", {"target": "沙发"}), ("turn_on", {"target": "tv1"})]"""
        payload = {"calls": [{"cmd": c, "args": a or {}} for c, a in calls], "stop_on_error": stop_on_error}
        return self._request("/api/batch", payload)["results"]

    def line(self, text):
        """运行一行控制台写法的指令：tp.line("move forward=1 duration=2")。原样返回服务器的回答。"""
        return self._request("/api/line", {"line": text})

    def docs(self):
        """指令表（Markdown 文本）。"""
        return self._request("/api/docs")

    def commands(self):
        return self.call("commands")["commands"]

    # ------------------------------------------------------------------ tp.sit("沙发") 这样的写法
    def _positional_names(self, cmd):
        if self._positional is None:
            table = {}
            for c in self.commands():
                # "target? on? lat?" -> 位置参数取文档里列出的顺序
                table[c["name"]] = [p.rstrip("?") for p in c["params"].split()]
            self._positional = table
        return self._positional.get(cmd, [])

    def __getattr__(self, cmd):
        if cmd.startswith("_"):
            raise AttributeError(cmd)

        def run(*positional, **args):
            names = self._positional_names(cmd)
            for i, value in enumerate(positional):
                if i >= len(names):
                    raise TypeError("%s() 最多接受 %d 个位置参数（%s）" % (cmd, len(names), ", ".join(names)))
                args.setdefault(names[i], value)
            return self.call(cmd, **args)

        run.__name__ = cmd
        return run

    # ------------------------------------------------------------------ 等待
    def wait(self, seconds):
        time.sleep(seconds)

    def wait_until(self, test, timeout=30.0, interval=0.1):
        """反复取 state，直到 test(state) 为真；返回那时的 state。超时抛出 ApiError。"""
        end = time.time() + timeout
        while True:
            state = self.call("state")
            if test(state):
                return state
            if time.time() >= end:
                raise ApiError("等了 %.0f 秒还没等到" % timeout, {"state": state})
            time.sleep(interval)

    def wait_idle(self, timeout=60.0):
        """等 move / walk_to / drive 这些持续动作结束。"""
        return self.wait_until(lambda s: not s.get("moving_by_api"), timeout)

    def walk(self, target=None, timeout=30.0, **args):
        """walk_to 并等它走完；返回最后的状态（"arrived" / "blocked" / "timeout" / "cancelled"）。"""
        self.call("walk_to", target=target, timeout=timeout, **args)
        state = self.wait_until(lambda s: s["walk"]["status"] != "walking", timeout + 5)
        return state["walk"]["status"]


def _parse_cli_value(text):
    try:
        return json.loads(text)
    except ValueError:
        return text


def main(argv):
    if len(argv) < 2 or argv[1] in ("-h", "--help"):
        print(__doc__)
        return 0
    tp = TinyPlanet()
    cmd = argv[1]
    if cmd == "docs":
        print(tp.docs())
        return 0
    args, positional = {}, []
    for word in argv[2:]:
        key, eq, value = word.partition("=")
        if eq and key and not word.startswith(("[", "{")):
            args[key] = _parse_cli_value(value)
        else:
            positional.append(_parse_cli_value(word))
    try:
        names = tp._positional_names(cmd)
        for i, value in enumerate(positional):
            if i < len(names):
                args.setdefault(names[i], value)
        reply = tp.call_raw(cmd, **args)
    except ApiError as e:
        print("错误：%s" % e, file=sys.stderr)
        return 2
    print(json.dumps(reply, ensure_ascii=False, indent=2))
    return 0 if reply.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
