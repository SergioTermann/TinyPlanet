#!/usr/bin/env python3
"""TinyPlanet game server: accounts, everyone's planet list, visit requests and guestbooks.

Python standard library only (no installs). Data lives in one SQLite file (Server/data/tinyplanet.db by default).

    python3 Server/tinyplanet_server.py                 # listens on 0.0.0.0:8790 (this computer and the local network)
    python3 Server/tinyplanet_server.py --host 127.0.0.1 --port 8790 --data /path/to/dir

What it keeps:
  - accounts: a name (case-insensitive, unique) and a password (PBKDF2-SHA256, 200k rounds, per-user salt);
    signing in hands out a random token the game keeps.
  - planets: each player's list. A planet is the player's own id for it, a name, the seed it grows from, and what
    the owner changed on it (the wish edits and the named places, as the game saves them). Memo boards, notes,
    photos and settings never leave the device.
  - visits: anyone may ask to visit someone's planet; the owner says yes or no (and can take a yes back).
    Only the owner and approved visitors can download a planet, read its guestbook or write in it.

  - live rooms (memory only): everyone on the same planet at the same time - its owner and the visitors they
    approved - sends where they are and how they stand a few times a second and gets the others back, with a
    shared chat. Nothing of it is written to disk.

The HTTP API is plain JSON (see Docs/Online.md). It speaks plain HTTP: run it at home or behind HTTPS (a reverse
proxy) when it faces the internet.
"""

import argparse
import hashlib
import hmac
import ipaddress
import json
import os
import re
import secrets
import socket
import sqlite3
import subprocess
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import unquote, urlparse

MAX_BODY = 4 * 1024 * 1024          # a planet's edits can be a few hundred KB
MAX_PLANETS = 30
MAX_NOTE = 300
TOKEN_DAYS = 180
NAME_RE = re.compile(r"^[^\x00-\x1f\x7f]{1,16}$")
PID_RE = re.compile(r"^[A-Za-z0-9_-]{1,40}$")

SCHEMA = """
CREATE TABLE IF NOT EXISTS users (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    name TEXT NOT NULL UNIQUE COLLATE NOCASE,
    salt BLOB NOT NULL,
    hash BLOB NOT NULL,
    created REAL NOT NULL
);
CREATE TABLE IF NOT EXISTS tokens (
    token TEXT PRIMARY KEY,
    user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    created REAL NOT NULL
);
CREATE TABLE IF NOT EXISTS planets (
    owner_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    pid TEXT NOT NULL,
    name TEXT NOT NULL,
    seed INTEGER NOT NULL,
    edits TEXT NOT NULL DEFAULT '',
    places TEXT NOT NULL DEFAULT '',
    created REAL NOT NULL,
    updated REAL NOT NULL,
    PRIMARY KEY (owner_id, pid)
);
CREATE TABLE IF NOT EXISTS visits (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    owner_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    pid TEXT NOT NULL,
    visitor_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    status TEXT NOT NULL,              -- pending / approved / denied
    message TEXT NOT NULL DEFAULT '',
    created REAL NOT NULL,
    decided REAL,
    UNIQUE (owner_id, pid, visitor_id)
);
CREATE TABLE IF NOT EXISTS notes (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    owner_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    pid TEXT NOT NULL,
    author_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    text TEXT NOT NULL,
    created REAL NOT NULL
);
"""


class ApiError(Exception):
    def __init__(self, status, message):
        super().__init__(message)
        self.status = status
        self.message = message


def hash_password(password, salt):
    return hashlib.pbkdf2_hmac("sha256", password.encode("utf-8"), salt, 200_000)


