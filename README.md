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

### Windows 视频构建

在 Visual Studio 开发者 PowerShell 中，从仓库根目录运行。使用随 Visual Studio 安装的 vcpkg，首次构建会联网下载工具并编译 FFmpeg、SDL2 和 OpenH264。

```powershell
$toolchain = Join-Path $env:VSINSTALLDIR 'VC/vcpkg/scripts/buildsystems/vcpkg.cmake'
cmake -S . -B build-video -A x64 "-DCMAKE_TOOLCHAIN_FILE=$toolchain" "-DVCPKG_MANIFEST_DIR=$PWD/scripts/video" -DVCPKG_MANIFEST_INSTALL=ON -DPJMEDIA_WITH_VIDEO=ON -DPJ_BUILD_APPS=ON -DPJ_WITH_CXX=ON -DPJLIB_WITH_SSL=schannel -DPJMEDIA_WITH_OPEN_H264_CODEC=ON -DBUILD_TESTING=ON
cmake --build build-video --config Debug --target pjsua pjmedia-test
$pj = ".\build-video\third_party\pjproject"
@("vid codec list", "q") | & "$pj\pjsip-apps\bin\pjsua-Debug.exe" --null-audio --local-port=0
& "$pj\pjmedia\bin\pjmedia-test-Debug.exe" vid_codec_test
```

检查日志中是否出现 `OpenH264 codec initialized` 和 `H264/`，并确认 `vid_codec_test` 返回 `[OK]`。上述命令使用空音频设备检查编码器。实际通话时去掉 `--null-audio`，通过通话 SDP 和媒体统计确认双方使用 H.264。

先在两台机器上用 PJSUA 验证通话。在控制台输入 `vid dev list` 检查摄像头和 SDL 渲染设备，输入 `vid codec list` 核对双方可用的视频编码。确认双方都能看到对方画面并听到声音后，再将媒体接入 Qt 视频窗口。

### 目录与分工

| 目录 | 用途 | 负责 |
|---|---|---|
| src/common | 通话状态、媒体事件与接口 | A、B |
| src/core、server | SIP、账号、通话控制及服务端配置模板 | A |
| src/ui | A 负责登录、来电与语音，B 负责主窗口、通讯录和视频 | A、B |
| src/media、src/contacts、resources | 视频设备、联系人及界面资源 | B |
| docs、tests、scripts | 设计文档、测试和构建部署 | A、B |

从 develop 创建功能分支，通过 Pull Request 合回 develop。双机验收后将稳定版本合入 main。请勿提交真实账号密码、原始抓包或录音。
