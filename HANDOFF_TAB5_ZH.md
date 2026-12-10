# M5Stack Tab5 汉化固件 · 交接文档（给 Antigravity）

生成时间：2026-12-10 · 目标：让这些汉化固件在你的 Tab5（ESP32-P4）上跑起来，并接手剩余工作。

---

## 一、现状总览

已汉化完成、编译通过、验签通过的项目共 **8 个**。其中 7 个已发布到 GitHub，**tab5-devos 只推了源码仓库、Release 尚未发布**（上次发布动作被中止）。espkvm-term 已编译、尚未上传。

| 项目 | 上游 | 协议 | 固件 | 发布状态 |
| --- | --- | --- | --- | --- |
| LOADOUT 启动器 | 上游 MIT | MIT | 完整镜像 + 纯 App | 正式版 v1.0.0-zh2（已真机验证） |
| UserDemo | m5stack | MIT | 完整镜像 + 纯 App | 预发布 zh1 |
| Keyboard UserDemo | m5stack | MIT | 完整镜像 + 纯 App | 预发布 zh1 |
| Webradio | m5stack | MIT | 完整镜像 + 纯 App | 预发布 zh1 |
| CarPlay-Tab5 | 上游 GPL | GPL-3.0 | 完整镜像 + 纯 App | 预发布 zh1（已去除认证材料） |
| portable_terminal | 上游 BSL | BSL-1.0 | 完整镜像 + 纯 App | 预发布 zh1（私有仓库） |
| tab5-os | 上游 MIT | MIT | 完整镜像 + 纯 App | 预发布 zh1（私有仓库） |
| tab5-devOS | domgrimm | MIT | 完整镜像 + 纯 App | **仅私有源码仓库，Release 未发** |
| espkvm-term | espkvm | Apache-2.0 | 完整镜像 + 纯 App | **本地已编译，未上传** |

一个关键前提：**所有固件都还没在真机上跑过**（只有 LOADOUT 是正式版）。验签只证明镜像是合法、完整、芯片匹配的 ESP32-P4 应用镜像，不证明界面排版、字体、功能都正常。所以下面每个都给了上机重点。

---

## 二、固件在哪

### 2.1 一键刷机包（推荐，给非技术操作者用）

```
D:\Tab5_刷机包\
  刷机.bat          双击运行：选项目 → 填 COM 口 → 自动备份 → 自动擦除 → 自动写入校验
  先看我.md         三步操作说明 + 已知限制
  SHA256SUMS.txt    9 个固件的校验和
  firmware\        9 个整片镜像（8 个汉化项目 + LOADOUT）
```

要点：
- 文件夹放在 D 盘根目录，**路径不带空格**。bat 路径含空格会被 cmd 拆分，挪动后可能失效。
- 脚本用 GBK 编码保存、不执行 `chcp`（实测 `chcp` 会吞掉重定向输入，导致 `set /p` 读空）。
- esptool 固定指向 `D:\Espressif\tools\python_env\idf6.1_py3.13_env\Scripts\esptool.exe`（v5.7.0）。
- 备份输出到 `D:\Tab5_刷机包\backup_tab5_<时间戳>.bin`，16 MB 整片。

### 2.2 原始产物目录

```
D:\deep seek work\h2_work\dist\
  M5Tab5-UserDemo\         m5tab5-userdemo-zh-factory.bin / .bin
  M5Tab5-Keyboard-UserDemo\ m5tab5-keyboard-userdemo-zh-factory.bin / .bin
  esp32-p4-webradio\       p4-webradio-tab5-zh-factory.bin / .bin
  CarPlay-Tab5\            carplay-tab5-zh-factory.bin / .bin
  portable_terminal\       p4-portable_terminal-zh-factory.bin / .bin
  tab5-os\                 p4-tab5-os-zh-factory.bin / .bin + fonts/
  tab5-devos\              p4-tab5-devos-zh-factory.bin / .bin
  espkvm-term\             p4-espkvm-term-zh-factory.bin / .bin
D:\deep seek work\h1_work\dist\
  loadout-tab5-zh-v1.0.0-zh2-factory.bin / .bin
```

每个目录都有 `SHA256SUMS.txt`，刷前可先核对。

