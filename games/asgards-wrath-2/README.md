# Comfort Teleport v1.3（《阿斯加德之怒 2》 / Asgard's Wrath 2，Quest 3）

面向 Meta Quest 3 正版《阿斯加德之怒 2》（`com.Sanzaru.Wrath2`，实测 `v12.1.1689309`，Unreal Engine 4.27.2）的原生 ARM64 舒适瞬移与强制瞬转视角模组。

## 一键安装与还原（无需编译）

**前置要求**：Quest 3 已开开发者模式、已安装正版游戏并 USB 连电脑；电脑具备 Python 3、ADB、Android SDK Build-Tools（`zipalign` / `apksigner`）与 Java（JDK / Android Studio JBR）。

1. 解压 `ComfortTeleport-Quest3-Wrath2-v1.3.zip`。
2. 双击 **`install.bat`**（或在 PowerShell 运行 `powershell -ExecutionPolicy Bypass -File .\install.ps1`）。
   脚本会自动备份你头显上的原版 `base.apk`，本地注入预编译好的 `libplaycore.so` 与 `libcomfort_wrath2.so` 并签名安装，**完整保留 32GB OBB 与全部存档**。
3. 首次在 Quest 3 打开游戏时，系统弹窗请点 **「打开应用 / Open App」**（不要点“恢复应用”）。
4. 随时想恢复官方商店原版：双击 **`restore.bat`**。

## 操作与功能

- **移动摇杆向前推住**（自动适配游戏内左/右手惯用手设置）：显示 `0.90cm` 纤细立体 3D 弧线与同心双圆环（使用逐帧自动清空的 `UWorld::LineBatcher`，零重影）；**松开回中立即瞬移**；向后拉取消。
- **楼梯 / 梯子 / 攀爬墙一键登顶**：最高支持 `+12m` 爬升 / `-12m` 下降 / `15m` 水平距离，含折返楼梯停中间平台、室内天花板防穿顶与低头瞄准吧台/桌面防误跳过滤。
- **双击移动摇杆按下（L3 / R3，0.45 秒内）**：在 **普通瞬移（绿）→ 自由瞬移 20m（青蓝）→ 原生平滑移动** 之间循环切换。
- **强制瞬转视角**：每帧锁定 `SnapTurnEnabled = true`（默认 45°，沿用游戏内有效角度），杜绝平滑转视角。
- **全 15 种 `EMoveMode` 适配**：
  - 支持坐骑联动传送（自动忽略坐骑碰撞并放大射程至 20m）、沙漠流沙调用 `ExitHazard` 一键脱困、攀爬/滑沙/荡绳/抓钩/悬空一键脱困；
  - 剧情根运动、教程弹窗锁（`MM_None`）、巨神形态（`SpectralGod` / 非凡人尺度）、菜单、死亡与交互自动退让。

## 可选配置文件（无需重装）

在 `/sdcard/Android/data/com.Sanzaru.Wrath2/files/comfort_teleport.ini` 放置配置（下次启动生效）：

```ini
force_snap_turn=1
snap_turn_angle=45
max_range=15.0
max_rise=12.0
max_drop=12.0
free_distance=20.0
mode=0
```
