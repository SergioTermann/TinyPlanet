# TinyPlanet API 指令表

这份文档由游戏自动生成（`GET /api/docs`）。参数后面带 `?` 的是可选的。
`target` 可以填物件的 id（如 `prop12`、`tv1`）、名字或名字的一部分（如 `沙发`，重名时取离人物最近的）、`focus`（准星对着的）、`held`（手里的）、`nearest`（最近的）。
名字找不到时也认类别（`饮品`、`文具`）和常用说法（`喝的`、`杯子`、`cup`、`book`）；想限定房间就写 `杯子@kitchen`、`客厅的遥控器` 或加 `room=bedroom`（房间列表见 `rooms`）。找不到时错误信息会给出相近的名字。

每个回答都带 `ms`（指令用了几毫秒）。任何指令都可以加 `fields=a,b` 只要结果里的这几项；HTTP 请求加 `?compact=1`（或请求头 `X-Compact: 1`）返回不带缩进的 JSON。

## 查询

| 指令 | 参数 | 说明 |
|---|---|---|
| `commands` | — | 列出所有指令、参数和说明 |
| `state` | — | 人物当前状态：位置、姿态、手里和背包里的东西、准星对着什么、正在做的动作、时间 |
| `objects` | `name? kind? category? room? q? near? carryable? usable? switchable? on? sort? offset? limit? detail? brief? fields?` | 列出能交互的东西（可以叠加筛选）。name=名字里包含的字；kind=prop/mover/switch/tv/lamp/faucet/seat/board；category=类别（饮品、文具…，见 categories）；room=房间（kitchen / 卧室 / here…，见 rooms）；q=按叫法模糊找（同 search）；near=只看多少米以内；carryable / usable / switchable=true 只看能拿的 / 能用的 / 能开关的；on=true/false 只看开着 / 关着的；sort=distance（默认）/ name / mass / room；offset+limit 分页（默认 limit 300），返回 total 和 has_more；detail=true 带位置和详细属性；brief=true 只给 id、名字、类别、房间、距离；fields=id,name,on 只要这些字段 |
| `object` | `target` | 一件东西的详细信息（位置、重量、尺寸、状态、能做什么）。target 可以是 id、名字、focus（准星对着的）、held（手里的）、nearest |
| `search` | `q limit? room? category? kind? fields?` | 按叫法找东西，结果按匹配程度和距离排序：名字、名字的一部分、类别（饮品、文具…）、常用说法（喝的、吃的、杯子、cup、book…）、描述和材质都算。每条带 score 和 matched（命中的是哪一项）。q 可以带房间：杯子@kitchen、客厅的遥控器 |
| `rooms` | `name?` | 别墅里的房间和户外区域：每个有多少东西、有哪些类别和物品、灯开没开，以及我现在在哪。name=房间（kitchen / 厨房 / here…）只看那一间，带上里面每件东西的 id |
| `catalog` | `category? room? q?` | 物品图鉴：同名的东西合成一条，给出数量、所有 id、在哪些房间、重量、尺寸、材质、说明、能做什么（use / 开合 / 开关 / 能不能拿、易碎）。category=只看某一类；room=只看某个房间；q=按叫法筛 |
| `categories` | — | 所有物品类别：每类有几件、举几个例子（可以拿去给 objects / search / catalog 的 category 参数） |
| `visit` | `room` | 瞬间移动到某个房间（kitchen / 厨房 / bedroom / 书房 / garage / terrace …，见 rooms），站在房间里能看到东西的地方 |
| `wait` | `until? seconds? timeout?` | 等一件事做完再回答（只有 HTTP 会真的等；控制台和 batch 里只报告现在的情况）。until=walk（walk_to 走完）/ move（move、walk_to、drive 都停了）/ landed（落地了）/ activity（日常动作做完）/ idle（以上全部）；seconds=至少等几秒；timeout=最多等几秒（默认 30，最大 120）。返回 done、waited_s 和那时的状态 |
| `history` | `limit? errors?` | 最近调用过的指令（最多保留 200 条，新的在后）：指令、参数、成没成功、出错原因、用了几毫秒。errors=true 只看失败的 |
| `memory_set` | `target key value` | 保存或覆盖一条物件记忆，value 支持 JSON，重启后保留 |
| `memory_get` | `target key` | 读取物件记忆，返回 found 和命中时的 value |
| `memory_list` | `target` | 返回此物件的全部记忆 memory |
| `memory_delete` | `target key` | 删除一条记忆，返回 deleted |
| `invoke` | `target method` | 调用物件 methods 中的动作，额外参数沿用原指令，如 method=tv_channel channel=2 |
| `skills` | — | 技能栏两页（动作 / 生活）上的每一项：现在能不能用，不能用的原因 |

