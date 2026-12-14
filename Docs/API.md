# TinyPlanet API 指令表

这份文档由游戏自动生成（`GET /api/docs`）。参数后面带 `?` 的是可选的。
`target` 可以填物件的 id（如 `prop12`、`tv1`）、名字或名字的一部分（如 `沙发`，重名时取离人物最近的）、`focus`（准星对着的）、`held`（手里的）、`nearest`（最近的）。

## 查询

| 指令 | 参数 | 说明 |
|---|---|---|
| `commands` | — | 列出所有指令、参数和说明 |
| `state` | — | 人物当前状态：位置、姿态、手里和背包里的东西、准星对着什么、正在做的动作、时间 |
| `objects` | `name? kind? near? limit? detail?` | 列出能交互的东西。name=名字里包含的字；kind=prop/mover/switch/tv/lamp/faucet/seat/board；near=只看多少米以内；limit=最多几条（默认 300，按距离排序）；detail=true 带位置和详细属性 |
| `object` | `target` | 详细信息，返回跨重启稳定的 persistent_id 和可调用的 methods。target 可以是 id、名字、focus、held、nearest |
| `skills` | — | 技能栏两页（动作 / 生活）上的每一项：现在能不能用，不能用的原因 |
| `invoke` | `target method` | 调用物件 methods 中的动作，附加参数沿用原指令 |
| `memory_delete` | `target key` | 删除一条记忆 |
| `memory_list` | `target` | 读取物件的全部记忆 |
| `memory_get` | `target key` | 读取一条记忆，返回 found 和 value |
| `memory_set` | `target key value` | 保存物件 JSON 记忆，重启后保留 |

## 移动

| 指令 | 参数 | 说明 |
|---|---|---|
| `move` | `forward? right? up? duration? sprint?` | 像按住 WASD 一样移动一段时间（相对镜头方向）。forward/right 取 -1..1；up 是飞行时的升降；duration 秒（默认 1，最长 600）；sprint=true 冲刺。开车时请用 drive |
| `stop` | — | 停下 API 发起的移动（move、walk_to、drive） |
| `walk_to` | `target? lat? lon? position? run? radius? timeout?` | 朝一个目标直线走过去（不会绕墙）。target=物件 id/名字、car、boat、home、dock、传送塔；或给 lat/lon，或 position=[x,y,z]。run=true 跑；radius 到多近算到（米，默认 1.2）；timeout 秒（默认 30）。进度看 state.walk.status：walking / arrived / blocked / timeout |
| `teleport` | `target? lat? lon? alt? position? at? car? reverse? fade? force?` | 瞬间移动。target=home / dock / car / boat / 传送塔的 id 或名字 / 任何物件的 id 或名字（会站到它旁边并面向它）；bridge、bridge2…（第几座桥，从长到短）或 road、road2…（第几条路），at=0–1 选站在它的哪一段（默认正中），car=true 连车一起带过去、人坐在车里；waterway、waterway2…（第几条水道，从长到短）连船一起带过去、人坐在船上，at=0–1，reverse=true 船头朝另一头；或 lat/lon（alt 给了就悬停在那个海拔，米）；或 position=[x,y,z]（脚的位置，厘米）。传送塔加 fade=true 走游戏里的黑屏过渡；没点亮的塔要 force=true |
| `turn` | `yaw? pitch?` | 转动视线：yaw 向右为正、pitch 向上为正（度，相对当前方向）。人物也会跟着转身 |
| `look_at` | `target? lat? lon? position?` | 把视线（和准星）对准一个目标：物件、car、boat、传送塔，或 lat/lon、position |
| `jump` | — | 跳一下（空中再调一次 = 喷气背包推一下；坐着时 = 站起来） |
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
| `use` | `target?` | 使用一件东西，等于按 E。不给 target = 手里的 / 准星对着的 / 身边的车船（和游戏里一样）。给了 target 就直接用那一件，不用走过去：坐椅子、吃、喝、读书、按遥控器、开关门、按开关、开电器、在板子上写字、上车（car / boat） |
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
| `write` | `target?` | 走到白板 / 笔记本 / 小黑板 / 便签前进入手写模式（之后用鼠标写）。不给 target = 最近的 |
| `write_stop` | — | 退出手写模式（内容自动保存） |
| `board_draw` | `target points ink? width? erase?` | 直接在板子上画线，不用进入手写模式。points=一笔的点 [[u,v],[u,v],...] 或多笔 [[[u,v],...],[...]]，坐标 0..1（u 向右、v 向下）；也可以写成字符串 "0.1,0.2;0.5,0.5\|0.2,0.8;0.6,0.8"（; 分点，\| 分笔）。ink=第几种颜色（从 0 起）；width=笔粗倍数（0.35–5）；erase=true 用板擦 |
| `board_text` | `target text x? y? size? ink?` | 在板子上写一行或几行印刷体文字（\n 换行，支持中文）。x、y=左上角位置 0..1（默认 0.06, 0.08）；size=字高（厘米，默认板子高度的 1/10）；ink=第几种颜色 |
| `board_clear` | `target` | 把板子擦干净 |

