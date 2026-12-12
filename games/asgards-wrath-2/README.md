# Comfort Teleport v1.3（《阿斯加德之怒 2》 / Asgard's Wrath 2，Quest 3）

面向 Meta Quest 3 正版《阿斯加德之怒 2》（`com.Sanzaru.Wrath2`，实测 `v12.1.1689309`，Unreal Engine 4.27.2）的原生 ARM64 舒适瞬移与强制瞬转视角模组。

## 一键安装与还原（无需编译）

**前置要求**：Quest 3 已开开发者模式、已安装正版游戏并 USB 连电脑；电脑具备 Python 3、ADB、Android SDK Build-Tools（`aapt2` / `zipalign` / `apksigner`）与 Java（JDK / Android Studio JBR）。

**安装和还原前请单独备份存档。** 同签名更新优先原地安装。更换签名需要卸载，脚本会暂存外部 OBB 和 Android/data，无法保证私有存档保留。

1. 解压 `ComfortTeleport-Quest3-Wrath2-v1.3.zip`。
2. 双击 **`install.bat`**（或在 PowerShell 运行 `powershell -ExecutionPolicy Bypass -File .\install.ps1`）。
   脚本会自动备份你头显上的原版 `base.apk`，本地注入预编译好的 `libplaycore.so` 与 `libcomfort_wrath2.so` 并签名安装。
3. 非官方应用提示上选择“打开应用”。也可用下方的 `-OpenModPrompt` 从电脑选择。
4. 随时想恢复官方商店原版：双击 **`restore.bat`**。

## 从电脑测试

头显已授权 USB 调试、模组已安装时，在解压目录运行 `.\run_live_test.ps1 -Game wrath2 -Launch -OpenModPrompt -Cmd startup -TimeoutSeconds 90`。脚本核对游戏名和“打开应用 / Open App”按钮后再点击。省略 `-OpenModPrompt` 可禁用自动点击。脚本不会确认 USB 授权、选择存档或修改安全边界。

`startup` 检查模组接口和 OpenXR 焦点。进入可操作场景后，用 `-Cmd status` 读取角色状态。如果停在菜单或没有追踪，状态读取可能超时。仅在独立测试存档的普通地面上使用 `-Cmd all`，它会移动角色并尝试返回原位。

只测短距离往返时，在独立测试存档中让角色站在平地上，使用普通瞬移模式，摇杆回中。运行 `.\run_live_test.ps1 -Game wrath2 -Cmd roundtrip`。程序会模拟瞄准和松杆，实际移动角色约 1 米，尝试返回并核对两次坐标。成功时输出带有 `landed` 和 `back` 的 `[ROUNDTRIP]` 记录。没有合适落点、游戏锁定或输入中断时会停止。去程之后若中断，角色可能停在落点。测试不会代选存档。

切换移动模式或追踪中断后，先让摇杆回中。松开时如果落点和最后的有效预览相差超过 0.5 米，本次瞬移取消。

## 操作与功能

- **移动摇杆向前推住**（自动适配游戏内左/右手惯用手设置）：显示 `0.90cm` 纤细立体 3D 弧线与同心双圆环（使用逐帧自动清空的 `UWorld::LineBatcher`，零重影）；**松开回中立即瞬移**；向后拉取消。
- **楼梯 / 梯子 / 攀爬墙一键登顶**：最高支持 `+12m` 爬升 / `-12m` 下降 / `15m` 水平距离，含折返楼梯停中间平台、室内天花板防穿顶与低头瞄准吧台/桌面防误跳过滤。
- **双击移动摇杆按下（L3 / R3，0.45 秒内）**：在 **普通瞬移（绿）→ 自由瞬移 20m（青蓝）→ 原生平滑移动** 之间循环切换。
- **强制瞬转视角**：每帧锁定 `SnapTurnEnabled = true`（默认 45°，沿用游戏内有效角度），杜绝平滑转视角。
- **移动状态**　模组分别处理地面、跳跃、飞行、滑沙、攀爬、荡绳、流沙和骑乘。骑乘时按坐骑计算起点，普通模式射程至少为 20 米，传送坐骑时保留引擎碰撞检查。若上下坐骑尚未完成，或松杆时对象已变化，取消本次传送。
- **游戏锁定**　剧情根运动、教程锁、巨神形态、菜单、死亡、交互和未知移动状态会阻止瞬移。测试命令 `status` 中的 `mounted` 和 `mountReady` 分别表示游戏的骑乘标记和实际坐骑是否可用。
- **验证范围**　15 种移动状态做了模拟接口测试。游戏内 E06、E07 和 E08 检查分支选择，不强制角色进入飞行、攀爬或骑乘。实际关卡、不同坐骑和随从的表现需要分别验证。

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