## 移动

| 指令 | 参数 | 说明 |
|---|---|---|
| `move` | `forward? right? up? duration? sprint?` | 像按住 WASD 一样移动一段时间（相对镜头方向）。forward/right 取 -1..1；up 是飞行时的升降；duration 秒（默认 1，最长 600）；sprint=true 冲刺。开车时请用 drive |
| `stop` | — | 停下 API 发起的移动（move、walk_to、drive） |
| `walk_to` | `target? lat? lon? position? run? radius? timeout?` | 朝一个目标直线走过去（不会绕墙）。target=物件 id/名字、car、boat、home、dock、传送塔；或给 lat/lon，或 position=[x,y,z]。run=true 跑；radius 到多近算到（米，默认 1.2）；timeout 秒（默认 30）。进度看 state.walk.status：walking / arrived / blocked / timeout |
| `teleport` | `target? lat? lon? alt? position? at? reverse? fade? force?` | 瞬间移动。target=home / dock / car / boat / plane / bike / balloon / sub / rocket（所在星球的火箭站）/ 星球名（赤砂星、冰霜星、翠菇星、熔岩星、珊瑚星、樱花星、糖果星、银月星，或 red / ice / mushroom / lava / coral / blossom / candy / moon：直接到那颗星球的火箭站；satellite = 赤砂星）/ 传送塔的 id 或名字 / 任何物件的 id 或名字（会站到它旁边并面向它）；waterway、waterway2…（第几条水道，从长到短）连船一起带过去、人坐在船上，at=0–1，reverse=true 船头朝另一头；或 lat/lon（alt 给了就悬停在那个海拔，米）；或 position=[x,y,z]（脚的位置，厘米）。传送塔加 fade=true 走游戏里的黑屏过渡；没点亮的塔要 force=true |
| `turn` | `yaw? pitch?` | 转动视线：yaw 向右为正、pitch 向上为正（度，相对当前方向）。人物也会跟着转身 |
| `look_at` | `target? lat? lon? position?` | 把视线（和准星）对准一个目标：物件、car、boat、传送塔，或 lat/lon、position |
| `jump` | `hold?` | 跳一下；hold=秒 = 按住空格这么久：喷气背包一直往上飞，松开后展翼滑翔下来（水里先跃出水面；坐着时 = 站起来） |
| `dash` | — | 朝移动方向（站着就朝视线方向）冲刺约 5 米 |
| `sprint` | `on?` | 开 / 关奔跑（不给 on 就切换） |
| `fly` | `on?` | 开 / 关喷气背包飞行（不给 on 就切换）。飞行中用 move 的 up 升降 |
| `first_person` | `on?` | 切换第一人称 / 第三人称（不给 on 就切换） |
| `zoom` | `distance` | 第三人称镜头离人物多远（米，2.5 – 80） |

## 物件

