# 游戏服务器接口

`Server/tinyplanet_server.py` 是一个只用 Python 标准库写的小服务器：账号、每个人的星球列表、拜访申请和留言簿，数据存在一个 SQLite 文件里。
游戏里的 `PlanetOnline.cpp` 是它的客户端，下面是它们之间说的话。

```bash
python3 Server/tinyplanet_server.py [--host 0.0.0.0] [--port 8790] [--data Server/data]
```

所有接口都在 `/api` 下，收发 JSON（UTF-8）。除了 `health`、`register`、`login`，都要带 `Authorization: Bearer <token>`。
出错时 HTTP 状态码不是 200，内容是 `{"error": "给玩家看的一句话"}`：400 参数不对，401 没登录或登录过期（180 天），
403 没有权限（不是主人、主人还没同意、密码不对），404 没有这个人 / 星球 / 申请，413 太大（上限 4 MB），429 密码错太多次。

## 账号

| 方法和路径 | 发送 | 返回 |
|---|---|---|
| `GET /api/health` | | `{"ok": true}` |
| `POST /api/register` | `{"name", "password"}` | `{"token", "name", "created"}`：没有这个名字就建账号；已经有了就当作登录（密码要对） |
| `POST /api/login` | `{"name", "password", "create"?}` | 同上；`create=true` 时没有这个名字也会建 |
| `POST /api/logout` | | 作废这个 token |
| `GET /api/me` | | `{"name", "planets": [...], "pending": 等你回复的申请数, "notes": 你所有星球的留言总数}` |

名字 1–16 个字，不分大小写、不能重名；密码 4–64 个字符，用 PBKDF2-SHA256（每人一个随机盐，20 万轮）存。同一个名字连错三次以后要等几秒（越错越久）。

## 星球

| 方法和路径 | 发送 | 返回 |
|---|---|---|
| `PUT /api/planets/<pid>` | `{"name", "seed", "edits"?, "places"?}` | 新建或更新自己的一颗星球。`pid` 是游戏给的编号（`home`、`p` + 8 位十六进制）；`edits` / `places` 是这颗星球的 `GodEdits.json` / `Places.json` 原文，不给就保留原来的。每人最多 30 颗 |
| `DELETE /api/planets/<pid>` | | 删掉自己的一颗，连同它的申请和留言 |
| `GET /api/users/<name>/planets` | | `{"owner", "planets": [{"pid", "name", "created", "status", "visit_id"?}]}`。别人只看得到名字；`status` 是你和这颗星球的关系：`none` / `pending` / `approved` / `denied`，自己的是 `mine`（还带 `seed`） |
| `GET /api/users/<name>/planets/<pid>` | | `{"owner", "pid", "name", "seed", "edits", "places", "updated"}`：只有主人和被同意的人能下载 |

## 拜访申请

| 方法和路径 | 发送 | 返回 |
|---|---|---|
| `POST /api/visits` | `{"owner", "pid", "message"?}` | 申请去别人的一颗星球（附言最多 300 字）；已经被同意过就直接返回 `approved`，被拒绝过可以再申请 |
| `GET /api/visits` | | `{"incoming": [...], "outgoing": [...]}`：每条有 `id`、`pid`、`planet`（星球名）、`visitor` 或 `owner`、`status`、`message`、`created`、`decided` |
| `POST /api/visits/<id>` | `{"action"}` | 主人：`approve` 同意、`deny` 拒绝、`revoke` 收回同意（之后就不能再下载、留言）；申请人：`cancel` 撤回 |

## 留言簿

| 方法和路径 | 发送 | 返回 |
|---|---|---|
| `GET /api/users/<name>/planets/<pid>/notes` | | `{"notes": [{"id", "author", "text", "created"}]}`，最新的在前，最多 100 条 |
| `POST /api/users/<name>/planets/<pid>/notes` | `{"text"}` | 留一句话（最多 300 字） |

主人和被同意的人都能读、能写。

## 什么会上传、什么不会

上传：账号名、星球的名字、种子、许愿改过的地方（`GodEdits.json`）、起过名字的地方（`Places.json`）、拜访申请的附言、留言。
不上传：备忘录和板子上写的字、便签、照片、物品记住的事、AI 的钥匙和设置、本机账号的密码。

服务器说的是不加密的 http，在家里的局域网用没问题；要放到外网，请在前面加一层 https（反向代理），游戏只允许用不加密的 http 连本机和局域网地址。
