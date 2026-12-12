# VR Comfort Teleport

一套面向**不支持原生瞬移**的重度动作 VR 游戏的**舒适瞬移 + 强制瞬转视角（防 3D 眩晕）**模组集合，统一提供一致的左手摇杆瞬移手感、楼梯/梯子/攀爬墙一键登顶与防误触保护。

> **免责声明**：本仓库及 Releases 仅发布开源模组源码与模组自身二进制文件（`.dll` / `.so`），**不包含任何游戏原版 APK、OBB 或资产**，完全依赖玩家自行拥有的正版游戏，不做任何正版校验或权限绕过。

---

## 一、支持的游戏与快速下载

**普通玩家无需克隆本仓库，也无需安装编译工具**——直接前往 **[GitHub Releases](https://github.com/zhanghan-13/vr-comfort-teleport/releases)** 下载对应游戏的独立压缩包即可：

| 游戏 | 平台与实测版本 | 模组版本 | Release 下载包 | 安装方式 | 详细说明 |
| --- | --- | --- | --- | --- | --- |
| **《剑与魔法》**<br>*Blade & Sorcery* | Steam PCVR<br>`1.3.2` (Unity C#) | `v0.3.0` | `ComfortTeleport-BladeAndSorcery-v0.3.0.zip` | 解压后将 `ComfortTeleport/` 放入游戏 `Mods/` 目录即可 | [查看文档](games/blade-and-sorcery/README.md) |
| **《蝙蝠侠：阿卡姆之影》**<br>*Batman: Arkham Shadow* | Meta Quest 3<br>`v1.4.1-350961` (Unity IL2CPP) | `v1.3` | `ComfortTeleport-Quest3-Batman-v1.3.zip` | 先备份存档，再通过 USB 连接并运行 `install.ps1` | [查看文档](games/batman-arkham-shadow/README.md) |
| **《阿斯加德之怒 2》**<br>*Asgard's Wrath 2* | Meta Quest 3<br>`v12.1.1689309` (UE 4.27.2) | `v1.3` | `ComfortTeleport-Quest3-Wrath2-v1.3.zip` | 先备份存档，再通过 USB 连接并运行 `install.ps1` | [查看文档](games/asgards-wrath-2/README.md) |

---

## 二、普通玩家如何安装使用

### 1. 《剑与魔法》（Blade & Sorcery，PCVR）
1. 在 [Releases](https://github.com/zhanghan-13/vr-comfort-teleport/releases) 下载 `ComfortTeleport-BladeAndSorcery-v0.3.0.zip` 并解压。
2. 将解压出的 `ComfortTeleport` 文件夹复制到游戏安装目录下的：
   ```text
   <Blade & Sorcery 安装目录>\BladeAndSorcery_Data\StreamingAssets\Mods\ComfortTeleport
   ```
   （如使用脚本，也可在解压目录运行 `.\install.ps1` 自动探测 Steam 路径安装。）
3. 启动游戏即自动生效，可在游戏内 **Mod Options → Comfort Teleport** 切换模式与游泳选项。

### 2. Meta Quest 3 游戏（《蝙蝠侠：阿卡姆之影》 / 《阿斯加德之怒 2》）
由于 Quest 3 游戏本体是签名 APK，不能直接放 Mod 文件夹，Release 压缩包已内置**编译好的 `.so` 模组与一键安装器**（无需下载 Android NDK 或编译 C++）：

**安装和还原前先确认有可用的存档备份。** 换签名时需要卸载原应用。脚本会暂存外部 OBB 和 Android/data 目录，无法备份应用私有目录。没有可恢复备份时，私有存档可能丢失。

- Quest 3 已开启开发者模式、已从官方商店安装正版游戏，并用 USB 连接电脑；
- 电脑上已有 Python 3、ADB（Android Platform-Tools）、Android SDK Build-Tools（`aapt2` / `zipalign` / `apksigner`）与 Java（JDK / Android Studio JBR）。

**安装步骤**：
1. 在 [Releases](https://github.com/zhanghan-13/vr-comfort-teleport/releases) 下载对应游戏的压缩包并解压（例如 `ComfortTeleport-Quest3-Batman-v1.3.zip`）。
2. 双击解压目录里的 **`install.bat`**（或在 PowerShell 运行 `powershell -ExecutionPolicy Bypass -File .\install.ps1`）。
   脚本会备份并核对原版 `base.apk`，在电脑上打包、签名。请保留备份和本地密钥 `mod-debug.keystore`，方便同签名更新。发现 `.comfortbak` 残留时先检查上次恢复情况。
3. 如果头显显示「非官方应用 / 恢复应用」，选择「打开应用 / Open App」才会启动模组版。此提示与 USB 调试授权相互独立。
4. 双击 **`restore.bat`** 可重新安装原版 APK。

---

## 三、统一操作与防晕特性

- **左摇杆向前推住**：左手手柄指向目标位置，显示 3D 抛物线与落点圆环（**绿色**可落脚，**红色**不可落脚）。
- **松开左摇杆回中**：重新检测落点。预览或复查无效、落点偏移超过 0.5 米、瞄准时输入中断超过 0.5 秒，都会取消本次瞬移。切换平滑移动时先回中，再推杆行走。
- **瞄准时向后拉左摇杆**：取消本次瞬移；极短误碰自动忽略。
- **楼梯 / 梯子 / 攀爬墙一键登顶**：
  - 瞄准楼梯、陡坡、梯子或攀爬墙，自动沿中轴或竖井搜索顶面，**一次瞬移直接站到顶部**（Quest 3 版支持最高 +12m 爬升 / -12m 下降，内置室内天花板防穿顶与低头瞄准家具/吧台防误跳过滤）。
  - 抓墙/抓梯中途同样可以直接瞬移登顶，传送前自动干净松手。
- **三模式自由切换**：
  - **普通舒适瞬移（默认，绿色）** / **自由瞬移（青蓝色直线，默认 20m，跨沟壑与特殊地形）** / **原生平滑移动**。
  - 《剑与魔法》在游戏内 `Mod Options` 菜单切换；Quest 3 两款游戏在 **0.45 秒内双击左摇杆按下（L3）** 循环切换。
- **强制瞬转视角（Quest 3）**：屏蔽右摇杆平滑/分步过渡旋转与闪避平滑转向，锁定单帧瞬转（Snap Turn）。
- **特殊场景自动退让**：过场动画、菜单、死亡、交互、战斗连击、坐骑/流沙/巨神形态（阿斯加德之怒 2）、钩爪/滑翔/倒挂/蹲伏通风管道（蝙蝠侠）、游泳（剑与魔法）均已专项适配。

---

## 四、仓库目录结构

```text
vr-comfort-teleport/
├── games/
│   ├── blade-and-sorcery/        # 《剑与魔法》PCVR Unity C# 模组（源码、安装脚本与测试）
│   ├── batman-arkham-shadow/     # 《蝙蝠侠：阿卡姆之影》Quest 3 ARM64 原生模组
│   └── asgards-wrath-2/          # 《阿斯加德之怒 2》Quest 3 ARM64 原生模组
├── quest-common/                 # Quest 3 共用 ARM64 Hook、输入状态机与 3D 地形/登顶算法
├── tools/                        # Quest 3 安装、编译、打包与游戏内测试脚本
└── tests/                        # Android ARM64、动态链接与模拟 ADB 故障测试
```

---

## 五、开发者从源码构建

- **《剑与魔法》（PCVR）**：在 `games/blade-and-sorcery/` 下运行 `.\build.ps1 -Tests`（自动查找 Steam 游戏目录与 Roslyn `csc.exe`，或通过 `-GameDir` / `-CompilerPath` 指定）。
- **Quest 3 两款游戏**：准备 Android NDK r27c（放在 `tools/ndk/android-ndk-r27c` 或通过 `$env:ANDROID_NDK_CLANG` 指定），运行 `.\tools\build_quest.ps1` 编译 `.so`；运行 `.\tools\package_releases.ps1` 生成各游戏独立的 Release 分发包。

## 六、从电脑验证当前源码

**PCVR**　先启动 Steam 和 SteamVR，连接 PICO Connect 等串流软件。安装当前构建后，运行 [Arena 沙盒测试](games/blade-and-sorcery/README.md#开发与验证)。测试使用实际场景、碰撞和角色传送接口，摇杆与指向由脚本提供。日志单独记录头显、佩戴状态和左手设备。

**Quest 3**　先完成[这台电脑的 USB 调试授权](https://developers.meta.com/vr/documentation/unity/ts-adb/)，并安装目标模组。多台设备同时在线时加 `-Device <序列号>`。一次只运行一款游戏。

```powershell
.\tools\run_live_test.ps1 -Game batman -Launch -OpenModPrompt -Cmd startup -TimeoutSeconds 90
.\tools\run_live_test.ps1 -Game wrath2 -Launch -OpenModPrompt -Cmd startup -TimeoutSeconds 90
```

- `-OpenModPrompt` 可选。脚本唤醒头显，核对系统窗口、游戏名、按钮文字和位置后，只选择“打开应用 / Open App”。省略该选项时不点击任何按钮。它不会处理 USB 授权、恢复应用、边界、安全提示或存档选择。
- `-Cmd startup` 检查当前进程的模组接口和 OpenXR 焦点，不移动角色。在游戏中进入可操作场景后，用 `-Cmd status` 读取角色状态。启动成功后仍可能处于菜单、加载、追踪丢失或剧情锁定状态。
- 头显摘下后可能休眠。可在 [Meta VR Developer Hub](https://developers.meta.com/vr/documentation/unity/ts-mqdh-basic-usage/) 调试期间临时关闭 Proximity Sensor，结束后恢复。此设置不能提供有效的头显和手柄追踪。

进入独立测试存档的平地后，先让角色站定，使用普通瞬移模式，将摇杆回中。按当前游戏选择一条命令，**角色会移动**。

```powershell
.\tools\run_live_test.ps1 -Game batman -Cmd roundtrip
.\tools\run_live_test.ps1 -Game wrath2 -Cmd roundtrip
```

脚本只在当前游戏有焦点、进程未变并收到有效角色状态时请求一次往返。模组发出的请求编号 2 秒后过期。旧版模组没有这个编号，脚本会停止。测试使用模拟的摇杆和指向，检查实际场景碰撞并调用游戏传送接口。它只选 0.65 至 1.35 米内、高差不超过 8 厘米的落点。电脑再用游戏报告的起点、目标、落点和回程坐标复算误差。去程误差上限为 20 厘米，回程为 15 厘米。

遇到角色变化、移动输入、长时间中断或回程受阻时测试会停止。如果去程已执行，角色可能留在落点。请检查当前位置。需要完整游戏内测试时可另行执行 `-Cmd all`，它也会移动角色。脚本默认不截图，显式加 `-Screenshot` 才会保存画面，可能包含透视环境。绘制成功只说明引擎提交了绘制请求，无法据此判断玩家双眼所见。

无需设备即可运行 `.\tests\test_quest_tools.ps1` 检查安装失败回滚、系统弹窗识别及命令超时等情况。连接 Android ARM64 设备并配置 NDK 后，运行 `.\tests\run_quest_checks.ps1`，验证输入、碰撞、瞬移、攀爬、滑翔和骑乘。后两组测试调用模组的传送函数，用模拟的 Unity 和 UE4 接口检查目标、动作顺序和失败处理。两款游戏均装有模组时，加 `-CheckInstalled` 可检验已安装库。这些测试不加载存档。
