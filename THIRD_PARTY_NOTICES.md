# Third-Party Notices / 第三方组件声明

本仓库原创部分（`toolchain/`、`l10n/`、`custom_apps/*/src/`、文档）采用 MIT 协议（见 `LICENSE`）。仓库源码中包含、或发布的 `.bin` 固件中静态链接了以下第三方组件，它们**保持各自原有协议**。

## 一、随源码分发的组件

| 组件 | 路径 | 版权 | 协议 |
| --- | --- | --- | --- |
| M5Tab5Keyboard 驱动 | `custom_apps/*/lib/M5Tab5Keyboard/` | Copyright (c) 2025-2026 M5Stack | MIT（全文见该目录 `LICENSE`，源文件保留 SPDX 头） |

## 二、构建时下载、链接进 `.bin` 的组件

以下组件**不在本仓库源码中**，由 PlatformIO 按 `platformio.ini` 自动下载，但会静态链接进 Releases 中的固件：

| 组件 | 版本（构建时） | 版权 | 协议 | 上游 |
| --- | --- | --- | --- | --- |
| M5GFX | 0.3.1 | Copyright (c) 2021 M5Stack | MIT | https://github.com/m5stack/M5GFX |
| M5Unified | 0.3.1 | Copyright (c) 2021 M5Stack | MIT | https://github.com/m5stack/M5Unified |
| ArduinoJson（仅 02） | 7.4.3 | Copyright © 2014-2026, Benoit BLANCHON | MIT | https://github.com/bblanchon/ArduinoJson |
| efont 中文点阵字体（经 M5GFX `efontCN_12/16` 引入） | — | (c) Copyright 2000-2001 /efont/ The Electronic Font Open Laboratory | BSD 3-Clause 风格（全文见下） | M5GFX `src/lgfx/Fonts/efont/` |
| Arduino-ESP32 内核（pioarduino 55.03.313 / Arduino-ESP32 3.3.x） | 3.3.x | Espressif Systems 及贡献者 | **LGPL-2.1-or-later** | https://github.com/espressif/arduino-esp32 |
| ESP-IDF 5.5（含 FreeRTOS、newlib 等） | 5.5.x | Espressif Systems 及各组件作者 | Apache-2.0 及各组件协议 | https://github.com/espressif/esp-idf |

### 关于 LGPL-2.1（Arduino-ESP32 内核）
Releases 中的 `.bin` 静态链接了 LGPL-2.1 的 Arduino-ESP32 内核。为满足 LGPL-2.1 第 6 条，本仓库**公开了生成这些固件的全部应用源码与构建配置**（`custom_apps/*/platformio.ini` 锁定了平台版本），任何人都可以用修改过的内核库重新编译、重新链接得到等效固件。内核源码可从上游仓库获取。

## 三、efont 字体协议全文（二进制分发必须随附）

```
(c) Copyright 2000-2001 /efont/ The Electronic Font Open Laboratory.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.
3. Neither the name of the team nor the names of its contributors
   may be used to endorse or promote products derived from this font
   without specific prior written permission.

THIS FONT IS PROVIDED BY THE TEAM AND CONTRIBUTORS ``AS IS'' AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE TEAM OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR
BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS FONT, EVEN
IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## 四、MIT 协议全文（M5GFX / M5Unified / ArduinoJson / M5Tab5Keyboard 共用）

上表各 MIT 组件的版权行如上所列，协议正文如下：

```
Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## 五、未收录的第三方固件

本仓库 **不包含、也不再分发** 任何第三方 Tab5 固件的源码或 `.bin`（如 LOADOUT、DECK//OS、Bruce、OrcSDR 等）。后续汉化的第三方项目将在各自的独立 Fork 中按原协议发布，本仓库 README 只提供链接。

## 六、商标

M5Stack、Tab5 是 M5Stack Technology Co., Ltd. 的商标。本项目为社区汉化项目，与 M5Stack 官方无隶属或背书关系。
