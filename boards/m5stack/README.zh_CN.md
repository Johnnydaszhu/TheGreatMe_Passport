<p align="right">
  <strong>简体中文</strong> · <a href="README.md">English</a>
</p>

# 在 M5Stack 上使用伟大的我

**实验版。** 这个 ESP-IDF 工程为 ESP32-S3 生成两套镜像。下图用终端的 LVGL 界面代码、
内置字库和示例记录离屏渲染。各型号的配对、声音、触控和电源管理仍需真机验证。

| 设备 | 屏幕 | 编译选项 | PSRAM |
| --- | --- | --- | --- |
| [StopWatch C152](https://docs.m5stack.com/zh_CN/core/StopWatch) | 466 × 466 圆形 AMOLED | `StopWatch` | 八线 |
| [CoreS3 K128](https://docs.m5stack.com/zh_CN/core/CoreS3) | 320 × 240 横屏 | `CoreS3` | 四线 |
| [CoreS3-SE](https://docs.m5stack.com/zh_CN/core/CoreS3-SE) | 320 × 240 横屏 | `CoreS3` | 四线 |

三款设备都有 16 MB Flash 和 8 MB PSRAM。系统先初始化内存，再识别板卡，所以刷机前就要选对型号。
原版 [FoloToy AI Passport](../../README.zh_CN.md) 使用独立的 ESP32-C3 工程。

![StopWatch 的目标页、语音日志和数码绿主题](../../assets/images/m5stack-stopwatch.png)

![CoreS3 的目标页、对话录音和设置](../../assets/images/m5stack-cores3.png)

## 编译

使用已安装 `esp32s3` 工具链的 ESP-IDF v5.5.3。如果本机只有 C3 工具链，在 ESP-IDF 目录执行
`./install.sh esp32c3,esp32s3`，再在编译终端用 `source` 加载该目录的 `export.sh`。
在本仓库根目录执行以下命令，可运行主机测试并编译两套固件。

```bash
./tools/validate.sh --static
./tools/validate.sh --m5stack
```

只编译一个型号时，进入 `boards/m5stack`，任选对应的一行。

```bash
idf.py -B build/StopWatch -D PASSPORT_BOARD=StopWatch build
idf.py -B build/CoreS3 -D PASSPORT_BOARD=CoreS3 build
```

应用文件为 `build/StopWatch/TheGreatMe-StopWatch.bin` 和 `build/CoreS3/TheGreatMe-CoreS3.bin`。
各自目录里还有配套的引导程序、分区表和 `flash_args`，请成套使用。

## 安装到开发设备

先备份需要保留的出厂固件和数据，核实机型及串口。刷机将替换目标板的引导程序、分区表和应用。
在 `boards/m5stack` 目录中，将 `PORT` 替换为实际的 USB 串口，**只执行对应型号的一行**。

```bash
idf.py -B build/StopWatch -D PASSPORT_BOARD=StopWatch -p PORT flash monitor
idf.py -B build/CoreS3 -D PASSPORT_BOARD=CoreS3 -p PORT flash monitor
```

禁止把应用文件直接写到地址零。M5Stack 镜像不能用于 FoloToy 的小程序或 Recovery。
不要在这些设备上刷入仓库根目录生成的 C3 固件，也不要整片擦除。

## 使用终端

在 iPhone、iPad 或 Mac 的「伟大的我」中开启 AI Passport 联动。终端沿用原版的蓝牙服务 `A2B0`。
语音识别、AI 回复和同步由 App 处理，终端上无需填写 Wi-Fi 密码或 API 密钥。

| 操作 | 点按 | 长按 0.6 秒 |
| --- | --- | --- |
| A（StopWatch 黄键） | 切换目标、停止播放或从对话返回 | 与总部对话 |
| B（StopWatch 蓝键） | 翻阅洞察或从对话返回 | 只记录日志，AI 不回复 |

两种布局都可以直接点按或长按屏幕按钮。听到提示音后再说话，松开发送。
在设置里点主题名称换色，用 +/− 调音量，点「返回」退出。
圆屏外圈显示目标进度，能读取电量时会在顶部显示百分比。

## 真机验收

逐一检查冷启动、圆边文字、触控位置、完整录音和回复、日志回执、静音、停止播放、息屏唤醒，
以及两端重启后的加密重连。记录板卡型号与硬件版本，分别检查各型号的麦克风增益和扬声器失真。

移植其他板卡前，先确认 Flash 与内存模式、显示与触控驱动、各路供电、麦克风和功放支持。
把板级差异放在 [BSP](../../components/bsp/src/bsp_m5stack.cpp)，
复用 [main](../../main/) 中的终端、加密连接、主机选择和 ADPCM 编解码。
新增布局或手势时补充[主机测试](../../tests/test_passport_touch.c)。