## 车和船

| 指令 | 参数 | 说明 |
|---|---|---|
| `enter` | `vehicle?` | 上车或上船：vehicle=car / boat（不给 = 离得近的那个）。不用先走过去 |
| `exit` | — | 下车 / 下船 |
| `drive` | `throttle? steer? duration? handbrake? boost?` | 开车 / 开船：像按住按键一段时间。throttle -1..1（负 = 刹车 / 倒车）；steer -1..1（右为正）；duration 秒（默认 1）；handbrake=true 手刹；boost=true 加速。时间到自动松开 |
| `park` | `vehicle?` | 把车放回车库前的车道 / 把船放回码头，停稳（开丢了、卡住了的时候用）。vehicle=car / boat / all（默认 all）；人在车上会一起回去 |

## 日常动作

| 指令 | 参数 | 说明 |
|---|---|---|
| `daily` | `name on? contact?` | 生活技能：name=phone（打电话）/ photo（相机）/ coffee（喝咖啡）/ laptop（用电脑）/ sweep（扫地）/ note（贴 / 撕便签）/ watch（看手表）/ stretch（伸懒腰）。on=true 开始、false 结束，不给就切换。phone 可以加 contact=联系人序号或名字 |
| `stop_activity` | — | 结束正在做的日常动作（挂电话、合上电脑、放下扫帚……） |
| `photo` | `fov?` | 按一下快门：把当前画面（不带界面）存成 Saved/Photos 下的 PNG，返回文件路径。想用相机取景先 daily photo；fov=视角（15–100，仅相机模式下有效） |
| `screenshot` | `hud?` | 截一张当前画面存到 Saved/Api，返回文件路径（下一帧写入）。hud=false 不带界面 |
| `say` | `text` | 在屏幕中间显示一句话（几秒后消失） |
| `key` | `key hold?` | 模拟按一下键盘 / 鼠标键，和真的按键走同一条路：key=X（观察）、Z（打开 / 合上）、V、E、R、G、1–8、Tab、M、Esc、Space、Shift、LMB（左键）、RMB（右键）……；hold = 按住多少秒（默认 0.1） |
| `mouse` | `dx? dy?` | 模拟移动鼠标：dx 向右、dy 向上（10 左右是一小段）。平时是转视角；观察举在眼前的小物件时是转动它 |
| `wheel` | `steps` | 模拟滚轮：正数向前滚（拉近），负数向后。观察物件时调远近，拿着东西时调伸手的距离，平时是镜头缩放 |

## 传送塔和时间

| 指令 | 参数 | 说明 |
|---|---|---|
| `waypoints` | — | 所有传送塔：id、名字、类型、点亮没有、位置和距离 |
| `roads` | — | 路和桥：每条路从哪到哪、多长；每座桥多长、桥面多高、在哪（teleport target=bridge / road2 … 可以直接站上去） |
| `waterways` | `points?` | 水道：把所有海和湖连起来的人工河道，每条多长、两头和中间在哪（teleport target=waterway2 at=0.5 连船带过去）；points=true 再给出每条的中心线（每 2 米一个点） |
| `waypoint_unlock` | `target` | 点亮传送塔：target=塔的 id / 名字，或 all（全部）。会存档 |
| `map` | `open? select?` | 打开 / 关闭星图（不给 open 就切换）。select=传送塔的 id 或名字：打开星图并把星球转到那座塔 |
| `time` | — | 现在的时间：天空跟随哪座城市、当地时间、太阳高度、夜晚程度 |
| `style` | `name? ink? ink_width? bands? step? ambient? saturation? exposure?` | 画风：name=toon（卡通：色块明暗 + 描边）或 real（写实），不给就切换，会存档。微调卡通画风（不存档）：ink 描边浓淡 0–1、ink_width 描边粗细、bands 色块强度 0–1、step 每级明暗差几档、ambient 阴影有多亮（天光强度）、saturation 色彩浓度、exposure 整体亮度（档） |
| `clock` | `city` | 让天空跟随某座城市的真实时间：city=城市英文名或中文名（见 cities），local = 这台电脑的时间。会存档 |
| `cities` | — | 世界时钟里的所有城市 |
| `fast_forward` | `on` | 开 / 关时间快进预览（等于按住 T）：一天在十几秒里过完；关掉后回到真实时间 |

