# LiquidGlass Monitor

仿 iOS 液态玻璃效果的 **Windows 桌面实时系统监控悬浮窗**。  
底层实时液态玻璃折射着色器、DXGI 桌面复制与物理果冻设计参考自 [iLyktop/ClassIsland-LiquidGlass](https://github.com/iLyktop/ClassIsland-LiquidGlass)。

## 主要特性

- **实时液态玻璃折射**：基于 DXGI 桌面硬件复制（自动回退 BitBlt / 壁纸）与 SkSL 实时色散、斜角折射、磨砂与波纹着色器。
- **自适应背景配色**：实时采样浮窗下方桌面/窗口的亮度与主色调，支持「色彩融合自适应」「纯净自适应」「深色玻璃」「浅色玻璃」，自动平滑切换深黑 / 亮白文字。
- **Q 弹拖动物理**：自研二维阻尼弹簧物理引擎，拖动时随速度产生面积守恒拉伸、惯性倾斜、剪切形变与动态折射增强，松手与贴边时拥有自然回弹。
- **桌面靠边自动隐藏**：拖动到屏幕上下左右边缘自动磁吸；离开后丝滑缩进边缘仅保留微光提示条，鼠标移回边缘光条即刻滑出。
- **5 种可切换形态**：
  1. 灵动卡片 (`Card`) — 双列圆角卡片 + 实时小波形图
  2. 悬浮水滴球 (`Orb`) — 圆形液态球 + 双圈进度环，单击中心切换主指标
  3. 侧边胶囊 (`VerticalDock`) — 竖向细条，适合贴边停靠
  4. 精致迷你块 (`Compact`) — 超紧凑双列数值徽章
  5. 波形监控板 (`Dashboard`) — 宽幅大波形走势面板
- **丰富的监控项 & 自定义添加**：
  - 内置：CPU、GPU（NVIDIA NVML + Windows PDH 双引擎）、显存、内存、上下行网速、磁盘读写、磁盘空间、GPU 温度、网络延迟、电池、时钟、运行时长。
  - 自定义添加：自定义 Ping 主机/IP、自定义盘符、自定义 Windows 性能计数器 (PDH)、自定义 CMD 命令输出。
- **灵活调节**：支持 `Ctrl + 鼠标滚轮` 快捷缩放、右下角拖拽手柄调节、鼠标穿透锁定、始终置顶、开机自启动以及系统托盘快捷菜单。

## 快速使用

1. 前往本仓库 **Releases** 下载 `LiquidGlassMonitor-v1.0.0-win-x64.zip`。
2. 解压后直接双击 `LiquidGlassMonitor.exe` 即可运行（已内置 .NET 8 运行时，无需额外安装依赖）。
3. 右键悬浮窗或点击系统托盘图标打开「设置与自定义指标」。
4. 配置文件位于 `%AppData%\LiquidGlassMonitor\settings.json`。

## 本地构建与测试

```bash
dotnet test
dotnet publish src/LiquidGlassMonitor/LiquidGlassMonitor.csproj \
  -c Release -r win-x64 --self-contained true \
  -p:PublishSingleFile=true \
  -p:IncludeNativeLibrariesForSelfExtract=true \
  -p:EnableCompressionInSingleFile=true \
  -o dist/win-x64-publish
```