class Store:
    """All the data, behind one lock (SQLite in one file; the game sends a handful of requests a minute)."""

    def __init__(self, path):
        self.db = sqlite3.connect(path, check_same_thread=False)
        self.db.row_factory = sqlite3.Row
        self.db.execute("PRAGMA foreign_keys = ON")
        self.db.executescript(SCHEMA)
        self.lock = threading.Lock()
        self.edited = {}   # (owner_id, pid) -> when its edits or places last changed (since this server started)
        self.fails = {}   # name -> (count, locked_until)

    # ---- accounts ----
    def sign_in(self, name, password, create):
        name = (name or "").strip()
        if not NAME_RE.match(name):
            raise ApiError(400, "名字要 1–16 个字")
        if not (4 <= len(password or "") <= 64):
            raise ApiError(400, "联机密码要 4–64 个字符")
        key = name.lower()
        count, until = self.fails.get(key, (0, 0.0))
        if time.time() < until:
            raise ApiError(429, f"错太多次了，{int(until - time.time()) + 1} 秒后再试")
        row = self.db.execute("SELECT * FROM users WHERE name = ?", (name,)).fetchone()
        created = False
        if row is None:
            if not create:
                raise ApiError(404, "服务器上还没有这个名字")
            salt = secrets.token_bytes(16)
            cur = self.db.execute("INSERT INTO users (name, salt, hash, created) VALUES (?, ?, ?, ?)",
                                  (name, salt, hash_password(password, salt), time.time()))
            uid, created = cur.lastrowid, True
        else:
            if not hmac.compare_digest(hash_password(password, row["salt"]), row["hash"]):
                count += 1
                self.fails[key] = (count, time.time() + (5 * (count - 2) if count >= 3 else 0))
                raise ApiError(403, "联机密码不对")
            uid, name = row["id"], row["name"]
        self.fails.pop(key, None)
        token = secrets.token_urlsafe(32)
        self.db.execute("INSERT INTO tokens (token, user_id, created) VALUES (?, ?, ?)", (token, uid, time.time()))
        self.db.commit()
        return {"token": token, "name": name, "created": created}

    def user_for(self, token):
        if not token:
            raise ApiError(401, "没有联机")
        row = self.db.execute(
            "SELECT users.* , tokens.created AS tcreated FROM tokens JOIN users ON users.id = tokens.user_id WHERE token = ?",
            (token,)).fetchone()
        if row is None or time.time() - row["tcreated"] > TOKEN_DAYS * 86400:
            raise ApiError(401, "联机过期了，再登录一次")
        return row

    def sign_out(self, token):
        self.db.execute("DELETE FROM tokens WHERE token = ?", (token,))
        self.db.commit()

    def find_user(self, name):
        row = self.db.execute("SELECT * FROM users WHERE name = ?", ((name or "").strip(),)).fetchone()
        if row is None:
            raise ApiError(404, f"服务器上没有叫「{name}」的人")
        return row

    # ---- planets ----
    def put_planet(self, user, pid, body):
        if not PID_RE.match(pid or ""):
            raise ApiError(400, "星球编号不对")
        name = str(body.get("name", "")).strip()[:24] or "星球"
        try:
            seed = int(body.get("seed"))
        except (TypeError, ValueError):
            raise ApiError(400, "需要 seed")
        edits, places = body.get("edits"), body.get("places")
        now = time.time()
        old = self.db.execute("SELECT * FROM planets WHERE owner_id = ? AND pid = ?", (user["id"], pid)).fetchone()
        if old is None:
            n = self.db.execute("SELECT COUNT(*) FROM planets WHERE owner_id = ?", (user["id"],)).fetchone()[0]
            if n >= MAX_PLANETS:
                raise ApiError(400, f"最多 {MAX_PLANETS} 颗星球")
            self.db.execute("INSERT INTO planets (owner_id, pid, name, seed, edits, places, created, updated) VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
                            (user["id"], pid, name, seed, edits if isinstance(edits, str) else "",
                             places if isinstance(places, str) else "", now, now))
        else:
            if (isinstance(edits, str) and edits != old["edits"]) or (isinstance(places, str) and places != old["places"]):
                self.edited[(user["id"], pid)] = now   # visitors in the room fetch it again
            self.db.execute("UPDATE planets SET name = ?, seed = ?, edits = ?, places = ?, updated = ? WHERE owner_id = ? AND pid = ?",
                            (name, seed, edits if isinstance(edits, str) else old["edits"],
                             places if isinstance(places, str) else old["places"], now, user["id"], pid))
        self.db.commit()
        return {"pid": pid, "name": name, "seed": seed}

    def delete_planet(self, user, pid):
        self.db.execute("DELETE FROM planets WHERE owner_id = ? AND pid = ?", (user["id"], pid))
        self.db.execute("DELETE FROM visits WHERE owner_id = ? AND pid = ?", (user["id"], pid))
        self.db.execute("DELETE FROM notes WHERE owner_id = ? AND pid = ?", (user["id"], pid))
        self.db.commit()
        return {"deleted": pid}

    def planet_row(self, owner_id, pid):
        row = self.db.execute("SELECT * FROM planets WHERE owner_id = ? AND pid = ?", (owner_id, pid)).fetchone()
        if row is None:
            raise ApiError(404, "没有这颗星球")
        return row

    def may_see(self, user, owner_id, pid):
        if user["id"] == owner_id:
            return True
        row = self.db.execute("SELECT status FROM visits WHERE owner_id = ? AND pid = ? AND visitor_id = ?",
                              (owner_id, pid, user["id"])).fetchone()
        return row is not None and row["status"] == "approved"

    def planets_of(self, user, owner_name):
        owner = self.find_user(owner_name)
        out = []
        for p in self.db.execute("SELECT pid, name, seed, created, updated FROM planets WHERE owner_id = ? ORDER BY created",
                                 (owner["id"],)):
            item = {"pid": p["pid"], "name": p["name"], "created": p["created"]}
            if owner["id"] == user["id"]:
                item["seed"] = p["seed"]
                item["status"] = "mine"
            else:
                v = self.db.execute("SELECT id, status FROM visits WHERE owner_id = ? AND pid = ? AND visitor_id = ?",
                                    (owner["id"], p["pid"], user["id"])).fetchone()
                item["status"] = v["status"] if v else "none"
                if v:
                    item["visit_id"] = v["id"]
            out.append(item)
        return {"owner": owner["name"], "planets": out}

    def content(self, user, owner_name, pid):
        owner = self.find_user(owner_name)
        p = self.planet_row(owner["id"], pid)
        if not self.may_see(user, owner["id"], pid):
            raise ApiError(403, "主人还没同意你来")
        return {"owner": owner["name"], "pid": pid, "name": p["name"], "seed": p["seed"],
                "edits": p["edits"], "places": p["places"], "updated": p["updated"]}

    # ---- visits ----
    def request_visit(self, user, owner_name, pid, message):
        owner = self.find_user(owner_name)
        if owner["id"] == user["id"]:
            raise ApiError(400, "这是你自己的星球")
        self.planet_row(owner["id"], pid)
        message = str(message or "").strip()[:MAX_NOTE]
        old = self.db.execute("SELECT * FROM visits WHERE owner_id = ? AND pid = ? AND visitor_id = ?",
                              (owner["id"], pid, user["id"])).fetchone()
        now = time.time()
        if old is None:
            self.db.execute("INSERT INTO visits (owner_id, pid, visitor_id, status, message, created) VALUES (?, ?, ?, 'pending', ?, ?)",
                            (owner["id"], pid, user["id"], message, now))
        elif old["status"] == "approved":
            return {"status": "approved"}
        else:
            self.db.execute("UPDATE visits SET status = 'pending', message = ?, created = ?, decided = NULL WHERE id = ?",
                            (message, now, old["id"]))
        self.db.commit()
        return {"status": "pending"}

    def visits(self, user):
        def rows(sql):
            return [dict(r) for r in self.db.execute(sql, (user["id"],))]
        incoming = rows("""SELECT visits.id, visits.pid, planets.name AS planet, users.name AS visitor, visits.status,
                                  visits.message, visits.created, visits.decided
                           FROM visits JOIN users ON users.id = visits.visitor_id
                           JOIN planets ON planets.owner_id = visits.owner_id AND planets.pid = visits.pid
                           WHERE visits.owner_id = ? ORDER BY visits.created DESC""")
        outgoing = rows("""SELECT visits.id, visits.pid, planets.name AS planet, users.name AS owner, visits.status,
                                  visits.message, visits.created, visits.decided
                           FROM visits JOIN users ON users.id = visits.owner_id
                           JOIN planets ON planets.owner_id = visits.owner_id AND planets.pid = visits.pid
                           WHERE visits.visitor_id = ? ORDER BY visits.created DESC""")
        return {"incoming": incoming, "outgoing": outgoing}

    def decide(self, user, vid, action):
        v = self.db.execute("SELECT * FROM visits WHERE id = ?", (vid,)).fetchone()
        if v is None:
            raise ApiError(404, "没有这个申请")
        now = time.time()
        if action in ("approve", "deny", "revoke"):
            if v["owner_id"] != user["id"]:
                raise ApiError(403, "只有主人能决定")
            status = "approved" if action == "approve" else "denied"
            self.db.execute("UPDATE visits SET status = ?, decided = ? WHERE id = ?", (status, now, vid))
        elif action == "cancel":
            if v["visitor_id"] != user["id"]:
                raise ApiError(403, "这不是你的申请")
            self.db.execute("DELETE FROM visits WHERE id = ?", (vid,))
            status = "cancelled"
        else:
            raise ApiError(400, "action 只能是 approve / deny / revoke / cancel")
        self.db.commit()
        return {"id": vid, "status": status}

    # ---- guestbook ----
    def notes(self, user, owner_name, pid):
        owner = self.find_user(owner_name)
        self.planet_row(owner["id"], pid)
        if not self.may_see(user, owner["id"], pid):
            raise ApiError(403, "主人还没同意你来")
        out = [dict(r) for r in self.db.execute(
            """SELECT notes.id, users.name AS author, notes.text, notes.created FROM notes
               JOIN users ON users.id = notes.author_id WHERE notes.owner_id = ? AND notes.pid = ?
               ORDER BY notes.created DESC LIMIT 100""", (owner["id"], pid))]
        return {"owner": owner["name"], "pid": pid, "notes": out}

    def add_note(self, user, owner_name, pid, text):
        owner = self.find_user(owner_name)
        self.planet_row(owner["id"], pid)
        if not self.may_see(user, owner["id"], pid):
            raise ApiError(403, "主人还没同意你来")
        text = str(text or "").strip()
        if not text:
            raise ApiError(400, "留言是空的")
        text = text[:MAX_NOTE]
        self.db.execute("INSERT INTO notes (owner_id, pid, author_id, text, created) VALUES (?, ?, ?, ?, ?)",
                        (owner["id"], pid, user["id"], text, time.time()))
        self.db.commit()
        return {"ok": True}

    def summary(self, user):
        planets = [dict(r) for r in self.db.execute(
            "SELECT pid, name, seed, created, updated FROM planets WHERE owner_id = ? ORDER BY created", (user["id"],))]
        pending = self.db.execute("SELECT COUNT(*) FROM visits WHERE owner_id = ? AND status = 'pending'",
                                  (user["id"],)).fetchone()[0]
        notes = self.db.execute("SELECT COUNT(*) FROM notes WHERE owner_id = ?", (user["id"],)).fetchone()[0]
        return {"name": user["name"], "planets": planets, "pending": pending, "notes": notes}


