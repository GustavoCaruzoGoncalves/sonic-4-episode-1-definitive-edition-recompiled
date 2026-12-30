import { doc, DISCORD_URL, PS3RECOMP_URL, REPO_URL, SERVER_REPO_URL } from "@/lib/config";
import type { Docs } from "./en";

const zhTW: Docs = {
  title: "文件", description: "如何安裝、更新和遊玩 Sonic 4 Episode I Recompiled，包括操作、線上功能和常見問題解答。",
  lead: "遊玩所需瞭解的內容。更深入的技術文件在儲存庫中。",
  guides: [
    { slug: "install", title: "安裝與首次執行", description: "在每個平台上，從下載到第一幕。", body: `
## 開始之前

你需要自己合法擁有的歐版 *Sonic the Hedgehog 4: Episode I*（\`NPEB00153\`）：PSN 的 \`.pkg\` 及其 \`.rap\` 授權。其他版本都不行。

[下載適合你係統的安裝檔](/download)，然後按照下面對應的部分操作。

## Windows

1. 執行安裝程式。它只為你的使用者安裝。可攜版 ZIP 只需解壓到一個資料夾。
2. 從開始選單開啟 **Sonic 4 Recompiled**，或開啟資料夾中的 \`Sonic4RecompLauncher.exe\`。
3. 如果 Windows 提示缺少 DLL，請安裝 [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe)。

## Linux

- **AppImage：** 用 \`chmod +x\` 新增執行權限，然後開啟。
- **Debian, Ubuntu, Mint：** \`sudo apt install ./file.deb\`
- **Fedora：** \`sudo dnf install ./file.rpm\`。在 Fedora 上請用這個：它帶有系統缺少的 SPIRV-Cross。
- **可攜版：** 解壓 \`tar.gz\`，執行 \`Sonic4RecompLauncher\`。

## Android

在裝置上開啟 APK，Android 詢問時允許安裝。新版本直接覆蓋舊版本。

## Nintendo Switch

這是 homebrew。你的主機必須已經能執行它；本專案不涉及這部分。

1. 把 ZIP 中的 \`switch\` 資料夾複製到 SD 卡根目錄。
2. 把你的 \`.pkg\` 和 \`.rap\` 複製到卡上任意資料夾。
3. 按住 **R** 的同時開啟任意已安裝的遊戲，以完整記憶體進入 Homebrew Menu。從圖庫進入記憶體不夠。
4. 開啟 **Sonic 4 Launcher**。

## 匯入遊戲

1. 在啟動器中選擇包含 PKG 和 RAP 的 ZIP，或逐個選擇兩個檔案。
2. 首次匯入時請保持連上網路。啟動器會下載 RPCS3 專案的公開檔案，讀取安裝檔需要它們。之後的匯入無需連上網路。
3. 完成後，按**開始遊戲**。

在 Windows、Linux 和 Android 上，啟動器隨後可以測試你的裝置並選擇畫質。

## 你的資料在哪裡

| 系統 | 資料夾 |
|---|---|
| Windows | \`%LOCALAPPDATA%\\Sonic4Recomp\` |
| Linux | \`~/.local/share/Sonic4Recomp\` |
| Android | 應用程式的私有儲存空間 |
| Switch | \`/switch/Sonic4Recompiled/game\` |

在 Windows 和 Linux 上，解除安裝程式會保留此資料夾。在 Android 上，解除安裝應用程式會刪除其資料。` },
    { slug: "update", title: "更新", description: "從啟動器更新或手動更新，存檔不會丟失。", body: `
啟動器會在 GitHub 上尋找新版本，下載你所用格式的安裝檔，並在安裝前進行校驗。設定、存檔和已匯入的遊戲不在安裝檔裡，所以都會保留。

## 按格式

| 格式 | 會發生什麼 |
|---|---|
| Windows 安裝程式 | 啟動器關閉，並啟動新的安裝程式。 |
| Windows ZIP、Linux tar.gz | 檔案被替換，啟動器重新開啟。 |
| AppImage | 檔案被替換。 |
| .deb 和 .rpm | 系統會請求授權。 |
| Android | Android 會請你確認新的 APK。 |
| Switch | 檔案被替換。請重新開啟啟動器。 |

## 從 1.0.0 更新

1.0.0 的 Windows ZIP、Linux tar.gz 和 Switch 版無法自行更新。請手動更新一次：解壓新的安裝檔，或用新的 \`switch\` 資料夾覆蓋舊的。

## 預先發布版

啟動器只提供穩定版。實驗版可在啟動器的設定中開啟。

## 使用 RecompLauncher

從 RecompLauncher 啟動遊戲時，更新也由它提供。` },
    { slug: "controls", title: "操作與動作", description: "鍵盤、控制器、觸控、Drop Dash 和 Peel Out。", body: `
## 動作

按鍵名稱以 PlayStation 3 控制器為準。遊戲會顯示你手中控制器的圖示。

| 動作 | 操作 |
|---|---|
| 跳躍 | × 或 ○ |
| 追蹤攻擊 | 跳起後再按一次 × |
| Spin Dash | 按住下並按 ×，然後鬆開下 |
| Drop Dash | 跳起後按住 □，直到索尼克落地 |
| Peel Out | 按住上並按 ×，然後鬆開上 |
| Super Sonic | 空中按 △，需要七顆翡翠和 50 個金環 |

在 Xbox 控制器上，× 是 A，□ 是 X。

## 鍵盤

| 按鍵 | 按鈕 |
|---|---|
| 方向鍵 | 十字鍵 |
| Z | × |
| X | ○ |
| A | □ |
| S | △ |
| Q, W | L1, R1 |
| Enter | Start |
| Tab | Select |
| Esc | 快速選單 |

## Drop Dash 和 Peel Out

兩者預設開啟，原版遊戲中都沒有。在啟動器的「玩法」頁面，選擇**原版遊戲**即可關閉。同樣的選項也在遊戲內的「說明與選項」、*Recomp Options* 中。Drop Dash 也可以用 ×。

開啟其中任何一個取得的成績都不會進入線上排行榜。

## 體感操作

特殊關卡保留了原版的體感操作：傾斜來轉動迷宮，快速抬起來跳躍。預設關閉。請在遊戲內的「說明與選項」、「設定」、*特殊關卡操作方式*中開啟。

在 Switch 上使用 Joy-Con 和 Pro 控制器，在 Android 上使用手機自身的感測器或控制器，在 Windows 和 Linux 上使用帶感測器的控制器。目前只在裝著 Joy-Con 的 Switch 和一部手機上親手測試過。

## 快速選單

在遊戲中開啟，會暫停關卡，裡面有效能面板和返回啟動器的選項。

| 系統 | 開啟方式 |
|---|---|
| Windows, Linux | Esc，或同時按 Start 和 Select |
| Android | 螢幕上的 MENU、返回鍵，或同時按 Start 和 Select |
| Switch | 同時按 + 和 −，或螢幕上的 MENU |

## 設定

按鍵對應、死區、靈敏度和振動都在啟動器中。Android 和 Switch 還有觸控按鈕，可以編輯位置和大小。` },
    { slug: "online", title: "帳號與線上", description: "帳號有什麼用、誰能看到什麼、成績如何排名。", body: `
帳號是選用的。沒有帳號或沒有網路，遊戲照常執行。伺服器屬於本專案，不是 PSN，也不使用 PSN 帳號。

## 它能帶來什麼

- 在所有裝置上同步進度。兩份存檔不同時由你選擇，另一份會保留副本。
- 成就集中在一起。
- 遊戲內建的排行榜選單。
- 評價和評論，在啟動器和[本網站](/community)上。
- 好友，在本網站、啟動器和遊戲中。

## 建立帳號

[在這裡建立](/register)，或在啟動器中建立，都是同一個帳號。然後用我們寄送的驗證碼確認電子郵件：好友請求、評價、評論和排名成績都需要它。

## 多名玩家

在 Windows、Linux 和 Android 上，一台裝置可以儲存多個帳號，每個都有自己的存檔和成就。在 Switch 上，主機的每個使用者各有一份。

## 好友

對方接受請求後就成為你的好友。你需要知道準確的使用者名稱。好友可以看到你是否線上、在哪一幕、玩了多久，以及上次遊玩的時間。你可以在[你的帳號](/account#friends)中逐項或全部關閉。

## 排行榜

- 登入後遊玩時會寄送成績。離線取得的成績會在裝置上等待。
- 開啟 Drop Dash 或 Peel Out 取得的成績不計入排名。
- 成績來自每位玩家自己的裝置，因此無法完全證明。異常成績會等待管理員審核。

## 會寄送什麼

你在個人資料中看到的內容、開啟同步時的存檔，以及你的成績。絕不寄送遊戲檔案、授權和金鑰。請參閱[隱私](/privacy)。` },
    { slug: "troubleshooting", title: "疑難解答", description: "已知問題及處理方法。", body: `
## 匯入失敗

- 檔案必須來自歐版 \`NPEB00153\`，並且 \`.rap\` 必須屬於那個 \`.pkg\`。
- 首次匯入需要連上網路。

## Windows 提示缺少 DLL

安裝 [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe)。

## 遊戲在 Linux 上無法啟動

執行 \`tar.gz\` 資料夾中的 \`check-deps.sh\`，它會列出缺少的內容。在 Fedora 上請使用 \`.rpm\`。

## Android 上黑畫面

1.1.0 之前的版本在部分手機上可能一直黑畫面，在一款較新的 Adreno 圖形晶片上出現過。1.1.0 版已修復。

## 遊戲執行緩慢

- 在啟動器中重新執行自動畫質，或選擇更低的解析度。
- 較便宜的手機達不到 60 FPS。遊戲速度不會隨影格率變化。

## Switch 版閃退或打不開

請按住 **R** 啟動遊戲來開啟 Homebrew Menu，不要從相簿進入。只測試過第一代機型（V1）。

## "更新失敗"

1.0.0 的 Windows ZIP、Linux tar.gz 和 Switch 版需要[手動更新一次](/docs/update)。

## Android 拒絕新版本

新 APK 的簽名必須與已安裝的一致。請只使用[本專案發布](/download)的檔案。

## 還是沒解決？

請[提交 issue](${REPO_URL}/issues)，寫明你的裝置、版本和操作過程。請不要附上游戲檔案或金鑰。你也可以在 [Discord](${DISCORD_URL}) 上提問。` },
    { slug: "faq", title: "常見問題", description: "關於遊戲、檔案和專案的簡短回答。", body: `
## 這是模擬器嗎？

不是。遊戲程式碼已提前轉換成 C 和 C++，併為每個系統編譯。遊玩時不做任何轉換。

## 裡面包含遊戲嗎？

不包含。你需要自己合法擁有的遊戲：歐版的 \`.pkg\` 和 \`.rap\`。

## 免費嗎？

是的。專案程式碼以 MIT 授權條款開源。

## 是官方的嗎？

不是。這是粉絲專案，與 SEGA、Sonic Team 或 Sony 無關。

## 支援哪些語言？

啟動器和遊戲都支援十六種。原版沒有的翻譯未經母語者審閱。

## 我需要帳號嗎？

不需要。它只用於同步、排行榜、好友和社群。

## 更新後存檔會丟失嗎？

不會。存檔和設定與程式分開儲存。

## 能在 iPhone 或 Mac 上執行嗎？

不能。有 Windows、Linux、Android 和 Nintendo Switch 版。

## 有適用於 32 位 Android 手機的版本嗎？

沒有。需要 64 位元 ARM 處理器、Android 10 和 Vulkan。

## 我能幫忙嗎？

可以。歡迎 [pull request 和 issue](${REPO_URL})，也歡迎幫忙審閱翻譯。` },
    { slug: "technical", title: "技術文件", description: "在哪裡瞭解執行環境、渲染器、構建和伺服器。", body: `
這些文件在儲存庫中，為英文。

## 遊戲

- [如何構建](${doc("BUILDING.md")})
- [哪些測試過，哪些沒有](${doc("DEVELOPMENT_STATUS.md")})
- [影格時序](${doc("docs/FRAME_TIMING.md")})：如何讓遊戲速度與影格率分離
- [整個關卡保持 60 FPS](${doc("docs/PERFORMANCE_60FPS_FULL_LEVEL.md")})
- [Recomp Options](${doc("docs/RECOMP_OPTIONS.md")})：遊戲內的設定畫面
- [匯入所需的檔案](${doc("docs/KEYS.md")})及原因
- [第三方聲明](${doc("THIRD_PARTY_NOTICES.md")})

## 其他

- [線上伺服器](${SERVER_REPO_URL})，用 Rust 編寫
- [ps3recomp](${PS3RECOMP_URL})，執行時的源頭工具集` },
  ],
  legal: { title: "法律聲明", description: "Sonic 4 Episode I Recompiled 是獨立的粉絲專案。權利歸屬、授權和聯絡方式。", body: `
## 獨立專案

Sonic 4 Episode I Recompiled 由一位粉絲製作，與 SEGA、Sonic Team、Sony Interactive Entertainment 或 Nintendo 沒有關聯，未獲其授權、贊助或認可。

## 名稱與美術

*Sonic the Hedgehog* 和 *SEGA* 是 SEGA Corporation 的商標。*PlayStation* 和 *PS3* 是 Sony Interactive Entertainment 的商標。*Nintendo Switch* 是 Nintendo 的商標。其他名稱歸各自所有者所有。

遊戲及其角色、音樂和美術歸 SEGA 所有。本網站的影片和圖片錄自本專案，僅為介紹專案而展示。

## 分發什麼

安裝檔不含遊戲檔案、授權或 PlayStation 3 金鑰。遊玩時，每個人使用自己合法擁有的遊戲。

## 授權

為本專案編寫的程式碼採用 [MIT 授權條款](${doc("LICENSE")})。其他元件保留[各自的授權](${doc("THIRD_PARTY_NOTICES.md")})。本網站的字型 Kanit、Exo 2 和 Inter 採用 SIL Open Font License。

## 平台圖示

Linux 吉祥物 Tux 由 Larry Ewing（lewing@isc.tamu.edu）使用 The GIMP 創作。Android 機器人複製自 Google 創作並分享的作品，並依照[知識共享 3.0 署名授權](https://creativecommons.org/licenses/by/3.0/)的條款使用。Windows 和 Nintendo Switch 圖示為本網站繪製，並非這些品牌的標誌。

## 權利人

如果這裡的內容涉及你的權利，請[提交 issue](${REPO_URL}/issues)。` },
  privacy: { title: "隱私", description: "本網站和線上伺服器儲存你的哪些資訊、儲存多久，以及如何刪除。", body: `
## 瀏覽網站

沒有廣告，沒有訪問統計，也沒有第三方指令碼。版本清單來自 GitHub，但由本網站的伺服器請求，而不是你的瀏覽器。下載直接來自 GitHub。

## Cookie

在選單中選擇語言會儲存該選擇。登入會再設定四個，全部是工作階段所必需的。在此之前一個也沒有。

| Cookie | 用途 |
|---|---|
| \`s4_lang\` | 你選擇的語言，儲存一年 |
| \`s4_access\` | 你的工作階段，15 分鐘 |
| \`s4_refresh\` | 續期工作階段，最長 60 天 |
| \`s4_device\` | 此瀏覽器的隨機編號，這樣重新登入不會多出一台裝置 |
| \`s4_signed_in\` | 告訴頁面存在工作階段 |

指令碼只能讀取最後一個。登出會刪除工作階段，不會刪除語言或裝置編號。

## 你的帳號

帳號屬於專案的線上伺服器，與啟動器和遊戲使用的相同。本網站沒有自己的資料庫。

| 儲存的內容 | 儲存多久 |
|---|---|
| 使用者名稱、電子郵件、受保護形式的密碼（Argon2id） | 直到你刪除帳號 |
| 已關聯的裝置 | 直到移除 |
| 登入記錄，不含 IP 地址 | 90 天 |
| 已同步的存檔 | 最近 50 份，直到你刪除 |
| 成就、成績、評價 | 直到你刪除它們或帳號 |
| 你正在玩什麼 | 只有目前時刻，沒有歷史記錄 |
| 從啟動器寄送的問題報告 | 180 天 |

你的電子郵件絕不會顯示給其他玩家。好友和其他玩家能看到什麼，可在[你的帳號](/account#settings)中選擇。

## 刪除一切

在[我的帳號的設定](/account#settings)中，*刪除我的帳號*會清除帳號及其所屬內容。其他人在你評論下寫的回覆會保留，但不帶你的名字和文字。管理記錄和帳號事件記錄會保留。你裝置上的存檔不受影響。` },
};
export default zhTW;
