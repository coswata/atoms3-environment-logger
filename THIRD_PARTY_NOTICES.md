# 第三者ソフトウェアの表示

本プロジェクト全体のライセンスは BSD-3-Clause License（[LICENSE](LICENSE) 参照）。以下は第三者の該当部分の表示である。[依存版と対象ファイル](docs/libraries.md) も参照する。主要な依存については以下にライセンス本文を載せた。ビルド済みファームウェアを再配布する場合は、これに加えて LGPL 部分のソース提供など各ライセンスの条件を配布形態ごとに満たすこと（末尾の「配布時に要ること」参照）。

## atoms3r-cam-capture-timer

端末設定・Wi-Fi・OTA・送信の共通処理、投入およびビルド補助ツールのコピー・翻案元。2026-12-17 同期。

```text
BSD 3-Clause License

Copyright (c) 2026, coswata

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

```

## M5Unified と M5Unit-ENV

画面、センサーの制御に利用。SHT3X の単発測定は M5Unit-ENV の unit_SHT30 を参照。SCD4X のヘッダーには SparkFun Electronics の Paul Clark、Alex Brudner による MIT ライセンスの実装との記載がある。

```text
SPDX-FileCopyrightText: 2024 M5Stack Technology CO LTD
SPDX-License-Identifier: MIT

MIT License

Copyright (c) 2021 M5Stack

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

## Adafruit SGP30 Sensor

SGP30 の制御に利用。絶対湿度の換算は同梱例 sgp30test の Sensirion 近似式を参照。

```text
/*!
 * @file Adafruit_SGP30.cpp
 *
 * @mainpage Adafruit SGP30 gas sensor driver
 *
 * @section intro_sec Introduction
 *
 * This is the documentation for Adafruit's SGP30 driver for the
 * Arduino platform.  It is designed specifically to work with the
 * Adafruit SGP30 breakout: http://www.adafruit.com/products/3709
 *
 * These sensors use I2C to communicate, 2 pins (SCL+SDA) are required
 * to interface with the breakout.
 *
 * Adafruit invests time and resources providing this open source code,
 * please support Adafruit and open-source hardware by purchasing
 * products from Adafruit!
 *
 *
 * @section author Author
 * Written by Ladyada for Adafruit Industries.
 *
 * @section license License
 * BSD license, all text here must be included in any redistribution.
 *
 */
Software License Agreement (BSD License)

Copyright (c) 2012, Adafruit Industries
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
1. Redistributions of source code must retain the above copyright
notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
notice, this list of conditions and the following disclaimer in the
documentation and/or other materials provided with the distribution.
3. Neither the name of the copyright holders nor the
names of its contributors may be used to endorse or promote products
derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS ''AS IS'' AND ANY
EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

```

## MIT ライセンスの依存（追加分）

以下はいずれも MIT ライセンス。本文は共通で、著作権表示は各依存の LICENSE ファイルの記載どおり。

| 依存 | 固定版 | 著作権表示 |
|---|---|---|
| Adafruit BusIO | 1.17.4 | Copyright (c) 2017 Adafruit Industries |
| M5GFX | 0.3.1 | Copyright (c) 2021 M5Stack |
| M5HAL | 0.1.4 | Copyright (c) 2024 M5Stack Technology CO LTD |
| M5Utility | 0.3.2 | Copyright (c) 2024 M5Stack Technology CO LTD |
| M5UnitUnified | 0.6.3（直接指定。推移依存として 0.6.5 も解決される） | Copyright (c) 2024 M5Stack Technology CO LTD |

```text
MIT License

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

## SCD4X（SparkFun 由来の実装）

M5Unit-ENV 1.7.4 に含まれる `SCD4X.h` / `SCD4X.cpp` の冒頭には、Paul Clark と Alex Brudner（SparkFun Electronics）による実装で、「SparkFun code, firmware, and software is released under the MIT License. Please see LICENSE.md for more details.」と記載されている。パッケージ内に LICENSE.md の本文は同梱されていないため、本文は上記の MIT ライセンス本文を参照し、著作権表示はヘッダーの記載に従う。

## BME68x Sensor library

1.3.40408。M5Unit-ENV の依存として解決される（本ファームウェアは BME68x を使わない）。パッケージ同梱 LICENSE の全文。

```text
Copyright (c) 2021 Bosch Sensortec GmbH. All rights reserved.

BME68x Library
Date  : 2021/06/26
Usage : Arduino Library and example code for the BME68x family of sensors

BSD-3-Clause

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in the
    documentation and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
    contributors may be used to endorse or promote products derived from
    this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT,
STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING
IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
```

## Arduino コア for ESP32 と ESP-IDF / mbedTLS

Arduino コア（framework-arduinoespressif32 3.20009.0、espressif32@6.3.2 の解決）本体は LGPL-2.1 で、Apache License 2.0 の ESP-IDF と mbedTLS（同梱ヘッダーで Apache License 2.0 を確認）を含む。コア同梱ライブラリの一部は個別のライセンスで、本プロジェクトが使う `WiFiClientSecure` も LGPL-2.1（ソース冒頭の表示による）。LGPL-2.1 の全文はコア同梱ファイルと Free Software Foundation の公開文を参照する。

## 配布時に要ること

- ソース公開時: 上記の著作権表示とライセンス本文を同梱する。本プロジェクト自身のライセンスは未決定であり、決定するまで第三者が本プロジェクトのコードを利用する条件は定まらない。
- バイナリ（ビルド済みファームウェア）配布時: MIT / BSD の表示に加え、LGPL-2.1 の部分（WiFiClientSecure など）について、ライセンス本文の同梱と、その部分のソース提供または差し替えを可能にする方法が要る。Apache License 2.0 の部分は表示と NOTICE の保持が要る。
- ここに挙げた版は固定済みの解決版であり、依存を更新したらこの文書も合わせて見直す。
