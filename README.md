# Computer-Network-Experiment-Project
## LabLink 局域网音视频实验

当前 Computer-Network-Experiment-Project 工程包含 PJSIP 2.18 和 CMake 构建入口。Qt 客户端与 FreeSWITCH 配置待开发。

### Windows 语音构建

安装 Visual Studio C++ 桌面开发工具和与该版本匹配的 CMake（至少 3.28）。在开发者 PowerShell 的仓库根目录执行以下命令。

```powershell
cmake -S . -B build-audio -A x64 -DPJMEDIA_WITH_VIDEO=OFF -DPJ_BUILD_APPS=ON
cmake --build build-audio --config Debug --target pjsua
```

此步骤构建 PJSUA 示例。视频验证请另用 build-video 目录。第三方许可见 [COPYING](third_party/pjproject/COPYING)。仓库省略了独立的测试私钥和签名文件，相关 TLS 测试或 UWP 示例需自行配置。

### 目录与分工

| 目录 | 用途 | 负责 |
|---|---|---|
| src/common | 通话状态、媒体事件与接口 | A、B |
| src/core、server | SIP、账号、通话控制及服务端配置模板 | A |
| src/ui | A 负责登录、来电与语音，B 负责主窗口、通讯录和视频 | A、B |
| src/media、src/contacts、resources | 视频设备、联系人及界面资源 | B |
| docs、tests、scripts | 设计文档、测试和构建部署 | A、B |

从 develop 创建功能分支，通过 Pull Request 合回 develop。双机验收后将稳定版本合入 main。请勿提交真实账号密码、原始抓包或录音。
