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
    tp.wait_for("move")            # 服务器那边等到停下才回答，不用轮询

    tp.search("喝的")              # 按叫法找：名字、类别、常用说法（杯子 / cup / book…）
    tp.rooms()                     # 各个房间里有什么，我在哪
    tp.objects(room="kitchen", brief=True)
    tp.turn_on("手电筒")
    tp.use("杯子@kitchen")          # target 可以带房间：名字@房间、客厅的遥控器

指令失败（比如"太重了，搬不动"）会抛出 ApiError；想自己看结果就用 tp.call_raw("pickup", target="冰箱")。

在命令行里用：

    python3 tinyplanet.py commands
    python3 tinyplanet.py state
    python3 tinyplanet.py sit 沙发
    python3 tinyplanet.py move forward=1 duration=2
    python3 tinyplanet.py board_text target=白板 text="你好"
    python3 tinyplanet.py search 杯子
    python3 tinyplanet.py --compact objects room=kitchen brief=true
"""

import http.client
import json
import os
import sys
import time
import urllib.parse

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
    def __init__(self, port=None, host="127.0.0.1", timeout=10.0, compact=True):
        self.port = int(port or os.environ.get("TINYPLANET_PORT") or _saved_port() or DEFAULT_PORT)
        self.host = host
        self.base = "http://%s:%d" % (host, self.port)
        self.timeout = timeout
        self.compact = compact          # 让服务器返回不带缩进的 JSON（更小更快）
        self._positional = None
        self._conn = None               # 复用同一条连接（本机地址，不走代理）

    # ------------------------------------------------------------------ 底层
    def close(self):
        if self._conn is not None:
            self._conn.close()
            self._conn = None

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def _send(self, method, path, body, headers, timeout):
        if self._conn is None:
            self._conn = http.client.HTTPConnection(self.host, self.port, timeout=timeout)
        self._conn.timeout = timeout
        if self._conn.sock is not None:
            self._conn.sock.settimeout(timeout)
        self._conn.request(method, path, body=body, headers=headers)
        resp = self._conn.getresponse()
        data = resp.read()
        if (resp.getheader("Connection") or "").lower() == "close":
            self.close()
        return resp.status, resp.getheader("Content-Type", ""), data

    def _request(self, path, payload=None, timeout=None):
        if self.compact:
            path += ("&" if "?" in path else "?") + "compact=1"
        body = None
        headers = {"Host": "127.0.0.1:%d" % self.port}
        if payload is not None:
            body = json.dumps(payload, ensure_ascii=False).encode("utf-8")
            headers["Content-Type"] = "application/json"
        method = "POST" if body is not None else "GET"
        timeout = timeout or self.timeout
        reused = self._conn is not None
        try:
            status, kind, data = self._send(method, path, body, headers, timeout)
        except (http.client.RemoteDisconnected, BrokenPipeError, ConnectionResetError) as e:
            # 复用的连接已经被服务器关掉了：换一条新连接再发一次
            self.close()
            if not reused:
                raise ApiError("连不上游戏（%s）：%s" % (self.base, e)) from None
            try:
                status, kind, data = self._send(method, path, body, headers, timeout)
            except (OSError, http.client.HTTPException) as e2:
                self.close()
                raise ApiError("连不上游戏（%s）：游戏在运行吗？%s" % (self.base, e2)) from None
        except (OSError, http.client.HTTPException) as e:
            self.close()
            raise ApiError("连不上游戏（%s）：游戏在运行吗？%s" % (self.base, e)) from None
        text = data.decode("utf-8", "replace")
        if status >= 400:
            try:
                reply = json.loads(text)
            except ValueError:
                reply = {"ok": False, "error": text or ("HTTP %d" % status)}
            raise ApiError(reply.get("error", "HTTP %d" % status), reply)
        return json.loads(text) if "json" in kind else text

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

    # ------------------------------------------------------------------ 常用的查询
    def search(self, q, **args):
        """按叫法找东西，返回按匹配程度排好的列表（每条带 score、matched）。"""
        return self.call("search", q=q, **args)["objects"]

    def find(self, q, **args):
        """search 的第一条，找不到返回 None。"""
        hits = self.search(q, limit=1, **args)
        return hits[0] if hits else None

    def rooms(self, name=None):
        return self.call("rooms", name=name)

    def where_am_i(self):
        return self.call("state", fields="room,room_name,mode,position")

    # ------------------------------------------------------------------ 等待
    def wait(self, seconds):
        time.sleep(seconds)

    def wait_for(self, until="idle", timeout=30.0, seconds=None):
        """让服务器等到 until（walk / move / landed / activity / idle）成立再回答，返回那时的结果
        （done、timed_out、waited_s、state）。不用客户端轮询。"""
        args = {"until": until, "timeout": timeout}
        if seconds is not None:
            args["seconds"] = seconds
        reply = self._request("/api/wait", args, timeout=timeout + 10.0)
        if not reply.get("ok"):
            raise ApiError(reply.get("error", "failed"), reply)
        return reply["result"]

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
        """等 move / walk_to / drive 这些持续动作结束，返回那时的 state。"""
        return self.wait_for("move", min(timeout, 120.0))["state"]

    def walk(self, target=None, timeout=30.0, **args):
        """walk_to 并等它走完；返回最后的状态（"arrived" / "blocked" / "timeout" / "cancelled"）。"""
        self.call("walk_to", target=target, timeout=timeout, **args)
        state = self.wait_for("walk", min(timeout + 5, 120.0))["state"]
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
    pretty_reply = True
    if argv[1] == "--compact":
        argv = argv[:1] + argv[2:]
        pretty_reply = False
    if len(argv) < 2:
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
    print(json.dumps(reply, ensure_ascii=False, indent=2 if pretty_reply else None))
    return 0 if reply.get("ok") else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
