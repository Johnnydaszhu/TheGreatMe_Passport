<p align="right">
  <a href="README.md">English</a> · <strong>简体中文</strong>
</p>

# AI Buddy X622 上的伟大的我

用 240 × 240 小屏查看目标，和 AI 总部对话，或随手记一条日志。需要支持 XApp API 2.19 的 X622，以及 iPhone、iPad 或 Mac 上的「伟大的我」6.1 或更新版本。设备界面为简体中文。

用示例内容运行包内 WASM 得到的画面，从左到右为目标、展开详情和设置。

![目标](../docs/assets/ai-buddy/directive.png) ![目标详情](../docs/assets/ai-buddy/goal-detail.png) ![设置](../docs/assets/ai-buddy/settings.png)

## 安装和连接

1. [直接下载普通版 1.1.0（thegreatme.xapp）](https://github.com/Johnnydaszhu/TheGreatMe_Passport/releases/download/v1.1.0-ai-buddy/thegreatme.xapp)。无需编译或解压。若打开[发布页](https://github.com/Johnnydaszhu/TheGreatMe_Passport/releases/tag/v1.1.0-ai-buddy)，请选择 `.xapp` 附件。请勿在 AI Buddy 上使用 Passport 固件或恢复流程。
2. 让设备停在时钟页，用 USB 数据线连接电脑。打开[厂商网页安装器](https://site.flashbot5.com/install)，选择「安装应用」，连接设备并选择刚下载的 `thegreatme.xapp`。按提示登录，安装器可能会在你的账号下保留安装包。
3. 断开网页串口，在设备应用列表打开「伟大的我」。在手机、平板或 Mac 上进入「伟大的我」设置并开启 **AI Buddy**。一次启用一台配件。蓝牙名称以 **TGMe** 开头，按提示输入设备显示的配对码。未连接时可按圆键重试。

## 按键

| 按键 | 操作 |
| --- | --- |
| 轻按上键或下键 | 选中目标卡或活动卡。继续轻按可切换目标周期，或浏览行动指示、日志和洞察。 |
| 轻按正面圆键 | 展开或收起当前卡片。展开时用上、下键翻看。 |
| 长按上键 | 看到「正在录音」再说话，松开发给总部。可看文字或听播报。 |
| 长按下键 | 说完松开，保存日志。查看保存回执，若没收到，先在 App 中核对再决定是否重试。 |
| 录音或播报时按圆键 | 取消录音或停止播报。停止播报后保留回复文字，再按一次回到主页。 |
| 长按圆键 0.6 秒 | 进入或退出设置。上、下键调整音量，轻按圆键切换四种主题。 |
| 轻按左侧键 | 退出应用并释放蓝牙。 |

启动时依次查找本周、本月、年度目标，显示第一个有内容的周期。设备只显示摘要，完整记录由配套 App 保存，语音处理和明确要求设置的提醒也由 App 处理。只有长按实体键才会开始录音。XApp 只在设备上保存主题和音量。Buddy 暂不支持主机抢占、主机配色同步和离线响铃。

## 构建和测试

以下步骤仅供开发者使用。

准备 Python 3.10+、Pillow、fontTools、Node.js 18+ 和 C11 编译器。单独检出[指定版本的 XApp SDK](https://github.com/LightningFive/five-robot-app-docs/tree/sdk-2026.12.04.1)，在本仓库根目录执行以下命令。首次构建会下载 SDK 工具和启动器字体，缓存齐全后可加 `--offline`。

```sh
python3 -m pip install Pillow fonttools
python3 ai-buddy/build.py /path/to/five-robot-app-docs
```

安装文件为 `build/ai-buddy/thegreatme.xapp`。构建会运行 C 主机测试，并通过模拟设备接口执行包内 WASM。配对、重连、录音、扬声器播放、日志回执和退出仍需在真机上分别验收。

[点阵字体](../assets/fonts/README.zh_CN.md)遵循 SIL 开放字体许可。SDK 在构建时提供补字字体及许可。SDK 的按键辅助代码 `product_input.h` 采用 CC0-1.0。
