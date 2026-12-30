import { doc, DISCORD_URL, PS3RECOMP_URL, REPO_URL, SERVER_REPO_URL } from "@/lib/config";
import type { Docs } from "./en";

const zhCN: Docs = {
  title: "文档", description: "如何安装、更新和游玩 Sonic 4 Episode I Recompiled，包括操作、在线功能和常见问题解答。",
  lead: "游玩所需了解的内容。更深入的技术文档在仓库中。",
  guides: [
    { slug: "install", title: "安装与首次运行", description: "在每个平台上，从下载到第一幕。", body: `
## 开始之前

你需要自己合法拥有的欧版 *Sonic the Hedgehog 4: Episode I*（\`NPEB00153\`）：PSN 的 \`.pkg\` 及其 \`.rap\` 许可证。其他版本都不行。

[下载适合你系统的安装包](/download)，然后按照下面对应的部分操作。

## Windows

1. 运行安装程序。它只为你的用户安装。便携版 ZIP 只需解压到一个文件夹。
2. 从开始菜单打开 **Sonic 4 Recompiled**，或打开文件夹中的 \`Sonic4RecompLauncher.exe\`。
3. 如果 Windows 提示缺少 DLL，请安装 [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe)。

## Linux

- **AppImage：** 用 \`chmod +x\` 添加执行权限，然后打开。
- **Debian, Ubuntu, Mint：** \`sudo apt install ./file.deb\`
- **Fedora：** \`sudo dnf install ./file.rpm\`。在 Fedora 上请用这个：它带有系统缺少的 SPIRV-Cross。
- **便携版：** 解压 \`tar.gz\`，运行 \`Sonic4RecompLauncher\`。

## Android

在设备上打开 APK，Android 询问时允许安装。新版本直接覆盖旧版本。

## Nintendo Switch

这是 homebrew。你的主机必须已经能运行它；本项目不涉及这部分。

1. 把 ZIP 中的 \`switch\` 文件夹复制到 SD 卡根目录。
2. 把你的 \`.pkg\` 和 \`.rap\` 复制到卡上任意文件夹。
3. 按住 **R** 的同时打开任意已安装的游戏，以完整内存进入 Homebrew Menu。从相册进入内存不够。
4. 打开 **Sonic 4 Launcher**。

## 导入游戏

1. 在启动器中选择包含 PKG 和 RAP 的 ZIP，或逐个选择两个文件。
2. 首次导入时请保持联网。启动器会下载 RPCS3 项目的公开文件，读取安装包需要它们。之后的导入无需联网。
3. 完成后，按**开始游戏**。

在 Windows、Linux 和 Android 上，启动器随后可以测试你的设备并选择画质。

## 你的数据在哪里

| 系统 | 文件夹 |
|---|---|
| Windows | \`%LOCALAPPDATA%\\Sonic4Recomp\` |
| Linux | \`~/.local/share/Sonic4Recomp\` |
| Android | 应用的私有存储空间 |
| Switch | \`/switch/Sonic4Recompiled/game\` |

在 Windows 和 Linux 上，卸载程序会保留此文件夹。在 Android 上，卸载应用会删除其数据。` },
    { slug: "update", title: "更新", description: "从启动器更新或手动更新，存档不会丢失。", body: `
启动器会在 GitHub 上查找新版本，下载你所用格式的安装包，并在安装前进行校验。设置、存档和已导入的游戏不在安装包里，所以都会保留。

## 按格式

| 格式 | 会发生什么 |
|---|---|
| Windows 安装程序 | 启动器关闭，并启动新的安装程序。 |
| Windows ZIP、Linux tar.gz | 文件被替换，启动器重新打开。 |
| AppImage | 文件被替换。 |
| .deb 和 .rpm | 系统会请求授权。 |
| Android | Android 会请你确认新的 APK。 |
| Switch | 文件被替换。请重新打开启动器。 |

## 从 1.0.0 更新

1.0.0 的 Windows ZIP、Linux tar.gz 和 Switch 版无法自行更新。请手动更新一次：解压新的安装包，或用新的 \`switch\` 文件夹覆盖旧的。

## 预发布版

启动器只提供稳定版。实验版可在启动器的设置中开启。

## 使用 RecompLauncher

从 RecompLauncher 启动游戏时，更新也由它提供。` },
    { slug: "controls", title: "操作与动作", description: "键盘、手柄、触控、Drop Dash 和 Peel Out。", body: `
## 动作

按键名称以 PlayStation 3 手柄为准。游戏会显示你手中手柄的图标。

| 动作 | 操作 |
|---|---|
| 跳跃 | × 或 ○ |
| 追踪攻击 | 跳起后再按一次 × |
| Spin Dash | 按住下并按 ×，然后松开下 |
| Drop Dash | 跳起后按住 □，直到索尼克落地 |
| Peel Out | 按住上并按 ×，然后松开上 |
| Super Sonic | 空中按 △，需要七颗翡翠和 50 个金环 |

在 Xbox 手柄上，× 是 A，□ 是 X。

## 键盘

| 按键 | 按钮 |
|---|---|
| 方向键 | 十字键 |
| Z | × |
| X | ○ |
| A | □ |
| S | △ |
| Q, W | L1, R1 |
| Enter | Start |
| Tab | Select |
| Esc | 快捷菜单 |

## Drop Dash 和 Peel Out

两者默认开启，原版游戏中都没有。在启动器的“玩法”页面，选择**原版游戏**即可关闭。同样的选项也在游戏内的“帮助与选项”、*Recomp Options* 中。Drop Dash 也可以用 ×。

开启其中任何一个取得的成绩都不会进入在线排行榜。

## 体感操作

特殊关卡保留了原版的体感操作：倾斜来转动迷宫，快速抬起来跳跃。默认关闭。请在游戏内的“帮助与选项”、“设置”、*特殊关卡操作方式*中开启。

在 Switch 上使用 Joy-Con 和 Pro 手柄，在 Android 上使用手机自身的传感器或手柄，在 Windows 和 Linux 上使用带传感器的手柄。目前只在装着 Joy-Con 的 Switch 和一部手机上亲手测试过。

## 快捷菜单

在游戏中打开，会暂停关卡，里面有性能面板和返回启动器的选项。

| 系统 | 打开方式 |
|---|---|
| Windows, Linux | Esc，或同时按 Start 和 Select |
| Android | 屏幕上的 MENU、返回键，或同时按 Start 和 Select |
| Switch | 同时按 + 和 −，或屏幕上的 MENU |

## 设置

按键映射、死区、灵敏度和振动都在启动器中。Android 和 Switch 还有触控按钮，可以编辑位置和大小。` },
    { slug: "online", title: "账号与在线", description: "账号有什么用、谁能看到什么、成绩如何排名。", body: `
账号是可选的。没有账号或没有网络，游戏照常运行。服务器属于本项目，不是 PSN，也不使用 PSN 账号。

## 它能带来什么

- 在所有设备上同步进度。两份存档不同时由你选择，另一份会保留副本。
- 成就集中在一处。
- 游戏自带的排行榜菜单。
- 评价和评论，在启动器和[本网站](/community)上。
- 好友，在本网站、启动器和游戏中。

## 创建账号

[在这里创建](/register)，或在启动器中创建，都是同一个账号。然后用我们发送的验证码确认邮箱：好友请求、评价、评论和排名成绩都需要它。

## 多名玩家

在 Windows、Linux 和 Android 上，一台设备可以保存多个账号，每个都有自己的存档和成就。在 Switch 上，主机的每个用户各有一份。

## 好友

对方接受请求后就成为你的好友。你需要知道准确的用户名。好友可以看到你是否在线、在哪一幕、玩了多久，以及上次游玩的时间。你可以在[你的账号](/account#friends)中逐项或全部关闭。

## 排行榜

- 登录后游玩时会发送成绩。离线取得的成绩会在设备上等待。
- 开启 Drop Dash 或 Peel Out 取得的成绩不计入排名。
- 成绩来自每位玩家自己的设备，因此无法完全证明。异常成绩会等待管理员审核。

## 会发送什么

你在个人资料中看到的内容、开启同步时的存档，以及你的成绩。绝不发送游戏文件、许可证和密钥。请参阅[隐私](/privacy)。` },
    { slug: "troubleshooting", title: "疑难解答", description: "已知问题及处理方法。", body: `
## 导入失败

- 文件必须来自欧版 \`NPEB00153\`，并且 \`.rap\` 必须属于那个 \`.pkg\`。
- 首次导入需要联网。

## Windows 提示缺少 DLL

安装 [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe)。

## 游戏在 Linux 上无法启动

运行 \`tar.gz\` 文件夹中的 \`check-deps.sh\`，它会列出缺少的内容。在 Fedora 上请使用 \`.rpm\`。

## Android 上黑屏

1.1.0 之前的版本在部分手机上可能一直黑屏，在一款较新的 Adreno 图形芯片上出现过。1.1.0 版已修复。

## 游戏运行缓慢

- 在启动器中重新运行自动画质，或选择更低的分辨率。
- 较便宜的手机达不到 60 FPS。游戏速度不会随帧率变化。

## Switch 版闪退或打不开

请按住 **R** 启动游戏来打开 Homebrew Menu，不要从相册进入。只测试过第一代机型（V1）。

## "更新失败"

1.0.0 的 Windows ZIP、Linux tar.gz 和 Switch 版需要[手动更新一次](/docs/update)。

## Android 拒绝新版本

新 APK 的签名必须与已安装的一致。请只使用[本项目发布](/download)的文件。

## 还是没解决？

请[提交 issue](${REPO_URL}/issues)，写明你的设备、版本和操作过程。请不要附上游戏文件或密钥。你也可以在 [Discord](${DISCORD_URL}) 上提问。` },
    { slug: "faq", title: "常见问题", description: "关于游戏、文件和项目的简短回答。", body: `
## 这是模拟器吗？

不是。游戏代码已提前转换成 C 和 C++，并为每个系统编译。游玩时不做任何转换。

## 里面包含游戏吗？

不包含。你需要自己合法拥有的游戏：欧版的 \`.pkg\` 和 \`.rap\`。

## 免费吗？

是的。项目代码以 MIT 许可证开源。

## 是官方的吗？

不是。这是粉丝项目，与 SEGA、Sonic Team 或 Sony 无关。

## 支持哪些语言？

启动器和游戏都支持十六种。原版没有的翻译未经母语者审阅。

## 我需要账号吗？

不需要。它只用于同步、排行榜、好友和社区。

## 更新后存档会丢失吗？

不会。存档和设置与程序分开保存。

## 能在 iPhone 或 Mac 上运行吗？

不能。有 Windows、Linux、Android 和 Nintendo Switch 版。

## 有适用于 32 位 Android 手机的版本吗？

没有。需要 64 位 ARM 处理器、Android 10 和 Vulkan。

## 我能帮忙吗？

可以。欢迎 [pull request 和 issue](${REPO_URL})，也欢迎帮忙审阅翻译。` },
    { slug: "technical", title: "技术文档", description: "在哪里了解运行时、渲染器、构建和服务器。", body: `
这些文档在仓库中，为英文。

## 游戏

- [如何构建](${doc("BUILDING.md")})
- [哪些测试过，哪些没有](${doc("DEVELOPMENT_STATUS.md")})
- [帧时序](${doc("docs/FRAME_TIMING.md")})：如何让游戏速度与帧率分离
- [整个关卡保持 60 FPS](${doc("docs/PERFORMANCE_60FPS_FULL_LEVEL.md")})
- [Recomp Options](${doc("docs/RECOMP_OPTIONS.md")})：游戏内的设置画面
- [导入所需的文件](${doc("docs/KEYS.md")})及原因
- [第三方声明](${doc("THIRD_PARTY_NOTICES.md")})

## 其他

- [在线服务器](${SERVER_REPO_URL})，用 Rust 编写
- [ps3recomp](${PS3RECOMP_URL})，运行时的源头工具集` },
  ],
  legal: { title: "法律声明", description: "Sonic 4 Episode I Recompiled 是独立的粉丝项目。权利归属、许可证和联系方式。", body: `
## 独立项目

Sonic 4 Episode I Recompiled 由一位粉丝制作，与 SEGA、Sonic Team、Sony Interactive Entertainment 或 Nintendo 没有关联，未获其授权、赞助或认可。

## 名称与美术

*Sonic the Hedgehog* 和 *SEGA* 是 SEGA Corporation 的商标。*PlayStation* 和 *PS3* 是 Sony Interactive Entertainment 的商标。*Nintendo Switch* 是 Nintendo 的商标。其他名称归各自所有者所有。

游戏及其角色、音乐和美术归 SEGA 所有。本网站的视频和图片录自本项目，仅为介绍项目而展示。

## 分发什么

安装包不含游戏文件、许可证或 PlayStation 3 密钥。游玩时，每个人使用自己合法拥有的游戏。

## 许可证

为本项目编写的代码采用 [MIT 许可证](${doc("LICENSE")})。其他组件保留[各自的许可证](${doc("THIRD_PARTY_NOTICES.md")})。本网站的字体 Kanit、Exo 2 和 Inter 采用 SIL Open Font License。

## 平台图标

Linux 吉祥物 Tux 由 Larry Ewing（lewing@isc.tamu.edu）使用 The GIMP 创作。Android 机器人复制自 Google 创作并分享的作品，并依照[知识共享 3.0 署名许可证](https://creativecommons.org/licenses/by/3.0/)的条款使用。Windows 和 Nintendo Switch 图标为本网站绘制，并非这些品牌的标志。

## 权利人

如果这里的内容涉及你的权利，请[提交 issue](${REPO_URL}/issues)。` },
  privacy: { title: "隐私", description: "本网站和在线服务器保存你的哪些信息、保存多久，以及如何删除。", body: `
## 浏览网站

没有广告，没有访问统计，也没有第三方脚本。版本列表来自 GitHub，但由本网站的服务器请求，而不是你的浏览器。下载直接来自 GitHub。

## Cookie

在菜单中选择语言会保存该选择。登录会再设置四个，全部是会话所必需的。在此之前一个也没有。

| Cookie | 用途 |
|---|---|
| \`s4_lang\` | 你选择的语言，保存一年 |
| \`s4_access\` | 你的会话，15 分钟 |
| \`s4_refresh\` | 续期会话，最长 60 天 |
| \`s4_device\` | 此浏览器的随机编号，这样重新登录不会多出一台设备 |
| \`s4_signed_in\` | 告诉页面存在会话 |

脚本只能读取最后一个。退出登录会删除会话，不会删除语言或设备编号。

## 你的账号

账号属于项目的在线服务器，与启动器和游戏使用的相同。本网站没有自己的数据库。

| 保存的内容 | 保存多久 |
|---|---|
| 用户名、邮箱、受保护形式的密码（Argon2id） | 直到你删除账号 |
| 已关联的设备 | 直到移除 |
| 登录记录，不含 IP 地址 | 90 天 |
| 已同步的存档 | 最近 50 份，直到你删除 |
| 成就、成绩、评价 | 直到你删除它们或账号 |
| 你正在玩什么 | 只有当前时刻，没有历史记录 |
| 从启动器发送的问题报告 | 180 天 |

你的邮箱绝不会显示给其他玩家。好友和其他玩家能看到什么，可在[你的账号](/account#settings)中选择。

## 删除一切

在[我的账号的设置](/account#settings)中，*删除我的账号*会清除账号及其所属内容。其他人在你评论下写的回复会保留，但不带你的名字和文字。管理记录和账号事件记录会保留。你设备上的存档不受影响。` },
};
export default zhCN;