### 2.3 GitHub（已发布的 7 个）

| 仓库 | Release 标签 |
| --- | --- |
| https://github.com/cedarlea/loadout-tab5-zh | v1.0.0-zh2 |
| https://github.com/cedarlea/M5Tab5-UserDemo-zh | zh1 |
| https://github.com/cedarlea/M5Tab5-Keyboard-UserDemo-zh | zh1 |
| https://github.com/cedarlea/esp32-p4-webradio-zh | zh1 |
| https://github.com/cedarlea/CarPlay-Tab5-zh | zh1 |
| https://github.com/cedarlea/portable_terminal-zh | zh1（私有） |
| https://github.com/cedarlea/tab5-os-zh | zh1（私有） |
| https://github.com/cedarlea/tab5-devos-zh | 无 Release（私有） |
| https://github.com/cedarlea/m5stack-tab5-zh-pack | 汉化工具链与数据总仓 |

搜索建议：固件名里的 `p4-` 是 ESP32-P4 机型标识。

---

## 二·五、最快的验证路径：TF 卡 + LOADOUT（已就位）

Tab5 的 TF 卡（电脑上挂载为 `F:`，卷标 `TAB5_SD`，256 GB FAT32）里原本就放着 LOADOUT 启动器和一整套原版英文固件（`Bruce-v1.17-tab5.bin`、`Tab5-OS-LVGL.bin`、`tab5-cyberdeck-v1.5.0.bin` 等约 20 个）。

LOADOUT 自带「SD-Card 文件扫描」面板，会把卡根目录下所有 `.bin` 列成可点击条目（绿色播放图标 = 可启动），点击后走 `GetHAL()->bootFirmware("/sd/<name>")`，**把该 bin 写入备用 OTA 槽（`ota_0` 偏移 `0x20000`，槽大小 `0x6E0000`）并重启**；因为不打 `esp_ota_mark_app_valid` 标记，下次复位 bootloader 会回滚到 LOADOUT。源码位置：

```
app/apps/app_launcher/view/panel_sd_card.cpp   panel + is_bin() + boot_fw()
app/hal/hal.h:361                              bootFirmware 契约注释
platforms/tab5/partitions.csv                  ota_0/ota_1 各 0x6E0000
```

**已把这 9 个纯 App 镜像拷到卡根目录**（校验和已与 dist 源文件比对一致）：

| 卡内文件名 | 字节数 | 对应项目 |
| --- | --- | --- |
| `zh-loadout.bin` | 3,727,344 | LOADOUT |
| `zh-portable_terminal.bin` | 2,806,000 | portable_terminal |
| `zh-tab5-os.bin` | 3,839,536 | tab5-os |
| `zh-tab5-devos.bin` | 3,684,480 | tab5-devOS |
| `zh-espkvm-term.bin` | 2,506,864 | espkvm-term |
| `zh-userdemo.bin` | 5,894,208 | M5Tab5-UserDemo |
| `zh-keyboard.bin` | 1,002,256 | M5Tab5-Keyboard |
| `zh-webradio.bin` | 1,283,232 | P4 WebRadio |
| `zh-carplay.bin` | 2,211,648 | CarPlay-Tab5 |

全部小于槽上限 7,208,960 字节，可直接点选。**原版英文固件一个都没改没删**，随时点回去做对照。

注意事项（接手时必须知道）：

- 这条路径**要求机器上已经跑着 LOADOUT**。若当前不是，先用第三章的 esptool 方式刷一次整片 LOADOUT 镜像。
- 卡里放的必须是**纯 App 镜像**（`dist/<项目>/*-zh.bin`，偏移 `0x20000`），不能放 `*-factory.bin`。整片镜像用 esptool 从 `0x0` 刷，两者不可混用。
- 卡根目录有 `loadout.conf` 和 `tab5_config.json`，内含用户的 WiFi SSID/密码和一个局域网桥接地址。**这两个文件不要外传、不要进任何 Git 仓库、不要写进公开文档**；`loadout.conf` 里的 `ota_url` 指向上游 `0day1day/loadout-tab5`，是 devOS 那条「检查更新会换回英文版」问题的同源机制。
- 用户设备上装的 LOADOUT 是**原版**还是中文版尚未确认（这次只发了汉化包的整片镜像，未核实设备当前状态）。若机器上跑的是英文原版 LOADOUT，点 `zh-loadout.bin` 可升到中文版；若已经是中文版，再点会循环写同一槽，无害。