LIVE_STALE = 8.0          # seconds without an update before a player leaves the room
LIVE_MAX_STATE = 6000     # characters of one player's state
LIVE_CHAT_KEEP = 60       # chat lines a room remembers
LIVE_CHAT_LEN = 200       # characters in one chat line
LIVE_ACCESS_TTL = 20.0    # how long a "may be here" answer is trusted (a revoked visitor drops out within this)


class Live:
    """Who is on which planet right now. Memory only, behind its own lock (a few requests a second per player)."""

    def __init__(self, store):
        self.store = store
        self.lock = threading.Lock()
        self.rooms = {}        # (owner_id, pid) -> {"owner": name, "members": {uid: {...}}, "chat": [...]}
        self.where = {}        # uid -> (owner_id, pid)
        self.access = {}       # (uid, owner_lower, pid) -> (owner_id, owner_name, expires)
        self.next_chat = int(time.time() * 1000)   # keeps going up across restarts: players still holding the old ids miss nothing

    def room_for(self, user, owner_name, pid):
        """The room key for this planet, if this user may be there (its owner or an approved visitor)."""
        if not isinstance(pid, str) or not pid or len(pid) > 40:
            raise ApiError(400, "没说是哪颗星球")
        key = (user["id"], (owner_name or "").strip().lower(), pid)
        now = time.time()
        hit = self.access.get(key)
        if hit and hit[2] > now:
            return (hit[0], pid), hit[1]
        with self.store.lock:
            owner = self.store.find_user(owner_name)
            ok = owner["id"] == user["id"] or self.store.may_see(user, owner["id"], pid)
        if not ok:
            raise ApiError(403, "主人还没同意你来")
        self.access[key] = (owner["id"], owner["name"], now + LIVE_ACCESS_TTL)
        return (owner["id"], pid), owner["name"]

    def prune(self, now):
        for rk in list(self.rooms):
            room = self.rooms[rk]
            for uid in [u for u, m in room["members"].items() if now - m["t"] > LIVE_STALE]:
                del room["members"][uid]
                if self.where.get(uid) == rk:
                    del self.where[uid]
            if not room["members"] and (not room["chat"] or now - room["chat"][-1]["t"] > 3600):
                del self.rooms[rk]

    def leave_all(self, uid):
        rk = self.where.pop(uid, None)
        if rk and rk in self.rooms:
            self.rooms[rk]["members"].pop(uid, None)

    def update(self, user, owner_name, pid, state, chat_after):
        rk, owner = self.room_for(user, owner_name, pid)
        if not isinstance(state, dict):
            raise ApiError(400, "state 要是一个 JSON 对象")
        if len(json.dumps(state)) > LIVE_MAX_STATE:
            raise ApiError(413, "state 太大了")
        try:
            chat_after = int(chat_after)
        except (TypeError, ValueError):
            chat_after = -1
        now = time.time()
        with self.lock:
            self.prune(now)
            if self.where.get(user["id"]) != rk:
                self.leave_all(user["id"])
            room = self.rooms.setdefault(rk, {"owner": owner, "members": {}, "chat": []})
            room["members"][user["id"]] = {"name": user["name"], "state": state, "t": now}
            self.where[user["id"]] = rk
            players = [{"name": m["name"], "state": m["state"], "age": round(now - m["t"], 2)}
                       for uid, m in room["members"].items() if uid != user["id"]]
            if chat_after < 0:   # just arrived: the last few lines of the last ten minutes
                chat = [c for c in room["chat"] if now - c["t"] < 600][-10:]
            else:
                chat = [c for c in room["chat"] if c["id"] > chat_after]
            last = room["chat"][-1]["id"] if room["chat"] else 0
        return {"room": f"{owner}/{pid}", "players": players, "chat_last": last,
                "edits_at": self.store.edited.get(rk, 0),
                "chat": [{"id": c["id"], "name": c["name"], "text": c["text"]} for c in chat]}

    def say(self, user, owner_name, pid, text):
        rk, owner = self.room_for(user, owner_name, pid)
        text = " ".join((text or "").split())
        if not text:
            raise ApiError(400, "没写话")
        if len(text) > LIVE_CHAT_LEN:
            raise ApiError(400, f"一句话最多 {LIVE_CHAT_LEN} 个字")
        now = time.time()
        with self.lock:
            room = self.rooms.setdefault(rk, {"owner": owner, "members": {}, "chat": []})
            line = {"id": self.next_chat, "name": user["name"], "text": text, "t": now}
            self.next_chat += 1
            room["chat"].append(line)
            del room["chat"][:-LIVE_CHAT_KEEP]
        return {"ok": True, "id": line["id"]}

    def leave(self, user):
        with self.lock:
            self.leave_all(user["id"])
        return {"ok": True}


