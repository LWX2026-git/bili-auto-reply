# 大肥鱼 · B站消息自动回复

一个给 B 站 UP 主用的消息自动回复工具。私信、评论、@ 全部自动看着，用你自己的 AI 生成回复，还会给每个人记一份独立的记忆。

界面是深色主题的 Qt6 桌面程序，开箱即用。

![版本](https://img.shields.io/badge/version-0.1.2-4cc9f0)
![协议](https://img.shields.io/badge/license-MIT-green)

---

## 它能做什么

- **自动回复** — 私信、评论、@ 三种消息都能自动处理
- **逐人记忆** — 每个粉丝一份 `记忆.md`，记得他之前说过什么
- **AI 自由接** — DeepSeek / 智谱 / OpenAI / Kimi / 硅基流动，或任何 OpenAI 兼容接口
- **敏感词过滤** — 内置一份词表，命中就不回
- **频率控制** — 每小时上限、回复间隔、失败重试，都能调
- **鲸鱼日报** — 每天 23:30 自动发一条动态，汇报今天聊了什么
- **更新日志** — 版本变更时自动发动态说明改了什么
- **维护公告** — 手动一键发「正在维护」的公告
- **托盘常驻** — 关窗口不退出，缩到托盘继续跑
- **服务器部署** — 一键把自动回复搬到 Linux 服务器，关掉电脑也 7×24 挂着；本地能远程看状态、日志、记忆

---

## 下载

两个平台都有，内容一样，挑你顺手的一个：

- **GitHub**：[Releases](https://github.com/LWX2026-git/bili-auto-reply/releases) （推荐，访问快）
- **Gitee**：[Releases](https://gitee.com/lwx_222/bili-auto-reply/releases)

| 文件 | 说明 |
|---|---|
| `BigFishAutoReply-Setup-x.y.z.exe` | **推荐**。安装包，带环境自检，缺 OpenSSH 会自动装 |
| `BigFishAutoReply-x.y.z-portable.zip` | 免安装版，解压就能跑 |
| `BigFishAutoReply-x.y.z-linux.tar.gz` | 服务器版，Linux 守护进程 + 全部依赖库 |
| `BigFishAutoReply-x.y.z-source.zip` | 源码包 |

---

## 快速开始

### 1. 装好

跑安装包，一路下一步。安装程序会自检环境，缺什么会提示并帮你装。

### 2. 登录 B 站

首次打开会弹登录窗，两种方式：

- **扫码**（推荐）— 手机 B 站扫一下就行
- **Cookie** — 从浏览器 F12 → Application → Cookies → `bilibili.com` 复制完整的 Cookie 粘进来

登录态会存到 `data/bili_cookie.json`，下次打开不用再登。**只有 cookie 真的失效了才会再问你。**

### 3. 配 AI

进「设置 → AI 模型」：

1. 下拉选服务商（会自动填好接口地址）
2. 填你自己的 API Key
3. 模型名可以下拉选，也可以自己敲

> 支持任何 OpenAI 兼容的 `/chat/completions` 接口。选「自定义」就能填任意地址。

### 4. 开始跑

回「概览」页，点「开始」。倒计时会显示距离下一轮检查还有多久。

想先试试水，把「设置 → 只生成不发送」打开，它会照常生成回复但不真的发出去。

---

## 数据在哪

所有数据都在程序目录下的 `data/` 里，删掉就等于重置：

```
data/
├── config.json          # 全部设置
├── bili_cookie.json     # 登录凭证（请勿外传）
├── sensitive.json       # 敏感词表
├── seen.json            # 已处理的消息 id
├── stats.json           # 统计数据
├── memory/              # 每个人的记忆，一人一个 .md
│   ├── 张三_123456.md
│   └── 李四_789012.md
└── logs/                # 按天分的日志，保留 30 天
    └── 2026-01-15.log
```

**`data/` 里有你的登录凭证和聊天记录，不要整个文件夹发给别人。**

---

## 关键设置说明

| 设置项 | 默认 | 说明 |
|---|---|---|
| 轮询间隔 | 60 秒 | 多久检查一次新消息。太短容易触发风控 |
| 回复间隔 | 6 秒 | 两条回复之间的停顿，模拟真人 |
| 每小时上限 | 50 条 | 超过就等下一小时 |
| 失败重试 | 3 次 | 发失败重试几次，每次间隔 8 秒 |
| 记忆轮数 | 8 轮 | 每次给 AI 喂多少轮历史对话 |
| 只生成不发送 | 关 | 调试用，只生成不真发 |
| 开机自启 | 关 | 写注册表 Run 项 |

---

## 搬到服务器上跑

想让自动回复 7×24 不停，关掉电脑也在，就把它搬到一台 Linux 服务器上。

### 怎么弄

1. 界面上进「服务器」页 → **① 连接**
2. 填 `user@你的服务器IP`（也可以填 `~/.ssh/config` 里的别名），SSH 端口默认 22
3. 私钥留空就用默认的 `~/.ssh/id_ed25519` 或 `id_rsa`
4. 点「测试连接并建立隧道」

连上之后 **② 部署** 页点「开始部署」，程序会自己做完这些事：

- 检查服务器环境（编译器、libcurl、包管理器、权限、磁盘）
- 把 Linux 版传上去
- 解压到 `/opt/bigfish`，生成默认配置
- 有 systemd 就注册成开机自启服务

然后在 **③ 运行** 页点「切到服务器跑」。它会先停掉本机引擎，再启动服务器的 —— 两边同时跑会给同一个粉丝回两遍消息。

### 远程看数据

「④ 数据」页能直接看服务器上的日志和聊天记忆，双击某个人就能看他的完整记录。也能把配置和记忆在两个方向同步。

**两边都改过同一个人时，程序会停下来问你要保留哪份，不会静默覆盖。**

### 安全说明

- 隧道模式下**不需要在服务器防火墙上开任何端口**，只要 SSH 能连上就行
- 远程 API 支持 Bearer 令牌，`/api/config` 返回时 API 密钥会自动打码
- 关掉本程序隧道会自动断开，服务器上的服务继续跑

### 手动部署（不用界面）

```bash
# 服务器上先装依赖
sudo apt install build-essential libcurl4-openssl-dev

# 源码目录里编译
make

# 装到 /usr/local
sudo make install

# 跑起来
bfd --data /opt/bigfish/data --port 8080
```

守护进程的 HTTP 接口：

| 接口 | 说明 |
|---|---|
| `GET /api/health` | 存活检查，不需要令牌 |
| `GET /api/status` | 引擎状态 + 账号信息 |
| `GET /api/stats` | 统计数据 |
| `GET /api/logs?n=200` | 日志尾部 |
| `GET /api/memory` | 记忆列表 |
| `GET /api/memory/<key>` | 某个人的记忆原文 |
| `GET /api/config` | 配置（密钥打码） |
| `POST /api/engine/start` | 启动引擎 |
| `POST /api/engine/stop` | 停止引擎 |
| `POST /api/engine/tick` | 手动跑一轮 |
| `POST /api/config` | 改配置 |

---

## 出问题了

| 现象 | 原因与处理 |
|---|---|
| 每次打开都要登录 | 0.1.0 已修。如果还有，看日志里 `hasCookie` 是不是 false |
| 点了开始没反应 | 0.1.0 已修。倒计时应该立刻显示 |
| 提示「AI 未配置」 | 设置页里接口地址、模型名、API Key 三项都要填 |
| 提示「Cookie 无效或已过期」 | 登录态真过期了，重新扫码。**改代码救不回过期的 cookie** |
| 收不到系统通知 | Windows 设置 → 系统 → 通知，确认「大肥鱼」没被关掉 |
| 回复内容乱码 | 检查系统区域设置里的「Beta: 使用 Unicode UTF-8」有没有乱开 |

日志在 `data/logs/今天.log`，界面「日志」页也能直接看。

---

## 从源码编译

需要：

- Visual Studio 2022（含 C++ 桌面开发工作负载）
- Qt 6.8+（Widgets / Network / Svg 模块）
- CMake 3.21+

```bat
:: 1. 编业务层 DLL
build.bat

:: 2. 编 Qt 界面
cd qt6\build
cmake .. -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release ^
         -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/msvc2022_64
cmake --build . --config Release
```

产物在 `qt6\build\BigFishReplyQt.exe`。跑之前用 `windeployqt` 把 Qt 依赖拷过去。

> 编译时必须带 `/utf-8`。源码里有大量中文字面量，缺了会按 GBK 解析导致乱码或编译失败。

---

## 项目结构

```
src/                    # 业务层（C++ 动态库）
├── bf_net.cpp          #   HTTP（WinHTTP）
├── bf_core.cpp         #   配置、日志、记忆、敏感词、统计
├── bf_bili.cpp         #   B站接口：扫码、cookie、拉消息、发回复
├── bf_ai.cpp           #   AI 调用（OpenAI 兼容）
├── bf_engine.cpp       #   轮询引擎、回复流程、重试
└── bf_report.cpp       #   日报、更新日志、维护公告、定时调度

qt6/                    # Qt6 界面
├── main.cpp
├── LoginDialog.*       #   扫码 / Cookie 登录
├── MainWindow.*        #   主窗、侧栏、托盘
├── Bridge.*            #   DLL 与 Qt 之间的桥
├── Pages_*.cpp         #   六个页面
├── Theme.*             #   深色主题
└── res/                #   QSS 样式、图标

ui/                     # 旧版 WebView2 界面（保留参考）
build.bat               # 业务层构建脚本
```

---

## 已知限制

- **仅 Windows**。业务层用了 WinHTTP 和 Win32 文件 API，没做跨平台
- **单账号**。一次只能登录一个 B 站账号
- **无多线程发送**。回复是一条一条串行发的，这是故意的，避免触发风控
- **AI 内容不保证准确**。模型可能说错话，重要场合建议开「只生成不发送」人工过一遍

---

## 协议

[MIT](LICENSE) © 2026 刘文轩

用这个工具产生的任何后果由使用者自己承担。请遵守 B 站的服务条款，别拿它刷屏或骚扰。