---

## 三、刷写方法

> **最省事的做法：直接用 `D:\Tab5_刷机包\刷机.bat`。** 它把下面这些命令全封装好了——自动列串口、自动备份、可选擦除、写入后自动校验。手工刷再往下看。


所有项目同一套流程。**刷前务必备份整片 Flash**（Tab5 是 16 MB）：

```
esptool --chip esp32p4 -p <COM口> read-flash 0 0x1000000 backup.bin
```

刷整片镜像（推荐，一次到位）：

```
esptool --chip esp32p4 -p <COM口> -b 460800 write-flash 0x0 <xxx-factory.bin>
```

### 各项目刷写地址

| 项目 | 整片镜像偏移 | 纯 App 偏移 | 说明 |
| --- | --- | --- | --- |
| LOADOUT | `0x0` | `0x20000` | 整片会覆盖原有固件与 NVS；SD 卡有 `loadout.conf` 时开机会自动导入 |
| UserDemo | `0x0` | `0x10000` | |
| Keyboard UserDemo | `0x0` | `0x10000` | 需插 M5Unit-KEYBOARD |
| Webradio | `0x0` | `0x10000` | |
| CarPlay-Tab5 | `0x0` | `0x10000` | |
| portable_terminal | `0x0` | `0x10000` | |
| tab5-os | `0x0` | `0x10000` | 整片含预置应用包（apps 分区在 0x410000，4 MB） |
| tab5-devos | `0x0` | `0x20000` | 分区同上游：factory / ota_0 / ota_1 各 4 MB |
| espkvm-term | `0x0` | `0x20000` | 切槽用，无 factory 分区 |

不确定时以各 Release 说明或 `dist/<项目>/SHA256SUMS.txt` 旁边记录为准。

---

## 四、上机后各看什么（按风险排序）

### 4.1 优先验证（涉及架构或功能可能受影响）

**portable_terminal**
- 原日文字体缺 45 个简体字，方案是「组合字体」：只补缺字，其余全部转发原字体，纵向度量继承，所以排版理论上不变。
- 重点：菜单、状态栏、锁屏是否缺字；20/24/28/36 号字在按钮里是否挤压或溢出；启动进度条的中文是否被截断（已改成按像素在 UTF-8 边界截断）。

**tab5-os**
- 界面原来是葡萄牙语，337 处回填。四字号中文字体做主字体、latin1 做回退，行高逐字号对齐。
- 重点：顶栏/状态栏是否溢出；屏保日期中文语序（`年月日`）；**图库删除按钮**（标签和 `strcmp` 成对改了，删照片要确认能用）；长中文文件名截断。

**tab5-devOS**
- 2302 条文案、709 个汉字，7 个字号的 CJK 字体，固件 3.51 MiB（4 MB 槽位剩约 0.49 MiB）。
- 重点：顶栏/HUD 溢出；启动器分页按钮（「上页」「下页」是人工压窄的）；设置页各分组；终端/编辑器里中文是否显示（等宽字体接了中文回退）。
- **注意**：应用内的「检查更新」读上游清单，会提示有新构建，装了就换回英文版。要留在中文版就别点安装。

**espkvm-term**
- 164 条文案。原字体（Barlow Condensed + 图标）做主字体，中文作为回退补在 `font_zh_*`，界面代码没改。
- 重点：设备页/设置页按钮文字是否被裁（这些按钮是窄体大写，中文更宽）；标题字体 44 号只做了 6 个标题字，且为塞进行框缩到 40 px。
- 需插 M5Unit-KEYBOARD，并且要有一台 ESP-KVM 设备才能真正验画面。

### 4.2 常规验证

- **LOADOUT**：已在真机验证，正式版。若仍要看，重点锁屏 PIN 键盘、网页控制台中文。
- **UserDemo / Keyboard / Webradio**：字形数、字体列表已修过，重点看是否有缺字方块、列表行是否溢出。
- **CarPlay-Tab5**：已删掉上游的 Apple MFi 认证材料（私钥/证书），所以**是「无认证构建」**，实际连 CarPlay 设备可能不可用——这是合规取舍，不是 bug。

