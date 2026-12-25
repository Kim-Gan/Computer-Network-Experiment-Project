# Computer-Network-Experiment-Project
## LabLink 局域网音视频实验

LabLink 使用 Qt 6 和 PJSIP 2.18。真实通话需要可注册的 SIP 服务器和两个不同的分机账号。

### Windows Qt 音视频客户端

在 Visual Studio 开发者 PowerShell 中进入仓库根目录，将 Qt 路径改成本机的 MSVC x64 安装目录。首次构建会通过 vcpkg 安装视频依赖。

```powershell
$qt = 'D:/Qt/6.12.1/msvc2022_64'
$env:PATH = "$qt/bin;$env:PATH"
$toolchain = Join-Path $env:VSINSTALLDIR 'VC/vcpkg/scripts/buildsystems/vcpkg.cmake'
cmake -S . -B build-client-video -A x64 "-DCMAKE_PREFIX_PATH=$qt" "-DCMAKE_TOOLCHAIN_FILE=$toolchain" "-DVCPKG_MANIFEST_DIR=$PWD/scripts/video" -DBUILD_LABLINK_CLIENT=ON -DPJMEDIA_WITH_VIDEO=ON -DPJMEDIA_WITH_OPEN_H264_CODEC=ON -DPJLIB_WITH_SSL=schannel
cmake --build build-client-video --config Debug --target LabLink VideoLoopback DatabaseTest
ctest --test-dir build-client-video -C Debug -R lablink --output-on-failure
.\build-client-video\src\Debug\LabLink.exe
```

回环测试使用本机 SIP 呼叫、彩条视频源和空音频设备，检查两个接收端和本地预览是否收到彩色画面，以及麦克风和扬声器独立静音、摄像头释放、重新采集和挂断。它不验证物理摄像头、语音质量或服务器转发。

摄像头状态通过当前 SIP 对话中的 MESSAGE（text/plain）发送。两端均需更新，服务器需要双向转发对话内 MESSAGE 并保留正文。每次发送完整状态 `LabLink-Camera/1 <序号> on` 或 `off`，接收端回传 `ACK ` 加原文。序号按方向、按通话递增。重复消息可再次确认，过期状态会被忽略。未收到对应的应用层确认时按 1、2、4、8、16 秒间隔重试，之后每 16 秒重试，直到确认、状态更新或通话结束。SIP 200 响应无法代替对端应用确认。

双机测试时，关闭一端摄像头，本地应显示“摄像头已关闭”，另一端应显示“对方已关闭摄像头”。保持声音与反向视频，重新开启后检查新画面。若显示“摄像头状态未获对方确认”，请核对双方版本及 FreeSWITCH 两条呼叫腿上的 MESSAGE 和确认正文。静止画面或丢帧不会触发关闭提示。

双机测试时，两端登录同一台支持视频协商的 FreeSWITCH，选择对方分机并点击“视频呼叫”。对方点击“接听视频”后，检查本地预览、远端动态画面和双向声音。按 F11 切换全屏。右上角关闭摄像头会断开本地采集和预览，保留远端画面与音频。确认没有其他应用占用时摄像头指示灯熄灭，再打开并验证预览和对端画面恢复。底部从左到右为麦克风、挂断和扬声器。扬声器仅切换本次通话的本地播放，不改变系统音量。分别测试两路静音、恢复、挂断后，交换主被叫再试。若提示未协商远端视频，请检查双方是否启用了视频、服务器是否允许 H.264 及 SDP 中的视频方向。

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

### P1 本地数据库

客户端启动时在 Qt 的 AppLocalDataLocation 下创建 lablink.sqlite3。部署时需要 Qt Sql 和匹配构建版本的 sqldrivers/qsqlite 插件。模拟模式和界面测试跳过生产数据库，DatabaseTest 使用临时目录。

在 Qt 主线程中包含 `database/DatabaseManager.h`，使用 `lablink::DatabaseManager::connection()` 取得连接。先检查 `db.isOpen()`，再构造 `QSqlQuery query(db)`。各模块独立建表和维护索引，使用绑定参数，并在每次读写中同时限定服务器地址和分机号。聊天模块负责 messages 表。不要关闭共享连接或跨线程传递连接。

通话结束时用 `DatabaseManager::saveCall(key, record, error)` 保存最终结果。AccountKey 的分机号为字符串，保留前导零。callId 在同一账号下须跨重启唯一，建议在每次新通话开始时生成 UUID，切换模式时沿用。重复写入保留首次结果。时间使用 UTC 毫秒，时长为接通后的秒数。用 `DatabaseManager::calls(key, error)` 按时间倒序读取，error 非空表示失败。

### P1 通讯录

登录后可按姓名或分机搜索，配合课题组和“仅收藏”筛选。选中成员后点击列表下方的收藏按钮，再次点击可取消。点击通讯录导航可重置筛选。选中联系人只填入分机号，语音和视频呼叫仍由拨号区发起。

同一服务器共用本地成员表 `contacts`，默认示例分机为 1001 至 1006，列表隐藏本机。旧版五人示例名单会补入 1001。收藏表 `favorites` 按服务器和登录分机区分。名单尚未与 FreeSWITCH 同步。数据库不可用时显示示例名单并禁用收藏。`--mock` 使用内存数据库，关闭后清空。自动化测试另用临时文件验证重新打开后仍可读取收藏。