| 指令 | 参数 | 说明 |
|---|---|---|
| `pickup` | `target?` | 拿起一件东西。不给 target = 准星对着的或身边最近的；给了就拿那一件（多远都会到手上；在背包里就取出来）。手里已有东西会先收进背包 |
| `put_down` | — | 把手里的东西轻轻放在面前的地上 / 桌上 |
| `place` | `target? on? lat? lon? position?` | 把一件东西摆到指定位置。target 不给 = 手里的；on=另一件可交互物件的 id/名字（放到它上面，比如 on=木箱、on=沙发；桌子、柜子这些固定家具不是物件，用 position 或 lat/lon）；或 lat/lon、position=[x,y,z] |
| `throw` | `at?` | 把手里的东西扔出去（空手时从背包拿一件扔）。at=先把视线对准这个目标再扔 |
| `stash` | `target?` | 把东西收进背包。不给 target = 手里的；给了就先拿起那一件再收 |
| `take_out` | `item?` | 从背包里拿一件到手上。item=背包里的序号（1 起）、id 或名字；不给 = 最后放进去的那件 |
| `backpack` | — | 背包里有什么、重量和容积 |
| `use` | `target?` | 使用一件东西，等于按 E。不给 target = 手里的 / 准星对着的 / 身边的车、船、飞机（和游戏里一样）。给了 target 就直接用那一件，不用走过去：坐椅子、吃、喝、读书、按遥控器、开关门、按开关、开电器、在板子上写字、上车（car / boat / plane / bike / balloon / sub） |
| `respawn` | `target` | 把一件东西放回它最初的位置（吃掉的、摔碎的、丢远了的都能恢复原位） |
| `upright` | `target` | 把倒了的椅子 / 凳子扶起来 |
| `inspect` | `target? yaw? pitch? roll? distance? zoom?` | 观察一件东西（游戏里按 X）：小东西举到眼前并切到第一人称，大件（箱子、椅子）原地用第一人称看。target 不给 = 手里的 / 准星对着的 / 身边最近的。已经在观察时再调用可以转着看：yaw（向右转，度）、pitch（向后仰）、roll；distance = 眼睛到它的距离（cm，举在手里时），zoom = 0..1 拉近（原地看大件时） |
| `inspect_stop` | — | 结束观察，回到之前的视角（举在眼前的东西留在手里） |

## 家里的设施

| 指令 | 参数 | 说明 |
|---|---|---|
| `open` | `target` | 打开门 / 冰箱门 / 抽屉 / 车库门；也能打开小物件（游戏里按 Z）：掀木箱盖、拆纸箱、开工具箱、揭锅盖、翻开书、拉开汽水拉环、拧开牛奶和橙汁的盖子、切开苹果和橙子、打开遥控器电池盖。target 可以用 held（手里的） |
| `close` | `target` | 关上门 / 冰箱门 / 抽屉 / 车库门，或把打开的小物件合上 |
| `turn_on` | `target` | 打开电视 / 台灯 / 水龙头 / 墙上开关；或者直接开某个区域的灯：kitchen、living、upstairs、garage、lights（全部） |
| `turn_off` | `target` | 关掉电器、开关或某个区域的灯（同 turn_on） |
| `toggle` | `target` | 切换电器、开关、灯区域或门的开关状态；带盖子的小物件（箱子、书、瓶罐……）是打开 / 合上 |
| `lights` | — | 别墅四个灯光区域现在是开还是关 |
| `tv_channel` | `channel? target?` | 电视换台。channel=0/1/2 直接换到那个台，不给就换下一个；target 不给 = 最近的电视。电视没开会先打开 |
| `sit` | `target?` | 坐下或躺下：沙发、床、躺椅、椅子、凳子。不给 target = 最近的空座位 |
| `stand` | — | 从座位 / 床上起来 |

## 写字板

| 指令 | 参数 | 说明 |
|---|---|---|
| `write` | `target?` | 走到白板 / 笔记本 / 小黑板 / 便签前进入手写模式（之后用鼠标写）；打字板（公告栏、留言板、告示牌）会打开输入框，用键盘打字。不给 target = 最近的 |
| `write_stop` | — | 退出手写模式（内容自动保存） |
| `board_draw` | `target points ink? width? erase?` | 直接在板子上画线，不用进入手写模式。points=一笔的点 [[u,v],[u,v],...] 或多笔 [[[u,v],...],[...]]，坐标 0..1（u 向右、v 向下）；也可以写成字符串 "0.1,0.2;0.5,0.5\|0.2,0.8;0.6,0.8"（; 分点，\| 分笔）。ink=第几种颜色（从 0 起）；width=笔粗倍数（0.35–5）；erase=true 用板擦 |
| `board_text` | `target text x? y? size? ink?` | 在板子上写一行或几行印刷体文字（\n 换行，支持中文）。x、y=左上角位置 0..1（默认 0.06, 0.08）；size=字高（厘米，默认板子高度的 1/10）；ink=第几种颜色 |
| `board_clear` | `target` | 把板子擦干净 |
| `board_type` | `target? text? append? clear?` | 打字板（院子公告栏、车库留言板、海边告示牌、露台留言板、备忘屏 1–3）：给 text 就把板上的字换成它（\n 换行，支持中文，最多 4000 字）；append=true 接在后面另起一行；clear=true 擦掉；都不给就读出板上的字。字会自动换行，太多时自动缩小。不给 target = 最近的打字板 |

## 车、船和飞机（还有自行车、热气球、潜艇）