### 4.3 通用检查项
- 有没有显示成空心方框的字符（说明该字没进字库）。
- 有没有半截汉字（说明缓冲区按字节截断了）。
- 长中文标签是否溢出或被裁。

发现具体问题时，把「哪个项目 + 哪个页面 + 截图 + 期望文字」发回来，改完重新生成字库并重编即可；相关脚本都在各仓库的 `l10n/<项目>/` 下，可重复执行。

---

## 五、还没做完的事

### 5.0 优先级说明

用户明确表示：以「能在 Tab5 上跑起来」为唯一目标，不关心发布流程。所以 5.1 里的事项**全部排在真机验证之后**，不要为了发版阻塞上机。

### 5.1 立即可做（不需要你决策）

1. **发布 tab5-devos 的 Release**：源码已推到私有仓库 `cedarlea/tab5-devos-zh`（提交 c42586a）。固件和说明在 `h2_work\dist\tab5-devos\`，附件应为：两个 `.bin`、`SHA256SUMS.txt`、`LICENSE-tab5-devos-MIT.txt`、`LICENSE-NotoSansSC-OFL.txt`、`THIRD_PARTY_NOTICES.zh-CN.md`。标签建议 `zh1`，预发布。
2. **上传 espkvm-term**：固件在 `dist\espkvm-term\`，但源码树还没导出成公开/私有仓库（流程见下）。注意它依赖同级目录的 `espkvm` 仓库提供 microlink，README 里已说明。
3. **给 portable_terminal、tab5-os 的 zh1 Release 补第三方组件声明**：之前公开的几个项目 Release 都附了 `THIRD_PARTY_NOTICES`，这两个漏了。附件补传即可，不用重发。
4. **更新总仓** `m5stack-tab5-zh-pack` 的 README 与路线图到 H2–H4。

### 5.2 需要你决策

- **私有转公开**：portable_terminal-zh、tab5-os-zh、tab5-devos-zh 目前都是私有。之前说过「先私有加速，全完成后再公开」，需要你确认何时转公开（转之前最好把三个仓库的历史压一下，因为早期提交里有过本机路径，虽然已在新提交里清掉，但历史里还留着）。
- **上游提 Issue/PR**：目前没做，需要你授权。

### 5.3 还没开始的项目（8 个）

| 项目 | 协议 | 预估难度 |
| --- | --- | --- |
| tab5-pc | MIT | 中 |
| tab5-web-display | MIT，Arduino | 中（Arduino 工程，构建方式不同） |
| Bruce | AGPL | 高（约 2500–3000 条文案，且没有 i18n 框架） |
| OrcSDR | AGPL | 高（`ui/main.cpp` 约 2 万行） |
| Media-Player（Rust） | 待核 | 中 |
| Screen-Streamer（Rust） | 待核 | 中 |
| ADB（Rust） | 待核 | 中 |

**明确不做**：DECK//OS、M5Tab-Macintosh、NES——这三个上游没有 LICENSE，按「无 LICENSE 不公开发布」的红线排除。

---

## 六、汉化的做法（接手时需要知道）

统一流水线，工具链在 `m5stack-tab5-zh-pack\toolchain`：

```
extract_strings.py     提取界面字面量（只取真正上屏的调用上下文）
translate_qwen4.py     本地 Qwen 翻译 + 质检（占位符/转义符/数字/宽度）
apply_translations.py  按 (文件:行:列) 精确回填，位置不符整体不写
<项目>/patches.py      代码级补丁，逐条断言匹配次数，不符整体不写
<项目>/build_zh_fonts.py 生成中文字库（只含实际用到的字）
```

三条铁律：

1. **日志、NVS 键名、JSON 字段、文件路径、协议标识、命令/按键名一律不翻**——它们是数据不是文案。
2. **被用于 `strcmp`/持久化的字符串不能单独翻译**，必须和比较/序列化两边一起改，或者干脆保持英文。devos 的 `BTYPES`（JSON/Text/Form/Raw）就是这样保留的。
3. **中文 UTF-8 每字 3 字节**，写入定长缓冲区的译文要核算长度；每个项目都做过这项核查。

字体授权：字库全部来自思源黑体（Noto Sans SC Regular 2.004，SIL OFL 1.1），未使用保留字体名，OFL 全文随字形文件一起提供。这是每个仓库都检查过的合规项。

---

## 七、曾经踩过的坑（环境层面）

这些问题都已修好，但如果从零重装环境会再遇到：

1. **ESP-IDF 6.1.1 的 15 个子模块是空的**（mbedtls、lwip、wifi 等），这套环境之前其实编不了任何项目。已按锁定提交补齐。
2. **项目路径含空格编不过**：`esp_ipa` 按空格拆参数、`esp_audio_codec` 用 `"-L <dir>"` 链接写法。tab5-os 那两处改在 `managed_components/` 里（该目录被 gitignore，重装依赖会覆盖），所以改动也写进了文档。
3. **构建脚本环境**：IDF 激活脚本必须在子作用域之外 dot-source，且要先清掉 `MSYSTEM` 等变量，否则在 MSYS 环境下会拒绝激活。共用封装脚本在 `D:\Espressif\idf_build.ps1`。
4. **断电会导致组件缓存损坏**：这次断电后 espkvm-term 的组件和下载缓存有 698 个文件变成全零，表现是 CMake 报「`.component_hash` 或 `CHECKSUMS.json` 无法解析」。清掉缓存目录重下即可。
5. **GitHub 推送权限**：现有凭据没有 `workflow` 权限，所以所有仓库都删掉了 `.github/workflows/`，并在各 README 里写明差异。
6. **带子模块的仓库不要直接推**：做法是导出干净源码树、重新 `git init` 再推，子模块保留在 `.gitmodules` 里但不内联。

---

## 八、本地素材位置

```
D:\deep seek work\h2_work\
  <项目>\                 各项目源码（含汉化改动）
  <项目>\l10n\<项目>\     该项目的翻译数据、脚本、核查记录
  dist\<项目>\            发布包
  make_idf_dist.py        打包（合并整片镜像 + 校验 App 段逐字节一致 + SHA256）
  export_pub.py           导出干净源码树 + 泄漏扫描（本机路径、密钥、.bin）
  collect_licenses.py     汇总第三方组件协议，生成 Release 用声明
