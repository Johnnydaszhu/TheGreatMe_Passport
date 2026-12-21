<p align="right">
  <a href="README.md">English</a> · <strong>简体中文</strong>
</p>

# 伟大的我 · AI Passport 与 AI Buddy

| 设备 | 下载 | 安装与使用 |
| --- | --- | --- |
| **AI Buddy X622** | [下载普通版 1.1.0 · thegreatme.xapp](https://github.com/Johnnydaszhu/TheGreatMe_Passport/releases/download/v1.1.0-ai-buddy/thegreatme.xapp) | [打开网页安装器](https://site.flashbot5.com/install) · [图文指南](ai-buddy/README.zh_CN.md) |
| **AI Passport** | [下载 0.5 固件](https://github.com/Johnnydaszhu/TheGreatMe_Passport/releases/tag/v0.5-thegreatme-passport) | [连接与按键](#连接与使用) |

## AI Buddy 快速安装

需要支持 XApp API 2.19 的 X622 和「伟大的我」6.1 或更新版本。无需编译，保留设备原系统。

1. 下载上方的 `thegreatme.xapp`，让 AI Buddy 停在时钟页，用 USB 数据线连接电脑。
2. 在电脑上打开网页安装器，选择「安装应用」，按提示连接设备，选中刚下载的 `.xapp`。请勿选择 Passport 的 `.bin` 固件。
3. 安装完成后断开网页串口，在 AI Buddy 的应用列表打开「伟大的我」。在 iPhone、iPad 或 Mac 的「伟大的我」设置里开启 **AI Buddy**，按提示配对。

## AI Passport 固件

把 AI Passport 变成「伟大的我」的随身特工终端。长按 **↑** 向总部提问，长按 **↓** 记一条日志。
主屏显示目标进度和行动指示，已经同步的定时提醒离线也能响。

[下载 0.5 固件](https://github.com/Johnnydaszhu/TheGreatMe_Passport/releases/tag/v0.5-thegreatme-passport) ·
[AI Passport 社区](https://ai-passport.folotoy.cn/plays/134/) ·
[更新记录](docs/CHANGELOG.zh_CN.md)

## 连接与使用

长按左侧键开机。在 iPhone、iPad 或 Mac 的「伟大的我」设置中开启 **AI Passport**，
按系统提示完成蓝牙配对。双击确定键，在设置页确认已连接的设备和固件版本 **0.5**，再双击返回。
语音、日志和同步需要兼容的新版 App。只有提前同步到终端的定时提醒可以离线触发。

| 操作 | 效果 |
| --- | --- |
| 主屏轻按 ↑ | 切换本周、年度和本月目标 |
| 主屏轻按 ↓ | 翻看行动指示、今天的日志和已有的今日洞察，末页再按回到第一页 |
| 长按 ↑，听到提示音后说话，松开发送 | 总部用文字和语音回复。播放时轻按 ↑ 停止，回复结束后轻按方向键返回主屏 |
| 长按 ↓，听到提示音后说话，松开保存 | 原话存进 App 的备忘，不触发总部回复。使用 6.1 时，明确说出提醒请求、事项和时间可以设置提醒 |
| 单击确定键 | 切换主题。还可以在 App 中自选屏幕颜色 |
| 双击确定键 | 进入或退出设置。设置中用 ↑ 和 ↓ 以 10% 为一步调音量，0% 静音，稍候自动保存 |

- 语音消息送达响一声，日志保存成功响两声上扬音，失败响两声下行音。重连时等录音提示再开口。
- 行动指示有内容时排在最前。当天的日志按时间倒序排列，每条一张卡。终端最多显示 32 张卡，App 保留完整原文。
- 支持此功能的 iPhone 或 iPad 可同步未来 7 天内最多 8 条定时行动提醒。到点亮屏，轻按任意正面按键收起。
  录音、播放或静音时不响。终端重启会清空排程，需要重新连接 App 同步。
- 空闲 30 秒后屏幕变暗，90 秒后关闭背光。蓝牙保持可用，按键唤醒时会直接执行操作。长按左侧键关机。

## 用一段 Prompt 完成搭建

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

## 输出与安全

- `build/FoloToy-AI-Passport-full.bin`：用于分发的已验证合并镜像。
- `build/FoloToy-AI-Passport.bin`：用于安全应用分区烧录的固件。
- 已配对的设备建议通过小程序的 Recovery 更新。通过 USB 从 `0x0` 写入合并镜像会清除蓝牙配对和本地设置。
  不要擦除整片 Flash，必须保留设备身份和永久 Recovery。

目标和洞察同步、语音识别、AI 回复和语音播放需要 iPhone、iPad 或 Mac 上的 TheGreatMe。详细的环境配置、
协议、硬件和贡献文档位于 [`docs/`](docs/)。本项目基于
[`FoloToy/ai-passport`](https://github.com/FoloToy/ai-passport)，采用
[MIT License](LICENSE)。