### P1 成员状态

登录后对其他成员的数字分机分别订阅 SIP presence 和 dialog，退出时释放订阅。界面每 500 毫秒检查 PJSIP 已收到的通知，只更新变化的成员。模拟模式使用示例状态。正式模式中，在线和离线取自有效的 presence 通知，忙碌取自活动对话、RPID 忙碌标记或明确的忙碌说明。没有有效通知时显示未知，不阻止拨号。

双机联调时让 1001 和 1002 依次登录、互拨、接听、挂断及注销。检查服务器是否接受 SUBSCRIBE 并发出对应 NOTIFY。若 dialog 被拒绝，仍可使用 presence；若服务器不提供忙碌信息，客户端无法仅凭注册状态判断对方在通话。可用 Wireshark 过滤 `sip.CSeq.method == "SUBSCRIBE" || sip.CSeq.method == "NOTIFY"`。

### P1 通话记录

点击主窗口左侧“记录”，按姓名、分机、来电、去电或未接来电筛选。选中记录后点击回拨按钮，沿用原有语音或视频类型。通话中仍可切换通讯录、记录和设置，左侧蓝底白字表示当前页面。底部通话栏保留接听、静音和挂断等操作，视频使用独立窗口。通话期间禁止再次拨号，挂断后当前记录页会自动刷新。模拟模式只保留本次运行的记录。

正式客户端按服务器和登录分机保存记录。开始时间按本地时间显示，时长从确认接通开始计算。主动拒接发送 SIP 603，已有通话时自动回复 486。主叫端按收到的响应判断，603 表示拒接，486 和 600 表示忙线，408 和 480 显示为“超时或不可用”。旧客户端或服务器可能将拒接映射为 486，联调时需核对双方信令。自动回复忙线的第二路来电不计入被叫端历史。

双机验证时，分别测试接通后挂断、主叫取消、被叫拒接、无人接听。交换主被叫，检查双方方向和结果，重新登录确认记录保留，再验证语音和视频回拨。切换账号后检查历史隔离。

### P1 设备设置

登录后点击左侧“设置”，选择麦克风、扬声器和摄像头。点击“测试麦克风”查看本地输入电平，点击“开启预览”检查本地画面，两种测试互斥，不录制文件。切换设备、离开设置页、接到来电或退出登录都会停止测试。保存后用于后续通话，通话中不可调整设备。

新账号默认使用“智能推荐”。客户端按本机设备名称优先匹配普通摄像头和人声麦克风，避开已识别的红外、虚拟设备和立体声混音。扬声器跟随默认输出。名称无法匹配时使用默认设备，默认设备也可能是红外摄像头或混音输入。可通过预览和电平测试确认，或手动指定设备。

设备偏好保存在 SQLite 的 `device_settings` 表中，按服务器和分机区分。`@auto` 表示每次重新推荐，空字符串表示明确使用系统默认，其他值按驱动和设备名称匹配。指定设备缺失时临时推荐，保留原选择，设备重新接入后可重新登录恢复。设备插拔后如列表未更新，请重启客户端重新枚举。模拟模式仅演示交互，使用模拟电平和预览占位，不访问硬件。

双机验收时，先选择实际设备并测试麦克风和预览，再保存、退出并重新登录检查选择。预览期间让另一端发起视频呼叫，检查预览自动停止、设置页仍可查看、通话正常接管摄像头、语音从选定扬声器播放，挂断后再开启预览。

### P1 语音与视频切换（模拟验证）

以 `LabLink.exe --mock` 启动，拨号时将“模拟对方响应”设为接听。接通后在底栏选择切换结果，再点“切换视频”或“切换语音”。视频窗口顶栏也可切换到语音。正常响应约 600 毫秒，模拟超时约 2 秒。“无摄像头”只影响升级视频。切换失败时保留原通话，切换中仍可挂断。

同一通话使用一个编号，计时从首次接通开始，麦克风和扬声器状态跨模式沿用。历史记录仅在挂断时写一次，类型与回拨方式沿用首次拨号类型。切换到语音时隐藏视频窗口，不触发关闭窗口的挂断逻辑。

正式客户端尚未启用切换。联调时使用 `src/common/CallMode.h` 中的通话编号、请求序号和目标模式关联协商结果。由 SIP 层负责 re-INVITE、对方确认、媒体就绪与释放；确认目标媒体就绪后再更新窗口，挂断后废弃未完成的请求。模拟超时时间不作为 SIP 协商超时参数。

### 目录与分工

| 目录 | 用途 | 负责 |
|---|---|---|
| src/common | 通话状态、媒体事件与接口 | A、B |
| src/core、server | SIP、账号、通话控制及服务端配置模板 | A |
| src/ui | A 负责登录、来电与语音，B 负责主窗口、通讯录和视频 | A、B |
| src/media、src/contacts、resources | 视频设备、联系人及界面资源 | B |
| docs、tests、scripts | 设计文档、测试和构建部署 | A、B |

从 develop 创建功能分支，通过 Pull Request 合回 develop。双机验收后将稳定版本合入 main。请勿提交真实账号密码、原始抓包或录音。