D:\Espressif\             构建封装脚本与日志
D:\deep seek work\m5stack-tab5-zh-pack\toolchain\  共用工具链
```

`export_pub.py` 会自动扫 `D:\deep seek work`、`C:\Users\cedarlea`、私钥头、各种 token、`192.168.x.x`，导出前建议都跑一次。

---

## 九、建议的下一步顺序

用户当前的目标只有一个：**能在 Tab5 上刷上、能跑**。所以接手后的第一优先级不是发版，是上机验证。

1. **优先用 TF 卡点选（第二·五章）**：把卡插回 Tab5，进 LOADOUT 的 SD 扫描面板，点 `zh-portable_terminal.bin`、`zh-tab5-os.bin` 就能逐一切换验证，不用连电脑、不用备份（复位即回 LOADOUT）。这是最快、最安全的验证方式。
2. 只有当机器上当前没有 LOADOUT 时，才改用 `D:\Tab5_刷机包\刷机.bat` 刷一次整片 LOADOUT（这也是唯一真机验证过的版本，出问题一定是线/驱动/串口这类环境问题）。
3. 卡内方式验完一遍后，再用 esptool 刷整片镜像复核一次，确认 factory 镜像本身也没问题（整片镜像会覆盖 NVS，能暴露「依赖旧配置才正常」这类问题）。
4. 按第四节逐项对照，把界面问题截图或描述发回，比对照英文原版判断是排版问题还是翻译问题。
5. 上机验证全部通过后再回头处理第五节：发 tab5-devos 的 Release、传 espkvm-term、补第三方声明、私有转公开。
6. 最后才推进 tab5-pc、tab5-web-display 等剩余项目。

用户的原话是「出问题严重我要交给 antigravity」，所以本文档要能独立支撑接手：环境、路径、偏移、验收点、踩过的坑都在上面。
