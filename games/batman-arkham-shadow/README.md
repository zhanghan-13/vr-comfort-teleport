# Comfort Teleport v1.3（《蝙蝠侠：阿卡姆之影》 / Batman: Arkham Shadow，Quest 3）

面向 Meta Quest 3 正版《蝙蝠侠：阿卡姆之影》（`com.camouflaj.manta`，实测 `v1.4.1-350961`，Unity 2022.3.45f1 IL2CPP）的原生 ARM64 舒适瞬移与强制瞬转视角模组。

## 一键安装与还原（无需编译）

**前置要求**：Quest 3 已开开发者模式、已安装正版游戏并 USB 连电脑；电脑具备 Python 3、ADB、Android SDK Build-Tools（`zipalign` / `apksigner`）与 Java（JDK / Android Studio JBR）。

1. 解压 `ComfortTeleport-Quest3-Batman-v1.3.zip`。
2. 双击 **`install.bat`**（或在 PowerShell 运行 `powershell -ExecutionPolicy Bypass -File .\install.ps1`）。
   脚本会自动备份你头显上的原版 `base.apk`，本地注入预编译好的 `libmain.so` 与 `libcomfort_batman.so` 并签名安装，**完整保留 18GB OBB 与全部存档**。
3. 首次在 Quest 3 打开游戏时，系统弹窗请点 **「打开应用 / Open App」**（不要点“恢复应用”）。
4. 随时想恢复官方商店原版：双击 **`restore.bat`**。

## 操作与功能

- **左摇杆向前推住**：左手手柄指向目标，出现绿色/红色立体 3D 弧线与同心双圆环；**松开回中立即瞬移**；向后拉取消。
- **楼梯 / 梯子 / 攀爬墙一键登顶**：最高支持 `+12m` 爬升 / `-12m` 下降 / `15m` 水平距离，含室内天花板防穿顶与低头瞄准家具防误跳过滤；攀爬中途可直接瞬移登顶并自动调用 `ClimbMovement.EndHold` 松手。
- **双击左摇杆按下（L3，0.45 秒内）**：在 **普通瞬移（绿）→ 自由瞬移 20m（青蓝）→ 原生平滑移动** 之间循环切换（左手震动反馈）。
- **强制瞬转视角**：锁定 `TurnMethod = Snap`，屏蔽 `Step` / `Smooth` 过渡并清零闪避平滑旋转时长（转向角度沿用游戏内设置）。
- **全角色与全状态适配**：覆盖 `BatPawn` / `BrucePawn` / `MatchesPawn` 三形态；蹲伏钻通风管道自动按实际眼高（最低 `0.70m`）放行；战斗连击、钩爪、滑翔、坐姿过场、倒挂石像鬼与 `IsMovementChangeBlocked` 锁自动退让不打断。

## 可选配置文件（无需重装）

在 `/sdcard/Android/data/com.camouflaj.manta/files/comfort_teleport.ini` 放置配置（下次启动生效）：

```ini
force_snap_turn=1
max_range=15.0
max_rise=12.0
max_drop=12.0
free_distance=20.0
mode=0
```
