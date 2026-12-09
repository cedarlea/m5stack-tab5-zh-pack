# M5Stack Tab5 中文固件与汉化工具链

把 M5Stack Tab5（ESP32-P4 + ESP32-C6）的自研固件汉化为全中文，并开源这套**可以复用到其他 Tab5 项目**的自动化汉化工具链。

当前版本 **v0.2.1（工段 H0 + H1 真机验证正式版）**：两套自研固件完成全中文汉化、编译与四重验签；**LOADOUT 启动器**（LVGL 9）完成全中文汉化、真机实测通过并修复 3 个上游 Bug，在独立 Fork 与本仓同步发布正式版。

### H1：LOADOUT 启动器中文版

| 项目 | 说明 |
| --- | --- |
| 仓库 | [cedarlea/loadout-tab5-zh](https://github.com/cedarlea/loadout-tab5-zh)（Fork 自 [0day1day/loadout-tab5](https://github.com/0day1day/loadout-tab5) `2b10182`，MIT） |
| 固件 | [v1.0.0-zh2 正式版 Release](https://github.com/cedarlea/loadout-tab5-zh/releases/tag/v1.0.0-zh2)：factory 整片镜像 + App 镜像（3.55 MiB，四重验签通过，**已在 Tab5 rev v1.3 真机实测通过**） |
| 汉化范围 | 主屏 6 卡片、状态栏、锁屏/PIN、全部窗口（启动器/OTA/文件/编辑器/相机/音乐/问 AI/工具箱/设置/Wi-Fi/关于）、HAL 提示、手机网页控制台、`loadout.conf` 模板注释 |
| 实机顺带修复（上游 Bug） | ① 补齐 `WIFI_EVENT_STA_CONNECTED` 启动 DHCP + `ntp.aliyun.com` 自动校时；② 修复 RX-8130 月份寄存器偏移与出厂 `2124` 脏年份拦截；③ 消除 1000 Hz 抢锁 / 66 Hz 读 I2C / 25 Hz 扫描线 / 内部 I2C NACK 冲突，界面大幅提速流畅 |
| 翻译 | 本地 Qwen4 翻译 180 条、0 条回退；16 条人工复核覆盖；网页控制台 22 处由确定性补丁完成 |
| 字体 | Noto Sans SC 223 字子集，8 个字号，fallback 到同字号 Montserrat（SIL OFL 1.1） |
| 汉化数据 | [`l10n/loadout-tab5/`](l10n/loadout-tab5/) |

### H0：自研固件

| 固件 | 功能 | 中文 UI | 体积 | 四重验签 |
| --- | --- | --- | --- | --- |
| `01_hw_bringup_rf433_kb_cn` | 开箱硬件自检：屏幕/触控/电池/IMU/扬声器 + 70 键键盘监控 + 433MHz RMT 示波与 EV1527 收发环回 | 45 处文案 + efontCN 字体 | 1.14 MiB | 全部通过 |
| `02_rf433_studio_gateway_cn` | 433MHz 射频工作台：实时示波器、信号库存 SD、70 键命名、Wi-Fi 网页与 REST API 网关、433 实体按键触发 Webhook | 58 处文案 + 网页与 REST 状态词 | 1.76 MiB | 全部通过 |

> 验签项：magic byte `0xE9`（纯 App 镜像）、Chip ID 18（ESP32-P4）、Minimal chip revision ≤ v1.3、Checksum 与 Validation hash 均 valid、大小 < 6.87 MB（可放进 LOADOUT 的 SD 卡槽位）。

## 一、快速使用

### 1. 下载与校验
从 [Releases](../../releases) 下载两个 `.bin` 和 `SHA256SUMS.txt`，先校验：

```powershell
Get-FileHash .\01_hw_bringup_rf433_kb_cn-v0.1.0.bin -Algorithm SHA256
```

### 2. 通过 LOADOUT 的 SD 卡槽位运行（推荐，不影响底层系统）
把 `.bin` 拷到 FAT32 TF 卡根目录（或 LOADOUT 约定的固件目录），在 LOADOUT 菜单里选择即可启动。两个固件都小于 6.87 MB 槽位上限。

### 3. 直接刷入（会覆盖当前 App 分区）
```powershell
esptool --chip esp32p4 -p COM3 -b 1500000 write_flash 0x10000 .\01_hw_bringup_rf433_kb_cn-v0.1.0.bin
```
> `0x10000` 是 `default_16MB.csv` 分区表的 app 起始地址。刷前请务必备份原厂 Flash。

### 4. 02 号固件的配置
把 `custom_apps/02_rf433_studio_cn/tab5_config.example.json` 复制为 SD 卡根目录的 `tab5_config.json`，填入自己的 2.4G Wi-Fi 与可选的 `bridge_url`（接收 433 事件的 HTTP 服务）。**不要把填好密码的配置提交到任何仓库。**

## 二、界面说明

### 01_hw_bringup（硬件自检台）
- 顶栏：电量百分比/电压/电流、IMU 三轴、RF TX/RX 引脚、键盘在线状态
- 左栏：433.92MHz RMT 示波器 + 解码结果（EV1527/PT2262 编码、基础脉宽、符号数）
- 右栏：70 键键盘输入回显、最近按键事件、快捷操作提示
- 底栏：`发射 EV1527` / `回放接收` / `清除接收` / `键盘 RGB LED` / `蜂鸣测试` / `重扫键盘`

### 02_rf433_studio（射频工作台）
- 左栏：实时示波器、解码详情、信号命名输入框（70 键键盘输入，Enter 保存）
- 右栏：SD 信号库卡片（最多 32 条，分页，点按即发射；有 Webhook 联动的卡片显示 `联动:`）
- 底栏：`保存到SD` / `回放原始` / `发射测试` / `删除所选` / `< 上一页` / `下页 >`
- 网页端：浏览器打开 `http://<设备IP>/` 即为中文网关页面；REST 接口 `/api/status`、`/api/signals`、`/api/tx`

## 三、汉化工具链

本仓库的汉化不依赖手工逐条替换，而是「**抽字典 → 翻字典 → 自动质检 → 精准回填 → 编译验签**」五步流水线，大模型只翻译词条、从不改动 C/C++ 代码结构。

```text
toolchain/
├── glossary.json           # 统一术语表 + 保持英文的专有名词清单
├── extract_strings.py      # 从 M5GFX/LVGL 源码抽屏幕上显示的字面量（--config 指定文件与跳过规则）
├── dump_literals.py        # 导出全部字面量，辅助设计 extract_config 跳过规则
├── translate_qwen4.py      # 调用本地 Qwen4（OpenAI 兼容 API）批量翻译 + 质检重试
├── apply_translations.py   # 按行号列号精准回填，回填前逐条校验原文
├── code_patches.py         # 字体切换 / UTF-8 安全截断等确定性代码补丁（M5GFX 工程）
├── build_lvgl_zh_font.py   # LVGL 9 中文子集字体生成（fallback + 行高对齐 + 去本机路径）
├── loadout_patches.py      # LOADOUT 专用确定性补丁（字体替换、默认字体、网页控制台、缓冲区）
└── verify_tab5_bin.py      # esptool 四重验签 + SHA256SUMS
```

### 用法

```powershell
# 1) 抽取（--exclude 可传入人工复核后决定不翻译的条目 id）
python toolchain/extract_strings.py custom_apps/02_rf433_studio_cn l10n/02_rf433_studio_cn/strings_en.json --exclude l10n/02_rf433_studio_cn/exclude.json

# 2) 翻译 + 质检（需要本地 Qwen4 服务在 http://127.0.0.1:8080/v1）
python toolchain/translate_qwen4.py l10n/02_rf433_studio_cn/strings_en.json toolchain/glossary.json l10n/02_rf433_studio_cn/strings_zh.json

# 3) 人工复核 strings_zh.json，把修订写进 manual_overrides.json（优先生效）

# 4) 回填（原文不匹配会直接中止，不会写坏源码）
python toolchain/apply_translations.py custom_apps/02_rf433_studio_cn l10n/02_rf433_studio_cn/strings_zh.json --overrides l10n/02_rf433_studio_cn/manual_overrides.json

# 5) 编译 + 验签
cd custom_apps/02_rf433_studio_cn; pio run -e m5stack-tab5-p4
python ../../toolchain/verify_tab5_bin.py .pio/build/m5stack-tab5-p4/firmware.bin
```

### 质检规则（`translate_qwen4.py`，不通过就带着问题重试，3 轮后回退英文并记录）

| 关卡 | 检查内容 | 失败处理 |
| --- | --- | --- |
| 硬性 | printf 占位符序列完全一致（`%s %d %lu %06lX %%.2f` 等，含顺序） | 重试 |
| 硬性 | 转义符一致（`\n`、`\"`），不得出现真实换行 | 重试 |
| 硬性 | 单引号 `'`、方括号 `[]` 数量一致（这些条目是会被拼接的字符串片段） | 重试 |
| 硬性 | 数字、十六进制、引脚/协议名不得丢失 | 重试 |
| 软性 | 显示宽度 ≤ 原文 1.3 倍（汉字计 2、ASCII 计 1） | 重试，仍超宽则记录警告 |
| 回填 | 每条都校验 `(文件, 行, 列)` 处原文逐字节一致 | 任一不符则整体中止 |
| 回填 | 汉字必须在 GB2312 范围内（即 M5GFX efontCN 字库覆盖范围） | 中止并报出字符 |
| 回填 | 输出 UTF-8 无 BOM | — |

### 中文字体（M5GFX 路线）
两套固件都使用 M5GFX 内置的 `efontCN_16` / `efontCN_12`，不需要外挂字库：

```cpp
inline void fontL(M5GFX& d) { d.setFont(&fonts::efontCN_16); d.setTextSize(1); }
inline void fontM(M5GFX& d) { d.setFont(&fonts::efontCN_12); d.setTextSize(1); }
```

同时必须处理两个中文特有的坑（已在 `code_patches.py` 中固化）：
1. **UTF-8 字节截断**：原代码用 `String::substring(0, 74)` 按字节截断，会把汉字劈成半个，变成乱码或豆腐块。改用按像素宽度、按 UTF-8 字符边界回退的 `fitText()`。
2. **按钮文字居中**：原代码用 `strlen(label) * 12` 估算英文宽度，汉字宽度不同，改用 `d.textWidth(label)`。

### 中文字体（LVGL 9 路线，LOADOUT）
LVGL 内置 `lv_font_montserrat_N` 是 `const`，运行时不能挂 fallback，所以反过来做：生成只含实际用到汉字的 `lv_font_zh_N`，让它 fallback 到同字号 Montserrat，再把界面里的字体引用整体换掉。

```powershell
# 1) 抽取（LOADOUT 用 extract_config.json 指定文件与跳过规则）
python toolchain/extract_strings.py <loadout> l10n/loadout-tab5/strings_en.json --config l10n/loadout-tab5/extract_config.json --exclude l10n/loadout-tab5/exclude.json
# 2) 翻译、3) 复核、4) 回填同上；回填后生成 chars.txt
# 5) 生成字体（需要 npm 的 lv_font_conv）
python toolchain/build_lvgl_zh_font.py --chars l10n/loadout-tab5/chars.txt --font NotoSansSC-Regular.otf --lvgl-font-dir <loadout>/dependencies/lvgl/src/font --sizes 16 18 20 22 24 28 36 44 --out-dir <loadout>/app/assets
# 6) 确定性补丁（必须在回填之后）
python toolchain/loadout_patches.py <loadout>
# 7) ESP-IDF 5.4 编译 + 验签
cd <loadout>/platforms/tab5; idf.py build
python toolchain/verify_tab5_bin.py build/m5stack_tab5.bin
```

UTF-8 检查：汉字占 3 字节，所有写中文的 `snprintf` 固定缓冲区都按最坏长度核对过，刷机进度缓冲区由 40 扩到 64 字节。

## 四、仓库结构

```text
├── custom_apps/
│   ├── 01_hw_bringup_cn/        # 全中文硬件自检台（PlatformIO）
│   └── 02_rf433_studio_cn/      # 全中文射频工作台 + Wi-Fi 网关（PlatformIO）
├── l10n/
│   ├── 01_hw_bringup_cn/        # strings_en.json / strings_zh.json / 复核配置 / chars.txt
│   ├── 02_rf433_studio_cn/
│   └── loadout-tab5/            # LOADOUT 抽取配置、译文、人工复核、223 字字表
├── toolchain/                   # 可复用汉化工具链
├── THIRD_PARTY_NOTICES.md       # 第三方组件版权与协议
└── LICENSE                      # MIT
```

## 五、合规说明

- 本仓库源码只含**自研 MIT 代码与汉化数据**（`l10n/loadout-tab5` 的英文原文摘自 MIT 协议的 LOADOUT），第三方库保留原版权与协议，详见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
- 固件静态链接了 LGPL-2.1 的 Arduino-ESP32 内核，因此完整应用源码与构建配置全部公开，可自行重新编译链接。
- `.bin` 走 GitHub Releases 分发，不进 Git 历史。
- 第三方项目的汉化源码在各自独立 Fork 中按原协议发布（H1：[loadout-tab5-zh](https://github.com/cedarlea/loadout-tab5-zh)，MIT）。本仓库 Releases 同时收录其 `.bin`，并随附 MIT、OFL、RPSL 协议与第三方声明。DECK//OS、Bruce、OrcSDR 等尚未汉化的固件不收录。
- **无线电合规**：433.92 MHz 属于各国 ISM 频段，发射功率与占空比受当地法规约束（中国为 SRRC 微功率短距离设备规定）。本固件仅供自有设备调试、学习与家庭自动化使用，请勿用于干扰他人设备或超出当地限值的发射。

## 六、路线图

- [x] **H0** 工具链 + 两套自研固件全中文（v0.1.0）
- [x] **H1** LOADOUT 启动器汉化 + 实机验货与上游 Bug 修复（ESP-IDF 5.4 + LVGL 9 字体 fallback 子集，v0.2.1）
- [ ] **H2** 8 款 MIT/BSL 高频应用汉化（webradio、portable_terminal、devOS、Tab5-OS、tab5-pc、官方 Demo 等）
- [ ] **H3** AGPL/GPL 项目独立 Fork 汉化（Bruce、OrcSDR、CarPlay-Tab5）
- [ ] **H4** IDF 6.1 / Rust 小工具与上游 PR

## 七、致谢

- M5Stack 提供 Tab5 硬件、M5GFX/M5Unified 与键盘驱动（MIT）
- /efont/ The Electronic Font Open Laboratory 提供中文点阵字体
- LOADOUT 作者（0day1day）与 M5Stack 提供启动器原版；LVGL、mooncake、smooth_ui_toolkit 提供 UI 框架
- Adobe / Google 提供 Noto Sans SC（思源黑体）字体
- llama.cpp 与 Qwen 提供本地推理能力

> 本项目为社区汉化项目，与 M5Stack 官方无隶属关系。