| 指令 | 参数 | 说明 |
|---|---|---|
| `enter` | `vehicle?` | 上车、上船、上飞机、骑车、坐热气球、进潜艇：vehicle=car / boat / plane / bike / balloon / sub（不给 = 离得近的那个）。不用先走过去 |
| `exit` | — | 下车 / 下船 / 下飞机 / 出舱（在天上下去会掉下去，喷气背包和滑翔翼照样能用；潜艇在水下出舱会浮上水面） |
| `drive` | `throttle? steer? lift? duration? handbrake? boost?` | 开车 / 开船 / 开飞机 / 骑车 / 开热气球 / 开潜艇：像按住按键一段时间。throttle -1..1（负 = 刹车 / 倒车；飞机在天上 = 减速；热气球 = 往前 / 往后飘）；steer -1..1（右为正）；lift -1..1（空格 / Ctrl）：飞机 正 = 拉升（地面上 54 km/h 以上才离地）负 = 俯冲，热气球 正 = 点火上升 负 = 放气下降（0 = 保持高度），潜艇 正 = 上浮 负 = 下潜；duration 秒（默认 1）；handbrake=true 手刹 / 刹车；boost=true 加速 / 加力。时间到自动松开。飞机在天上松开油门会保持速度和高度。返回 speed_kmh，飞机和热气球还有 altitude_m、airborne，潜艇还有 depth_m |
| `park` | `vehicle? lat? lon?` | 把载具放回原来停的地方，停稳（开丢了、卡住了的时候用）：车回车道、船和潜艇回码头、飞机回草地、自行车回小路边、热气球回草坪。vehicle=car / boat / plane / bike / balloon / sub / all（默认 all）；人在上面会一起回去。船和潜艇还可以给 lat/lon：放到那里的海面上（水要够深，不够会告诉你那里多深） |
| `rocket` | `action? to?` | 可回收火箭（九颗星球之间）：action=status（默认：火箭停在哪、在做什么、飞到百分之几，以及 planets 列表）/ ride（人在火箭站时登船，飞去 to 那颗星球：名字、red / ice / mushroom / lava / coral / blossom / candy / moon / home 或序号；20–40 秒，用 state 的 mode=rocket 看是否还在路上）/ call（把火箭叫到你所在星球的火箭站） |

## 日常动作

| 指令 | 参数 | 说明 |
|---|---|---|
| `daily` | `name on? contact?` | 生活技能：name=phone（打电话）/ photo（相机）/ coffee（喝咖啡）/ laptop（用电脑）/ sweep（扫地）/ note（贴 / 撕便签）/ watch（看手表）/ stretch（伸懒腰）。on=true 开始、false 结束，不给就切换。phone 可以加 contact=联系人序号或名字 |
| `stop_activity` | — | 结束正在做的日常动作（挂电话、合上电脑、放下扫帚……） |
| `photo` | `fov?` | 按一下快门：把当前画面（不带界面）存成 Saved/Photos 下的 PNG，返回文件路径。想用相机取景先 daily photo；fov=视角（15–100，仅相机模式下有效） |
| `screenshot` | `hud?` | 截一张当前画面存到 Saved/Api，返回文件路径（下一帧写入）。hud=false 不带界面 |
| `say` | `text` | 在屏幕中间显示一句话（几秒后消失） |
| `key` | `key hold?` | 模拟按一下键盘 / 鼠标键，和真的按键走同一条路：key=X（观察）、Z（打开 / 合上）、V、E、R、G、1–8、Tab、M、Esc、Space、Shift、LMB（左键）、RMB（右键）……；hold = 按住多少秒（默认 0.1） |
| `tap` | `x y hold?` | 模拟手指点一下触屏（触屏界面下才有用，Mac 上用 -touchui 启动）：x、y 是画面像素坐标（左上角为 0），hold = 按住多少秒（默认 0.1） |
| `swipe` | `x y x2 y2 time?` | 模拟一根手指在触屏上拖动（触屏界面下才有用）：从 x,y 按下，time 秒（默认 0.4）里匀速移到 x2,y2 再抬起；用来推摇杆、转视角、在调整键位里拖按钮和滑块 |
| `touch_layout` | `open? save? cancel? reset? fixed_stick?` | 调整键位（触屏界面下才有用，等于 菜单 → 调整键位）：open=true 打开编辑界面；save=true 保存、cancel=true 放弃改动并关上；reset=true 全部恢复默认（编辑时要再保存，不在编辑时直接存）；fixed_stick=true/false 固定或浮动摇杆。返回是否在编辑、选中了哪个、摇杆模式，每个触屏按钮现在的位置（像素）、半径、透明度，和存下来的每个控件（离哪两条边多远、大小、透明度） |
| `click` | `x y` | 模拟鼠标在画面上点一下（走 Slate，和真点一样：会点到文字框、按钮或者 3D 画面）：x、y 是画面像素坐标，不给就是画面中心；button = left（默认）/ right |
| `cvar` | `name value?` | 读或改游戏自己的调试变量（只认 tp. 开头的，比如 tp.MoonLight 月光亮度、tp.MoonGlow 月亮亮度、tp.MobileSkyNight）：不给 value 就是读 |
| `mouse` | `dx? dy?` | 模拟移动鼠标：dx 向右、dy 向上（10 左右是一小段）。平时是转视角；观察举在眼前的小物件时是转动它 |
| `wheel` | `steps` | 模拟滚轮：正数向前滚（拉近），负数向后。观察物件时调远近，拿着东西时调伸手的距离，平时是镜头缩放 |