def make_handler(store, live):
    class Handler(BaseHTTPRequestHandler):
        server_version = "TinyPlanet/1"
        protocol_version = "HTTP/1.1"   # keep the connection open: a player in a live room sends a few requests a second

        def log_message(self, fmt, *args):   # one short line per request, no tokens or bodies
            path = urlparse(self.path).path
            code = str(args[1]) if len(args) > 1 else ""
            if path.startswith("/api/live") and code == "200":
                return   # a few a second per player in a room
            print(f"{self.address_string()} {self.command} {path} -> {code}")

        def reply(self, status, obj):
            data = json.dumps(obj, ensure_ascii=False).encode("utf-8")
            self.send_response(status)
            self.send_header("Content-Type", "application/json; charset=utf-8")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def read_raw(self):
            """Reads the whole request body up front: on a kept-open connection a body left unread (an early
            401) would be taken for the start of the next request."""
            try:
                n = int(self.headers.get("Content-Length") or 0)
            except ValueError:
                n = 0
            if n > MAX_BODY:
                self.close_connection = True
                self.raw = None
                return
            self.raw = self.rfile.read(n) if n > 0 else b""

        def body(self):
            if self.raw is None:
                raise ApiError(413, "太大了")
            if not self.raw:
                return {}
            try:
                obj = json.loads(self.raw.decode("utf-8"))
            except (ValueError, UnicodeDecodeError):
                raise ApiError(400, "不是 JSON")
            if not isinstance(obj, dict):
                raise ApiError(400, "要一个 JSON 对象")
            return obj

        def token(self):
            auth = self.headers.get("Authorization", "")
            return auth[7:].strip() if auth.startswith("Bearer ") else ""

        def route(self, method):
            parts = [unquote(p) for p in urlparse(self.path).path.split("/") if p]
            if not parts or parts[0] != "api":
                raise ApiError(404, "没有这个地址")
            p = parts[1:]
            if method == "POST" and p and p[0] == "live":
                with store.lock:
                    user = store.user_for(self.token())
                b = self.body()
                if p == ["live"]:
                    return live.update(user, b.get("owner"), b.get("pid"), b.get("state"), b.get("chat_after", -1))
                if p == ["live", "chat"]:
                    return live.say(user, b.get("owner"), b.get("pid"), b.get("text"))
                if p == ["live", "leave"]:
                    return live.leave(user)
                raise ApiError(404, "没有这个地址")
            with store.lock:
                if method == "GET" and p == ["health"]:
                    return {"ok": True, "server": "TinyPlanet"}
                if method == "POST" and p in (["register"], ["login"]):
                    b = self.body()
                    return store.sign_in(b.get("name"), b.get("password"), create=p == ["register"] or bool(b.get("create")))
                user = store.user_for(self.token())
                if method == "POST" and p == ["logout"]:
                    store.sign_out(self.token())
                    return {"ok": True}
                if method == "GET" and p == ["me"]:
                    return store.summary(user)
                if len(p) == 2 and p[0] == "planets":
                    if method == "PUT":
                        return store.put_planet(user, p[1], self.body())
                    if method == "DELETE":
                        return store.delete_planet(user, p[1])
                if method == "GET" and len(p) == 3 and p[0] == "users" and p[2] == "planets":
                    return store.planets_of(user, p[1])
                if len(p) == 4 and p[0] == "users" and p[2] == "planets":
                    if method == "GET":
                        return store.content(user, p[1], p[3])
                if len(p) == 5 and p[0] == "users" and p[2] == "planets" and p[4] == "notes":
                    if method == "GET":
                        return store.notes(user, p[1], p[3])
                    if method == "POST":
                        return store.add_note(user, p[1], p[3], self.body().get("text"))
                if p == ["visits"]:
                    if method == "GET":
                        return store.visits(user)
                    if method == "POST":
                        b = self.body()
                        return store.request_visit(user, b.get("owner"), b.get("pid"), b.get("message"))
                if method == "POST" and len(p) == 2 and p[0] == "visits":
                    try:
                        vid = int(p[1])
                    except ValueError:
                        raise ApiError(404, "没有这个申请")
                    return store.decide(user, vid, self.body().get("action"))
            raise ApiError(404, "没有这个地址")

        def handle_any(self, method):
            self.read_raw()
            try:
                self.reply(200, self.route(method))
            except ApiError as e:
                self.reply(e.status, {"error": e.message})
            except Exception as e:   # keep serving; say what broke on the console
                print("error:", repr(e))
                self.reply(500, {"error": "服务器出错了"})

        def do_GET(self):
            self.handle_any("GET")

        def do_POST(self):
            self.handle_any("POST")

        def do_PUT(self):
            self.handle_any("PUT")

        def do_DELETE(self):
            self.handle_any("DELETE")

    return Handler


