# MiniLyrics

MiniLyrics 是网易云音乐的 Windows 原生桌面歌词小窗，通过 BetterNCM 安装。

![MiniLyrics 桌面歌词小窗](preview.png)

[下载最新版](https://github.com/shoebillback/MiniLyrics/releases/latest) · [更新记录](CHANGELOG.md)

## 功能

- 显示普通歌词、逐字歌词和翻译，支持前奏动画。逐字高亮可选整词淡入或渐变扫光，设置页可调整歌词偏移、换行动画和错峰滚动。
- 点击歌词或拖动进度条可跳转。小窗也能控制播放、暂停和切歌。按住 Shift 滚动滚轮，每格快进或快退 5 秒。
- 播放或暂停时都可滚动浏览歌词。约 4 秒无操作后，视图回到当前句。
- 拖动封面可移动小窗，拖动右下角可缩放。支持置顶和鼠标穿透，适配不同缩放比例的屏幕。
- 在右键菜单或「小窗」设置中开启「显示播放时间」，鼠标移开时显示已播放时间和总时长，移入后恢复进度条。带斜线的鼠标指针按钮可开启鼠标穿透。
- 在「小窗」中拖动「窗口不透明度」可实时预览 10%～100% 的整体不透明度。右键可开关效果，关闭后保留数值。开启鼠标穿透会自动启用此设置。未穿透时，鼠标指向小窗并按住 Ctrl 滚动，每格调整 5 个百分点。
- 显示专辑封面。默认「自动流动」让四个光斑独立变速、跨越中线并持续伸缩、旋转与弯曲，与「自然流体」共用 Reinhard 自适应曝光。「自然流体」在线性 RGB 中叠加四个光斑，使用 Reinhard 自适应曝光，每张封面计算一次曝光参数。「经典柔光」在左右两侧局部浮动，「呼吸渐变」让封面主副色缓慢明暗交替，「静态渐变」不持续运动。关闭「动态流动」后，换歌只过渡颜色和曝光，不额外扭曲背景，仍可调整换色帧率。

MiniLyrics 直接从网易云获取在线歌曲和云盘歌曲的歌词，优先使用逐字歌词。暂未接入本地导入歌曲和播客的歌词来源。

## 安装

需要 Windows 10 或 11（x64）、网易云音乐 3.x（3.1.11 起）和 BetterNCM 1.0.0 或更新版本。无需额外安装 RNPNext 或其他插件，也无需单独安装运行时。

1. 从 [GitHub Releases](https://github.com/shoebillback/MiniLyrics/releases/latest) 下载 `.plugin` 安装包。
2. 完全退出网易云音乐并关闭 MiniLyrics 小窗。升级时先移除旧安装包，再把新版放入 BetterNCM 数据目录的 `plugins` 文件夹。
3. 重启网易云，点击底部播放栏右侧音量与「更多」之间的 MiniLyrics 图标，打开或关闭小窗。

首次连接小窗时，网易云主界面会显示使用引导。插件设置页顶部可展开「操作指南与快捷键」。双击封面播放或暂停，Shift + 滚轮每格快进或快退 5 秒。开启鼠标穿透后，点击右上角指针按钮或在插件设置页点击「退出鼠标穿透」恢复操作。

## 构建

在 Windows 上安装 PowerShell 和支持 Direct3D 11、Direct2D 的 MinGW-w64 工具链，将 `g++` 加入 `PATH`，然后运行下面的命令。

```powershell
powershell -NoProfile -File .\build.ps1
```

本地安装包生成在 `dist/`，附带完整源码和许可证。构建脚本按顺序合并以下模块生成 main.js。修改对应源码后重新构建，避免直接编辑生成文件。

- core.js、player.js 负责数据规范化、播放状态和网易云接口适配。
- lyrics.js、lyric-loader.js 负责歌词解析、请求重试和缓存。
- protocol.js、favorite.js、settings-view.js 分别负责小窗通信、喜欢按钮和设置界面。
- plugin.js 管理小窗会话，连接以上模块。原生窗口与绘制源码位于 native/。

源码位于 `main` 分支。手动运行 GitHub Actions 的 `Build MiniLyrics` 并勾选 `publish` 后，工作流会把商店运行文件发布到 `plugin-release` 分支。

## 更新与反馈

播放同步使用网易云客户端的内部接口，客户端更新可能影响兼容性。反馈问题时请附上 MiniLyrics 版本、网易云音乐版本和复现步骤。 [版本记录](CHANGELOG.md) · [提交问题](https://github.com/shoebillback/MiniLyrics/issues)

## 许可证

项目采用 [GPL-3.0-or-later](LICENSE)。第三方来源与署名见 [THIRD_PARTY.md](THIRD_PARTY.md)。