## 传送塔和时间

| 指令 | 参数 | 说明 |
|---|---|---|
| `waypoints` | — | 所有传送塔：id、名字、类型、点亮没有、位置和距离 |
| `boat_route` | `lat? lon? position?` | 船能走的水路：从船现在的位置到 lat/lon 或 position（不给 = 船能开到的最远的水面），每隔约 6 米一个点；reachable=false 表示开不过去；路线尽量走留得下整条船的宽水面，aground_checks / aground_spots 是沿路船头和两舷探测点会碰底的地方 |
| `waterway_check` | `max? clear?` | 沿每条水道的中心线（每 2 米）用船的探测点量水深，列出会搁浅的地方；再统计各种深度的水面有多少（water_depth_points），以及四周留得下 1 m / clear（默认 280 cm）的水域分成几片（bodies_clear_*） |
| `waterways` | `points?` | 水道：把所有海和湖连起来的人工河道，每条多长、两头和中间在哪（teleport target=waterway2 at=0.5 连船带过去）；points=true 再给出每条的中心线（每 2 米一个点） |
| `waypoint_unlock` | `target` | 点亮传送塔：target=塔的 id / 名字，或 all（全部）。会存档 |
| `map` | `open? select?` | 打开 / 关闭星图（不给 open 就切换）。select=传送塔的 id 或名字：打开星图并把星球转到那座塔 |
| `time` | — | 现在的时间：天空跟随哪座城市、当地时间、太阳高度、夜晚程度 |
| `style` | `name? ink? ink_width? bands? step? ambient? saturation? exposure?` | 画风：name=toon（卡通：色块明暗 + 描边）或 real（写实），不给就切换，会存档。微调卡通画风（不存档）：ink 描边浓淡 0–1、ink_width 描边粗细、bands 色块强度 0–1、step 每级明暗差几档、ambient 阴影有多亮（天光强度）、saturation 色彩浓度、exposure 整体亮度（档） |
| `sound` | `volume? mute? recent?` | 声音：volume=总音量 0–1，mute=true/false 静音，都会存档；不给参数就只看状态。返回最近播放的音效（recent 条，默认 12）和正在响的循环声（风、海浪、引擎……） |
| `clock` | `city` | 让天空跟随某座城市的真实时间：city=城市英文名或中文名（见 cities），local = 这台电脑的时间。会存档 |
| `god` | `say? offline? open?` | 许愿（等于在 Y / 许愿框里说话）：say=要说的话，offline=true 不用大模型、只用关键词理解；open=true/false 打开或收起对话框。大模型（Claude、硅基流动或其他 AI）的回答是异步的，查地点的中间步骤（"找了找…""看了看…那边"）也会一句句出现，用 `god_state` 看结果。API key 只能在游戏的对话框里输入（say 以 `sk-` 开头会被拒绝） |
| `planets` | `action? name? id? open? tab?` | 我的星球（等于 I / 菜单 → 星球 的「我的星球」）：action=list（默认）列出这个人的所有星球和现在在哪颗；new name=… 新建一颗；go id=… 去那颗（重建关卡）；rename name=… 给现在这颗改名；open=true/false 打开或关上星球面板；tab=0 我的星球 1 拜访别人 2 申请 3 留言簿 4 这里的人 |
| `online` | `action? server? password? name? owner? pid? message? id? decision? text?` | 联机（等于 星球 面板）：action=status（默认）看联机状态、申请和上一个异步结果；signin server=… password=… 联机（没有这个名字就建账号）；signout；find name=… 找人和他的星球；request owner=… pid=… message=… 申请拜访；decide id=… decision=approve/deny/revoke/cancel；visit owner=… pid=… 下载并去拜访；home 结束拜访回家；note text=… 在正在拜访的星球留言；notes 读现在这颗星球的留言簿；refresh；upload 把所有星球传上去。网络请求是异步的：过一会儿用 action=status 看 last（上一个结果） |
| `live` | `action? text? name?` | 一起玩（同一颗星球上此刻的人）：action=status（默认）房间、联机状态、在线的人（名字、在干什么、开的车、离你多远、多久前更新、位置、正在说的话）、最近 12 句聊天、following（在跟着谁）、emote（正在做的动作）、others_ms_per_frame（别人的身体每帧花的游戏线程时间）；say text=… 说话（`/挥手` 这样的命令也行）；chat 打开 / 关上聊天条；emote name=挥手/wave、鼓掌/clap、比心/heart、鞠躬/bow、跳舞/dance；goto name=… 传送到 TA 身边；follow name=… 跟着 TA 走；stop 不跟了 |
| `settings` | `open? provider? preset? url? model? test?` | 用户设置（等于按 O / 菜单 → 用户设置）：open=true/false 打开或关上面板；provider=`siliconflow` / `claude` / `custom`（其他 AI：任何 OpenAI 兼容的 chat/completions 服务）/ `offline` 选许愿用的大模型；preset=`DeepSeek` / `通义千问` / `Kimi` / `智谱` / `豆包` / `OpenAI` / `Gemini` / `OpenRouter` / `Ollama`（名字开头即可）填好那一家的地址并切到 custom；url=其他 AI 的地址（https；本机和局域网可以 http，只写到 `/v1` 会自动补上 `/chat/completions`）；model=模型名（空字符串 = 默认）；test=true 测试连接（异步，再调一次 `settings` 看 `status`）。返回 provider、provider_label、url（custom 时）、model、default_model、has_key、key（只有"已存：sk-…末 4 位"这样的提示）、testing、status。钥匙只能在游戏里自己粘贴，带 key 参数会被拒绝 |
| `god_state` | `lines?` | 和世界对话的状态：最近几句对话（lines 条，默认 8）、是否在等大模型、有没有钥匙（只说有没有）、provider（`Claude` / `硅基流动` / 其他 AI 的名字 / `offline`）、模型、起过名字的地方 places（name、lat、lon）、存下来的每条改动（批次、类型、位置、范围、数量、当时说的话）和路灯数 |
| `user` | — | 谁在玩：logged_in、名字、这个名字的星球 seed、这一局实际造的星球（planet_seed）、这台设备上的账号数、登录界面开着没有 |
| `login` | `name password?` | 登录（等于在登录界面输入）：新名字新建账号和星球，password 可不填（给没设密码的账号填 = 设上密码）。成功后关卡为这个人重建，等 `user` 里 logged_in=true 再继续 |
| `logout` | — | 退出登录、回到登录界面（等于 U / 菜单 → 换人），关卡会重建 |
| `intro` | `play? at?` | 进游戏的开场（镜头从太空俯冲到你身后）：play=true 再播一遍；at=0..1 停在那一刻看（负数恢复播放）；返回 playing 和进度 t |
| `loading_preview` | `show? stage? progress?` | 把加载画面盖在正在运行的游戏上看看（真正加载时游戏线程卡着，API 截不到它）：show=true/false，stage=步骤文字，progress=0..1 |
| `planet_survey` | `from count? seeds?` | 开发用：按一串 seed 依次重建星球，报告每颗的陆地比例、陡坡比例、码头（规划水道时有没有、最后有没有）、孤立水域数；关卡里别的东西不跟着动，测完请 `logout` / 重启 |
| `cities` | — | 世界时钟里的所有城市 |
| `fast_forward` | `on` | 开 / 关时间快进预览（等于按住 T）：一天在十几秒里过完；关掉后回到真实时间 |
