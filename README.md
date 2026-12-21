# AmericasM 简体中文汉化（覆盖层）

面向 **AmericasM 4.0.1** 的非官方简体中文界面汉化。  
它通过一个很小的启动包装器把汉化 DLL 注入原版 `AmericasM.exe`，不修改原版文件；退出后删除 `AmericasM-zh.exe` 和 `zh-CN\` 即可恢复原版。

> 本项目是社区汉化，与 Vonsek / AmericasM 官方无关；不包含游戏本体、账号、服务器或绕过任何游戏授权。

## 下载

在仓库的 [Releases](https://github.com/SiEv1nZ/AmericasM-zh-CN/releases/latest) 页面下载：

- **`AmericasM-4.0.1-zh-CN-full.zip`**（完整包，内含 `AmericasM-4.0.1-中文汉化版\` 文件夹）：包含原版 AmericasM 4.0.1 安装程序和汉化补丁，适合还没安装过的朋友。
- **`AmericasM-4.0.1-zh-CN-patch.zip`**：仅汉化补丁，适合已经安装 AmericasM 4.0.1 的情况。

完整包 SHA-256：`F4E0A2CCF529E4BCA4660266E2E75FB1098D4465EDDDCD3C46A2840B607C9AE3`

纯汉化补丁包 SHA-256：`CAB84D8955BD1D74007051A9FC71F57E845929BB17F23E598882ED0747B7B2B2`

## 安装

1. 如果还没安装 AmericasM，先运行完整包里的 `原版安装包\AmericasM-Setup.exe`，按提示安装。
2. 完全退出正在运行的 AmericasM 启动器。
3. 找到 AmericasM 的安装目录，也就是里面直接有 `AmericasM.exe` 的那个文件夹。
4. 把汉化补丁里的 `AmericasM-zh.exe` 和整个 `zh-CN` 文件夹复制进去，形成如下结构：

   ```text
   AmericasM 安装目录\
     AmericasM.exe              ← 原版，保留
     AmericasM-zh.exe           ← 汉化启动器
     zh-CN\
       americasm-zh.dll
       zh-CN.tsv
   ```

5. 以后运行 **`AmericasM-zh.exe`** 就是中文界面。可以右键它 → 发送到 → 桌面快捷方式。

注意不要多套一层文件夹：`AmericasM-zh.exe` 必须和 `AmericasM.exe` 在同一级目录。

## 汉化内容

- 启动器主界面、左侧导航、设置页与主要交互文案。
- 安装向导、启动/更新提示等 GDI 绘制文本。
- 词表共 584 条，其中 260 条做过人工润色，统一为自然中文。
- 界面字体统一替换为系统自带的 **Microsoft YaHei UI**；服务器地址等等宽字体保持原样。
- 运行时读取同目录 `zh-CN\zh-CN.tsv`；未命中的新文案会原样显示英文，不会崩溃。

## 注意事项

- **只针对 4.0.1 验证。** 官方后续版本（例如 4.0.2）新增或改动的文案、界面实现可能不兼容；遇到问题请暂时删除 `AmericasM-zh.exe` 和 `zh-CN\`，改用原版 `AmericasM.exe`。
- 完整包里的 `AmericasM-Setup.exe` 是官方 4.0.1 安装包的未修改副本，SHA-256 为 `693CAC06642A9069516833F9A15BC103997195406F213C6D1D62D03EC8EAD9C9`；也可从 [Vonsek/AmericasM Releases](https://github.com/Vonsek/AmericasM/releases) 获取。
- 这是未签名的注入式覆盖层，Windows Defender 或部分安全软件可能误报/拦截。源码在 `src/` 中，可自行审查和编译；请只从本仓库 Releases 下载，不要从来路不明的二次打包处下载。
- 不替换、不修改 `AmericasM.exe`；卸载时删除 `AmericasM-zh.exe` 与 `zh-CN\`，再用原版启动器即可。
- 调试覆盖层时可设置环境变量 `AMERICASM_ZH_DEBUG=1`，Hook 会在 `zh-CN\zh-missing.log` 记录命中和未命中文案。

## 从源码构建

需要：

- [TCC](https://bellard.org/tcc/)（Windows 版 `tcc.exe`）
- .NET Framework 4.x 的 `csc.exe`（Windows 自带）
- PowerShell 5.1+ 或 PowerShell 7+

```powershell
powershell -ExecutionPolicy Bypass -File tools\build.ps1 -Tcc "C:\path\to\tcc.exe"
```

产物在 `dist\zh-CN\`：

```text
dist\zh-CN\AmericasM-zh.exe
dist\zh-CN\americasm-zh.dll
dist\zh-CN\zh-CN.tsv
```

仓库结构：

```text
src\hook.c         DirectWrite / GDI 文本覆盖层（DLL）
src\launcher.cs    启动包装器，负责启动原版并注入 DLL
lang\zh-CN.tsv     英文原文 → 简体中文词表（UTF-8、Tab 分隔）
tools\build.ps1    构建脚本
使用说明.txt       给玩家的简明安装说明
LICENSE             AGPL-3.0
NOTICE.md          上游归属与许可说明
```

## 许可与致谢

- 上游 [Vonsek/AmericasM](https://github.com/Vonsek/AmericasM) 使用 **AGPL-3.0**。
- 本仓库中的汉化代码、词表与文档以 **AGPL-3.0-or-later** 发布，详见 [LICENSE](LICENSE) 与 [NOTICE.md](NOTICE.md)。
- 感谢 AmericasM 作者与所有贡献者。