def lan_addresses():
    """Addresses a phone on the same Wi-Fi can use. A VPN or proxy (fake-IP ranges like 198.18.x) can own the
    default route, so every interface is listed and only home-network ranges are kept."""
    found = set()
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("192.0.2.1", 9))   # no packet is sent; this only picks the outgoing interface
        found.add(s.getsockname()[0])
        s.close()
    except OSError:
        pass
    try:
        text = subprocess.run(["ifconfig"], capture_output=True, text=True, timeout=3).stdout
        found.update(re.findall(r"inet (\d+\.\d+\.\d+\.\d+)", text))
    except (OSError, subprocess.SubprocessError):
        pass
    home = [a for a in found if ipaddress.ip_address(a).is_private
            and not ipaddress.ip_address(a).is_loopback
            and ipaddress.ip_address(a) not in ipaddress.ip_network("198.18.0.0/15")
            and not a.startswith("169.254.")]
    return sorted(home)


def main():
    ap = argparse.ArgumentParser(description="TinyPlanet game server")
    ap.add_argument("--host", default="0.0.0.0", help="0.0.0.0 = this computer and the local network (default); 127.0.0.1 = this computer only")
    ap.add_argument("--port", type=int, default=8790)
    ap.add_argument("--data", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "data"))
    a = ap.parse_args()
    os.makedirs(a.data, exist_ok=True)
    store = Store(os.path.join(a.data, "tinyplanet.db"))
    httpd = ThreadingHTTPServer((a.host, a.port), make_handler(store, Live(store)))
    httpd.daemon_threads = True
    print(f"TinyPlanet server on {a.host}:{a.port}, data in {a.data}")
    if a.host in ("0.0.0.0", ""):
        for ip in lan_addresses():
            print(f"  phones on the same Wi-Fi: http://{ip}:{a.port}")
    print(f"  this computer: http://127.0.0.1:{a.port}")
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
