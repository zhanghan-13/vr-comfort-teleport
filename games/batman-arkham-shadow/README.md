# Comfort Teleport v1.3（《蝙蝠侠：阿卡姆之影》 / Batman: Arkham Shadow，Quest 3）

面向 Meta Quest 3 正版《蝙蝠侠：阿卡姆之影》（`com.camouflaj.manta`，实测 `v1.4.1-350961`，Unity 2022.3.45f1 IL2CPP）的原生 ARM64 舒适瞬移与强制瞬转视角模组。

## 一键安装与还原（无需编译）

**前置要求**：Quest 3 已开开发者模式、已安装正版游戏并 USB 连电脑；电脑具备 Python 3、ADB、Android SDK Build-Tools（`aapt2` / `zipalign` / `apksigner`）与 Java（JDK / Android Studio JBR）。

**安装和还原前请单独备份存档。** 同签名更新优先原地安装。更换签名需要卸载，脚本会暂存外部 OBB 和 Android/data，无法保证私有存档保留。

1. 解压 `ComfortTeleport-Quest3-Batman-v1.3.zip`。
2. 双击 **`install.bat`**（或在 PowerShell 运行 `powershell -ExecutionPolicy Bypass -File .\install.ps1`）。
   脚本会自动备份你头显上的原版 `base.apk`，本地注入预编译好的 `libmain.so` 与 `libcomfort_batman.so` 并签名安装。
3. 非官方应用提示上选择“打开应用”。也可用下方的 `-OpenModPrompt` 从电脑选择。
4. 随时想恢复官方商店原版：双击 **`restore.bat`**。

## 从电脑测试

头显已授权 USB 调试、模组已安装时，在解压目录运行 `.\run_live_test.ps1 -Game batman -Launch -OpenModPrompt -Cmd startup -TimeoutSeconds 90`。脚本核对游戏名和“打开应用 / Open App”按钮后再点击。省略 `-OpenModPrompt` 可禁用自动点击。脚本不会确认 USB 授权、选择存档或修改安全边界。

`startup` 检查模组接口和 OpenXR 焦点。进入可操作场景后，用 `-Cmd status` 读取角色状态。如果停在菜单或没有追踪，状态读取可能超时。仅在独立测试存档的普通地面上使用 `-Cmd all`，它会移动角色并尝试返回原位。

只测短距离往返时，在独立测试存档中让角色站在平地上，使用普通瞬移模式，摇杆回中。运行 `.\run_live_test.ps1 -Game batman -Cmd roundtrip`。程序会模拟瞄准和松杆，实际移动角色约 1 米，尝试返回并核对两次坐标。成功时输出带有 `landed` 和 `back` 的 `[ROUNDTRIP]` 记录。没有合适落点、游戏锁定或输入中断时会停止。去程之后若中断，角色可能停在落点。测试不会代选存档。

切换移动模式或追踪中断后，先让摇杆回中。松开时如果落点和最后的有效预览相差超过 0.5 米，本次瞬移取消。

## 操作与功能

- **左摇杆向前推住**：左手手柄指向目标，出现绿色/红色立体 3D 弧线与同心双圆环；**松开回中立即瞬移**；向后拉取消。
- **楼梯 / 梯子 / 攀爬墙一键登顶**：最高支持 `+12m` 爬升 / `-12m` 下降 / `15m` 水平距离，含室内天花板防穿顶与低头瞄准家具防误跳过滤；攀爬中途可直接瞬移登顶并自动调用 `ClimbMovement.EndHold` 松手。
- **双击左摇杆按下（L3，0.45 秒内）**：在 **普通瞬移（绿）→ 自由瞬移 20m（青蓝）→ 原生平滑移动** 之间循环切换（左手震动反馈）。
- **强制瞬转视角**：锁定 `TurnMethod = Snap`，屏蔽 `Step` / `Smooth` 过渡并清零闪避平滑旋转时长（转向角度沿用游戏内设置）。
- **滑翔与攀爬**　普通滑翔（`GlideMovement`）可以瞄准落地。攀爬时先检查落点和恢复普通移动所需的接口，再释放双手。滑翔攻击、强制转向、战斗连击、钩爪、坐姿过场、倒挂和游戏锁定时不打断动作。该逻辑已用模拟接口验证，具体关卡仍需实测。

若启动时提示资源存储空间不足，但头显有充足空间，请先保留 `Profiles` 的完整副本。卸载后直接移回旧的 Android/data 目录，可能导致 Unity 和存档目录仍属于旧的应用用户。请先核对目录所有者，避免清除应用数据。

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
