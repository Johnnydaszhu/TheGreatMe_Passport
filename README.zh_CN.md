<p align="right">
  <a href="README.md">English</a> · <strong>简体中文</strong>
</p>

# TheGreatMe Passport

把 ESP32 语音设备变成「伟大的我」随身终端。查看目标和今日洞察，随手记一条日志，或向总部提问。
iPhone、iPad 或 Mac 上的 App 通过蓝牙同步内容，负责语音识别和 AI 回复。

## 选择设备

| 硬件 | 工程 | 进度 |
| --- | --- | --- |
| FoloToy AI Passport | [ESP32-C3](#folotoy-ai-passport) | 原版固件，保留蓝牙 Recovery |
| M5Stack StopWatch | [ESP32-S3 圆屏版](boards/m5stack/README.zh_CN.md) | 实验版，待真机验证 |
| M5Stack CoreS3 和 CoreS3-SE | [ESP32-S3 横屏版](boards/m5stack/README.zh_CN.md) | 实验版，待真机验证 |

![StopWatch 离屏预览，使用示例数据](assets/images/m5stack-stopwatch.png)

**刷机前请选对型号。** StopWatch 和 CoreS3 的内存配置不同，分别按 [M5Stack 指南](boards/m5stack/README.zh_CN.md)
编译。下面的步骤仅适用于 FoloToy。

## FoloToy AI Passport

![AI Passport 终端按键说明](assets/images/thegreatme-passport-terminal-callouts-zh-cn-16x9.png)

### 用一段 Prompt 完成搭建

复制下面整段内容，发送给 Codex、Claude Code、Cursor 或其他 coding agent：

```text
请帮我自动搭建并编译 TheGreatMe Passport：
https://github.com/Johnnydaszhu/TheGreatMe_Passport

请自主完成任务，仅在环境确实要求授权时向我申请权限。

1. 克隆仓库，然后先阅读 AGENTS.md、docs/development/environment-setup.md 和
   docs/development/build-and-test.md，再进行任何修改。
2. 必须使用 ESP-IDF v5.5.3 和 esp32c3 target。优先复用版本匹配的本地环境；如需安装，
   请与其他版本并存，不要替换现有版本。
3. 运行 ./tools/validate.sh，只修复通过环境配置或编译门禁所必需的问题。
4. 如果已连接 FoloToy AI Passport，请自动识别真实串口，仅把
   build/FoloToy-AI-Passport.bin 写入 0x10000，并校验烧录摘要。禁止擦除整片 Flash，
   禁止覆盖 0x356000 的 cardid 和 0x700000 的 Recovery。
5. 分别汇报 Build、Host tests、Device tests 和 Unverified，并告诉我两个固件文件的路径。

除非我明确要求，否则不要改变产品功能，不要 git commit，也不要 push。
```

### 日常操作

- 长按左侧按键开机或关机。
- 空闲 30 秒后屏幕变暗，90 秒后关闭背光，蓝牙保持可用。长按 ↑ 或 ↓ 可直接开始录音，
  点按方向键则同时亮屏并切换目标或日志。
- 长按**上键**与总部对话；总部语音播放时短按上键可立即停止。
- 长按 **↓** 记录日志，原话进入备忘，不触发总部回复。使用 App 6.1 或更新版本时，
  明确说出提醒请求、事项和时间可以设置提醒。旧版 App 只存日志。
- 主屏单击 **↑** 循环切换年度、月度和本周目标。
- 主屏单击 **↓** 翻阅今日洞察，末页再按一次回到首页。当天用下键记录的日志按时间倒序显示，
  每条日志只占一张卡，开头标明时间。手机或 Mac 在本地精简口头语和重复短句，省略处标「…」。
  App 已生成的今日洞察排在日志后面。设备最多显示 32 张卡，完整日志保留在 App 里。
  日志和洞察需配合新版「伟大的我」。
- 短按**确定键**切换主题；双击确定键才进入设置页面。也可以在 TheGreatMe 设置中自选
  屏幕颜色。
- 在设置页，短按**上键/下键**增减音量，每次 10%（0% 为静音）；短按**确定键**切换主题，
  双击**确定键**返回。调整后稍候即自动保存，重启后回复语音和录音提示音都沿用该音量。

### 输出与安全

- `build/FoloToy-AI-Passport-full.bin`：用于分发的已验证合并镜像。
- `build/FoloToy-AI-Passport.bin`：用于安全应用分区烧录的固件。
- 不要擦除已经配置的 Passport，必须保留设备身份和永久 Recovery。

目标和洞察同步、语音识别、AI 回复和语音播放需要 iPhone、iPad 或 Mac 上的 TheGreatMe。详细的环境配置、
协议、硬件和贡献文档位于 [`docs/`](docs/)。本项目基于
[`FoloToy/ai-passport`](https://github.com/FoloToy/ai-passport)，采用
[MIT License](LICENSE)。
