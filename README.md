# VR Comfort Teleport

一套面向**不支持原生瞬移**的重度动作 VR 游戏的**舒适瞬移 + 强制瞬转视角（防 3D 眩晕）**模组集合，统一提供一致的左手摇杆瞬移手感、楼梯/梯子/攀爬墙一键登顶与防误触保护。

> **免责声明**：本仓库及 Releases 仅发布开源模组源码与模组自身二进制文件（`.dll` / `.so`），**不包含任何游戏原版 APK、OBB 或资产**，完全依赖玩家自行拥有的正版游戏，不做任何正版校验或权限绕过。

---

## 一、支持的游戏与快速下载

**普通玩家无需克隆本仓库，也无需安装编译工具**——直接前往 **[GitHub Releases](https://github.com/zhanghan-13/vr-comfort-teleport/releases)** 下载对应游戏的独立压缩包即可：

| 游戏 | 平台与实测版本 | 模组版本 | Release 下载包 | 安装方式 | 详细说明 |
| --- | --- | --- | --- | --- | --- |
| **《剑与魔法》**<br>*Blade & Sorcery* | Steam PCVR<br>`1.3.2` (Unity C#) | `v0.3.0` | `ComfortTeleport-BladeAndSorcery-v0.3.0.zip` | 解压后将 `ComfortTeleport/` 放入游戏 `Mods/` 目录即可 | [查看文档](games/blade-and-sorcery/README.md) |
| **《蝙蝠侠：阿卡姆之影》**<br>*Batman: Arkham Shadow* | Meta Quest 3<br>`v1.4.1-350961` (Unity IL2CPP) | `v1.3` | `ComfortTeleport-Quest3-Batman-v1.3.zip` | USB 连接 Quest 3，解压后运行 `install.ps1` 一键自动打补丁安装（自动保 OBB 与存档） | [查看文档](games/batman-arkham-shadow/README.md) |
| **《阿斯加德之怒 2》**<br>*Asgard's Wrath 2* | Meta Quest 3<br>`v12.1.1689309` (UE 4.27.2) | `v1.3` | `ComfortTeleport-Quest3-Wrath2-v1.3.zip` | USB 连接 Quest 3，解压后运行 `install.ps1` 一键自动打补丁安装（自动保 OBB 与存档） | [查看文档](games/asgards-wrath-2/README.md) |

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

**准备工作**（仅首次）：
- Quest 3 已开启开发者模式、已从官方商店安装正版游戏，并用 USB 连接电脑；
- 电脑上已有 Python 3、ADB（Android Platform-Tools）、Android SDK Build-Tools（`zipalign` / `apksigner`）与 Java（JDK / Android Studio JBR）。

**安装步骤**：
1. 在 [Releases](https://github.com/zhanghan-13/vr-comfort-teleport/releases) 下载对应游戏的压缩包并解压（例如 `ComfortTeleport-Quest3-Batman-v1.3.zip`）。
2. 双击解压目录里的 **`install.bat`**（或在 PowerShell 运行 `powershell -ExecutionPolicy Bypass -File .\install.ps1`）。
   脚本会自动完成：**拉取并备份你头显里的原版 `base.apk` → 本地提取原版引导库并打入模组 → 自动生成本地签名密钥并签名 → 完整保留 18GB/32GB OBB 与存档并安装**。
3. 首次在 Quest 3 里打开游戏时，系统会弹出 **“非官方应用 / 恢复应用（Unofficial App / Restore）”** 提示窗，请点击 **「打开应用 / Open App」**（**不要**点“恢复应用”）。
4. 随时想还原官方商店原版：双击 **`restore.bat`**（或运行 `.\restore.ps1`）即可一键无损还原。

---

## 三、统一操作与防晕特性

- **左摇杆向前推住**：左手手柄指向目标位置，显示 3D 抛物线与落点圆环（**绿色**可落脚，**红色**不可落脚）。
- **松开左摇杆回中**：立即瞬移并保留朝向，无平滑滑动过程，伴随短促手柄震动。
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
├── tools/                        # Quest 3 一键安装器、APK 打补丁、无损换包、编译与打包脚本
└── tests/                        # Quest 3 ARM64 真机几何边界测试（47 项）与动态链接校验（16 项）
```

---

## 五、开发者从源码构建

- **《剑与魔法》（PCVR）**：在 `games/blade-and-sorcery/` 下运行 `.\build.ps1 -Tests`（自动查找 Steam 游戏目录与 Roslyn `csc.exe`，或通过 `-GameDir` / `-CompilerPath` 指定）。
- **Quest 3 两款游戏**：准备 Android NDK r27c（放在 `tools/ndk/android-ndk-r27c` 或通过 `$env:ANDROID_NDK_CLANG` 指定），运行 `.\tools\build_quest.ps1` 编译 `.so`；运行 `.\tools\package_releases.ps1` 生成各游戏独立的 Release 分发包。
