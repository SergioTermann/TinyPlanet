#!/usr/bin/env python3
"""日常用品和查询 API 的演示：按叫法找东西、看房间、开关小电器、夜里打手电。

先把游戏跑起来（编辑器里点 Play，或者 -game 启动），再运行：

    python3 Tools/Api/demo_everyday.py              # 截图存到 Saved/Demo/
    python3 Tools/Api/demo_everyday.py --out 某个目录

脚本结束时会把动过的东西恢复：小电器关掉、灯打开、天空回到原来跟随的城市、拿起的东西放回原位。
"""

import os
import shutil
import sys
import time

from tinyplanet import ApiError, TinyPlanet

HERE = os.path.dirname(os.path.abspath(__file__))


def main(argv):
    out = os.path.join(HERE, "..", "..", "Saved", "Demo")
    if "--out" in argv:
        out = argv[argv.index("--out") + 1]
    out = os.path.abspath(out)
    os.makedirs(out, exist_ok=True)

    tp = TinyPlanet()
    shots = []

    def shot(name, hud=False, settle=1.0):
        time.sleep(settle)
        f = tp.screenshot(hud=hud)["file"]
        for _ in range(40):                      # 截图在下一帧写出
            if os.path.exists(f) and os.path.getsize(f) > 0:
                break
            time.sleep(0.1)
        time.sleep(0.3)
        dst = os.path.join(out, name + ".png")
        shutil.copy(f, dst)
        os.remove(f)
        shots.append(dst)
        print("  截图 → %s" % dst)

    def title(text):
        print("\n== " + text)

    start = tp.time()["time"]
    print("连上了。天空跟随：%s，当地 %s" % (start["place"], start["local_time"]))
    tp.first_person(on=False)
    tp.style("toon")

    # ------------------------------------------------------------------ 1. 按叫法找东西
    title("按叫法找东西（search）")
    for q in ["喝的", "cup", "book", "杯子@bedroom", "客厅的遥控器", "工具"]:
        hits = tp.search(q, limit=5, fields="id,name,room_name,score,matched")
        print("  %-10s → %s" % (q, "、".join("%s[%s·%s·%s]" % (h["name"], h["room_name"], h["matched"], h["score"]) for h in hits)))
    miss = tp.call_raw("use", target="冰淇淋")
    print("  use 冰淇淋 → %s" % miss["error"])

    title("房间（rooms）")
    r = tp.rooms()
    print("  我在：%s" % r["you_are_in_name"])
    for room in r["rooms"]:
        if room["count"]:
            print("  %-6s %2d 件  %s" % (room["name"], room["count"], " ".join(room["things"])[:70]))

    title("物品图鉴（catalog category=文具）")
    for item in tp.catalog(category="文具")["items"]:
        extra = "，".join(x for x in [
            "%.2f kg" % item["mass_kg"] if "mass_kg" in item else "",
            item.get("material", ""),
            "能开关" if item["switchable"] else "",
            "能打开" if item.get("can_open") else "",
        ] if x)
        print("  %s ×%d（%s）%s" % (item["name"], item["count"], "/".join(item["rooms"]), extra))

    title("筛选（objects room=kitchen category=饮品 carryable=true）")
    o = tp.objects(room="kitchen", category="饮品", carryable=True, brief=True, sort="name")
    print("  共 %d 件：%s" % (o["total"], "、".join(x["name"] for x in o["objects"])))

    # ------------------------------------------------------------------ 2. 白天逛一圈
    title("白天：厨房、餐厅、客厅、卧室、书房")
    for room in ["kitchen", "dining", "living", "bedroom", "study"]:
        v = tp.visit(room)
        print("  visit %s → 站在%s旁边" % (room, v["facing"]))
        tp.zoom(3)
        shot("day_" + room, settle=1.2)

    title("会说话的东西（use）")
    for name in ["手机", "台历", "闹钟"]:
        reply = tp.call_raw("use", target=name)
        print("  use %s → %s" % (name, reply.get("toast") or reply.get("message") or reply.get("error")))
    tp.visit("living")
    tp.look_at("手机")
    tp.use("手机")
    shot("phone_toast", hud=True, settle=0.4)

    # ------------------------------------------------------------------ 3. 夜里
    title("换到一座正是深夜的城市")
    night = None
    cities = tp.cities()["cities"]
    # 当地时间在凌晨 1–3 点的城市（按小时挑，不用一座座切过去）
    for c in sorted(cities, key=lambda c: abs(int(c["local_time"][:2]) - 2)):
        t = tp.clock(c["key"])["time"]
        if t["sun_elevation_deg"] < -15:
            night = t
            break
    if night:
        print("  clock %s → 当地 %s，太阳高度 %.0f°" % (night["city"], night["local_time"], night["sun_elevation_deg"]))
        time.sleep(3.0)                          # 天色淡入
    else:
        print("  现在找不到正是深夜的城市，夜景跳过")

    lamps_on = []
    if night:
        tp.turn_off("lights")
        # 台灯、落地灯、床头灯也关掉，只留下要演示的那一点光
        lamps_on = [o["id"] for o in tp.objects(kind="lamp", on=True, brief=True)["objects"]]
        for lamp in lamps_on:
            tp.turn_off(lamp)
        tp.first_person(on=True)

        def close_up(name, shot_name, verb="turn_on", hud=False):
            tp.teleport(name)                    # 站到它旁边、面向它
            tp.look_at(name)
            reply = tp.call_raw(verb, target=name)
            print("  %s %s → %s" % (verb, name, reply.get("toast") or reply.get("error", "")))
            shot(shot_name, hud=hud, settle=1.5)

        title("关掉全屋的灯：手电筒")
        close_up("手电筒", "night_flashlight_bench")
        tp.pickup("手电筒")
        tp.turn(yaw=150, pitch=-5)               # 转身照向车库门口
        print("  拿在手里，照向车库门口")
        shot("night_flashlight_hand", settle=1.5)
        tp.respawn("手电筒")

        title("香薰蜡烛")
        close_up("香薰蜡烛", "night_candle")

        title("电水壶")
        close_up("电水壶", "night_kettle")

        title("收音机")
        close_up("收音机", "night_radio", hud=True)
        tp.first_person(on=False)

    print("\n开着的东西：%s" % "、".join(x["name"] for x in tp.objects(on=True, brief=True)["objects"]))

    # ------------------------------------------------------------------ 4. 等待
    title("等待（wait）：服务器等到走完才回答")
    tp.visit("beach")
    far = tp.objects(room="beach", brief=True, sort="distance")["objects"][-1]   # 海边露台上离得最远的东西
    t0 = time.time()
    status = tp.walk(far["id"], timeout=15)
    print("  walk %s（%.1f 米外）→ %s，用了 %.1f 秒，只发了 2 个请求" % (far["name"], far["distance_m"], status, time.time() - t0))

    title("最近的调用（history）")
    for h in tp.history(limit=6)["calls"]:
        print("  %s %-10s %s %.2f ms %s" % (h["at"], h["cmd"], "✓" if h["ok"] else "✗", h["ms"], h.get("error", "")))

    # ------------------------------------------------------------------ 收尾
    for name in ["手电筒", "香薰蜡烛", "电水壶", "收音机"]:
        tp.call_raw("turn_off", target=name)
    tp.turn_on("lights")
    for lamp in lamps_on:
        tp.turn_on(lamp)
    tp.clock(start["city"])
    tp.first_person(on=False)
    print("\n恢复完毕。截图 %d 张，在 %s" % (len(shots), out))


if __name__ == "__main__":
    try:
        main(sys.argv)
    except ApiError as e:
        print("出错：%s" % e, file=sys.stderr)
        sys.exit(1)
