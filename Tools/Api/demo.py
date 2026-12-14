#!/usr/bin/env python3
"""TinyPlanet API 演示：用脚本带主角在家里转一圈。

先把游戏跑起来（编辑器里点 Play，或者 -game 启动），再运行：

    python3 Tools/Api/demo.py

脚本结束时会把动过的东西放回原处（电视关掉、白板擦掉、车放回车道）。
"""

import time

from tinyplanet import ApiError, TinyPlanet


def main():
    tp = TinyPlanet()
    state = tp.state()
    print("连上了。主角现在：%s，时间 %s（%s）" % (state["mode"], state["time"]["local_time"], state["time"]["place"]))

    def step(text):
        print("· " + text)
        tp.say(text)

    # ---- 回家，看看家里有什么
    step("回到家门口")
    tp.teleport("home")
    nearby = tp.objects(near=15, limit=8)["objects"]
    print("  身边 15 米内：" + "、".join("%s(%s)" % (o["name"], o["id"]) for o in nearby))
    time.sleep(1.5)

    # ---- 走几步，捡个球
    step("往前走两秒")
    tp.move(forward=1, duration=2)
    tp.wait_idle()

    step("把足球拿过来，再丢出去")
    tp.pickup("足球")
    time.sleep(1.0)
    tp.throw()
    time.sleep(1.5)
    tp.respawn("足球")

    # ---- 客厅：开灯，坐沙发，看电视
    step("去客厅，开灯，坐到沙发上看电视")
    tp.turn_on("living")
    tp.teleport("沙发")
    tp.sit("沙发")
    tp.turn_on("电视")
    tp.look_at("电视")
    for _ in range(2):
        time.sleep(2.0)
        channel = tp.tv_channel()["object"]["channel"]
        print("  换到第 %d 台" % channel)
    time.sleep(2.0)
    tp.turn_off("电视")
    tp.stand()

    # ---- 书房：在白板上留言
    step("到白板前写几个字")
    tp.teleport("白板")
    tp.board_clear("白板")
    tp.board_text("白板", "Hello from the API\n" + time.strftime("%H:%M"), size=12, ink=2)
    tp.board_draw("白板", [[0.08, 0.55], [0.92, 0.55]], ink=1, width=2)
    time.sleep(3.0)
    tp.board_clear("白板")

    # ---- 开车兜一圈
    step("开车出去兜一圈")
    tp.enter("car")
    tp.first_person(False)
    tp.drive(throttle=0.6, duration=1.5)       # 星球很小，直着开几秒就到海边了
    tp.wait_idle()
    tp.drive(throttle=0.6, steer=0.8, duration=4)
    time.sleep(2.0)
    print("  转弯中，车速 %.0f km/h" % tp.state()["vehicle"]["speed_kmh"])
    tp.wait_idle()
    tp.drive(handbrake=True, duration=1.5)
    tp.wait_idle()
    step("把车放回车道，下车")
    tp.park("car")
    tp.exit()

    # ---- 收尾
    step("伸个懒腰，今天就到这儿")
    try:
        tp.daily("stretch", on=True)
    except ApiError as e:
        print("  （%s）" % e)
    time.sleep(2.5)
    tp.teleport("home")
    print("演示结束。")


if __name__ == "__main__":
    try:
        main()
    except ApiError as e:
        raise SystemExit("出错了：%s" % e)
