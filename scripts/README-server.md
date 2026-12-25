# LabLink 服务器脚本

适用于已安装 FreeSWITCH 的 Debian 12 实验虚拟机。以下示例从 Windows 仓库根目录执行，按实际情况修改 SSH 用户名。不要上传账号密码、令牌或完整服务器备份。

## 调整拨号规则（每台新服务器一次）

适配实验使用的 FreeSWITCH 1.11.5 vanilla 拨号计划。在普通分机 1000–1019 呼叫失败时停止转入语音信箱，在 enum 前为此前未匹配的 1xxx 号码返回 404。已有配置包含 LabLink_unmatched_1xxx 时无需再执行。

~~~powershell
scp .\scripts\lablink_dialplan.py gzm@192.168.56.10:/home/gzm/
ssh -t gzm@192.168.56.10 "sudo python3 /home/gzm/lablink_dialplan.py"
~~~

检查 reloadxml 返回 +OK，再测试正常呼叫、拒接和拨打 1999。原文件备份在 /root/lablink-dialplan-original.xml。需要撤销且未手动改动拨号计划时执行以下命令。

~~~powershell
ssh -t gzm@192.168.56.10 "sudo python3 /home/gzm/lablink_dialplan.py undo"
~~~

## 双机联调（按需启用）

前提为 enp0s3 通过 NAT 上网，enp0s8 固定 192.168.56.10，enp0s9 桥接 Wi-Fi 且未分配 IPv4。FreeSWITCH 的 vars.xml 和 sip_profiles/internal.xml 已分别有 3 处和 2 处本机地址，internal 的 SIP、RTP 及两个外部地址均为 192.168.56.10。需要 dhclient、nft、fs_cli、ip、ss、python3。脚本会重启 FreeSWITCH，请先挂断，在可信测试网络使用。

先退出旧版双机模式。首次部署或更新时上传脚本，保留旧版供回退。

~~~powershell
scp .\scripts\lablink2.py gzm@192.168.56.10:/home/gzm/lablink2-new.py
ssh gzm@192.168.56.10
~~~

在 Debian 中运行。将两个示例 IP 换成两台电脑当前的 Wi-Fi IPv4。

~~~bash
sudo python3 /home/gzm/lablink2-new.py lan 10.172.46.122 10.172.46.70
~~~

两台客户端都使用 Both clients use 后的地址，保留终端。脚本通过临时 dhclient 钩子限制 enp0s9 更改 DNS 和默认路由。启动前和启动后分别在另一 SSH 窗口检查以下命令，确认 DNS 未被热点替换、域名可解析、默认路由仍经 enp0s3。

~~~bash
cat /etc/resolv.conf
getent ahostsv4 mirrors.tuna.tsinghua.edu.cn
ip route show default
~~~

在运行脚本的窗口按 Ctrl+C 恢复本机模式。如果异常退出，确认原脚本已停止后运行 sudo python3 /home/gzm/lablink2-new.py local。仅本机测试无需启动此脚本。
