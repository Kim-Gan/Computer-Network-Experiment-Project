#!/usr/bin/env python3
"""Temporary FreeSWITCH two-PC lab. Run as root via NAT SSH."""
import ipaddress as ip, subprocess as sp, os, re, sys, shutil, time
from pathlib import Path
dev = 'enp0s9'
home = '192.168.56.10'
backup = Path('/root/lablink-lan-save')
files = [Path('/etc/freeswitch/vars.xml'), Path('/etc/freeswitch/sip_profiles/internal.xml')]
# Debian dhclient sources executable enter hooks before setting DNS/routes.
hook = Path('/etc/dhcp/dhclient-enter-hooks.d/zz-lablink')
hook_text = '''#!/bin/sh
if [ "$interface" = enp0s9 ] && [ "$LABLINK_LAN" = 1 ]; then
    unset new_domain_name_servers new_domain_search new_domain_name new_routers
    unset new_rfc3442_classless_static_routes new_classless_static_routes new_static_routes
    make_resolv_conf() { :; }
fi
'''
def install_hook():
    if hook.is_symlink() or (hook.exists() and hook.read_text()!=hook_text):
        raise RuntimeError('Unexpected DHCP hook. Refusing to overwrite.')
    if not hook.exists():
        with hook.open('x') as f:
            f.write(hook_text)
    hook.chmod(0o755)

def remove_hook():
    if not hook.is_symlink() and hook.exists() and hook.read_text()==hook_text:
        hook.unlink()

def run(*args, **kw):
    return sp.run(args, check=True, text=True, **kw)
def out(*args):
    return run(*args, stdout=sp.PIPE).stdout
def verify(addr):
    for _ in range(20):
        result = sp.run(['fs_cli','-x','sofia status profile internal'], text=True, capture_output=True)
        fields = dict(re.findall(r'(?m)^(SIP-IP|RTP-IP|Ext-SIP-IP|Ext-RTP-IP)\s+(\S+)',result.stdout))
        if len(fields)==4 and set(fields.values())=={addr} and addr+':5060' in out('ss','-lun'):
            print('SIP + RTP OK:',addr)
            return
        time.sleep(1)
    raise RuntimeError('Check systemctl status freeswitch and sofia status profile internal')
def restore():
    if not backup.is_dir(): print('No saved session.'); return
    run('ip','link','set',dev,'down')
    remove_hook()
    for f in files:
        shutil.copyfile(backup/f.name,f)
    run('systemctl','restart','freeswitch')
    verify(home)
    run('ip','addr','flush','dev',dev,'scope','global')
    if 'table inet lablink_tmp' in out('nft','list','tables'):
        run('nft','delete','table','inet','lablink_tmp')
    backup.rename(backup.with_name('lablink-save-'+str(time.time_ns())))
    print('Local mode restored.')
def lan(a,b,accounts=False):
    peers=[ip.IPv4Address(x) for x in (a,b)]
    if len(set(peers))!=2 or not all(any(x in ip.ip_network(net) for net in ('10.0.0.0/8','172.16.0.0/12','192.168.0.0/16')) for x in peers):
        sys.exit('Use two distinct private Wi-Fi IPv4 addresses.')
    if backup.exists(): sys.exit('Run local first.')
    for tool in ('nft','dhclient','fs_cli','ip','ss'):
        if not shutil.which(tool): sys.exit('Missing: '+tool)
    if out('ip','-4','addr','show','dev',dev,'scope','global').strip():
        sys.exit('Expected unused enp0s9. Do not start DHCP manually.')
    verify(home)
    texts=[f.read_text() for f in files]
    if any(t.count(home)!=n for t,n in zip(texts,[3,2])):
        sys.exit('Unexpected configuration. No changes made.')
    rules = '''table inet lablink_tmp {
 chain ingress_lab {
  type filter hook input priority -10; policy accept;
  iifname "enp0s9" udp sport 67 udp dport 68 accept
  iifname "enp0s9" ip saddr { %s, %s } icmp type echo-request accept
  iifname "enp0s9" ip saddr { %s, %s } udp dport { 5060, 16384-32768 } accept
  iifname "enp0s9" drop
 }
}
''' % (a,b,a,b)
    if accounts:
        rules=rules.replace('  iifname "enp0s9" drop', '  iifname "enp0s9" ip saddr { %s, %s } tcp dport 18444 accept\n  iifname "enp0s9" drop' % (a,b))
    if 'table inet lablink_tmp' in out('nft','list','tables'): sys.exit('Existing lablink_tmp table.')
    run('nft','-f','-',input=rules)
    backup.mkdir(mode=0o700)
    for f in files: shutil.copy2(f,backup/f.name)
    client=service=None
    try:
        install_hook()
        run('ip','link','set',dev,'up')
        cmd=['dhclient','-4','-1','-d','-e','LABLINK_LAN=1','-lf','/var/lib/dhcp/dhclient.lablink.leases',
             '-pf','/run/dhclient.lablink.pid',dev]
        client=sp.Popen(cmd)
        for _ in range(180):
            if client.poll() is not None: raise RuntimeError('DHCP client exited')
            match=re.search(r'inet ([0-9./]+)',out('ip','-4','addr','show','dev',dev,'scope','global'))
            if match: break
            time.sleep(.25)
        else: raise RuntimeError('No IPv4 configured on enp0s9')
        address=ip.IPv4Interface(match[1])
        time.sleep(1)
        # Keep the NAT interface as the only default route.
        if out('ip','-4','route','show','default','dev',dev).strip():
            run('ip','-4','route','del','default','dev',dev)
        if 'dev enp0s3' not in out('ip','-4','route','show','default'):
            raise RuntimeError('NAT route not found')
        if not all(x in address.network for x in peers) or address.ip in peers or address.network.overlaps(ip.ip_network('192.168.56.0/24')) or address.network.overlaps(ip.ip_network('10.0.2.0/24')):
            raise RuntimeError('Check hotspot subnet and both PC addresses.')
        addr=str(address.ip)
        for f,t in zip(files,texts): f.write_text(t.replace(home,addr))
        run('systemctl','restart','freeswitch')
        verify(addr)
        print('Both clients use:',addr)
        print('Keep this terminal open. Press Ctrl+C to restore local mode.',flush=True)
        if accounts:
            service=sp.Popen([sys.executable,'-I',str(Path(__file__).with_name('lablink_accounts.py')),str(addr),a,b])
        while True:
            if service and service.poll() is not None:
                print('Account service stopped. SIP still available.')
                service=None
            time.sleep(2)
            if client.poll() is not None or str(address) not in out('ip','-4','addr','show','dev',dev):
                raise RuntimeError('DHCP stopped or address changed')
            if out('ip','-4','route','show','default','dev',dev).strip():
                run('ip','-4','route','del','default','dev',dev)
    except KeyboardInterrupt:
        print('Leaving LAN mode...')
    finally:
        if service and service.poll() is None:
            service.terminate()
            service.wait()
        if client and client.poll() is None:
            client.terminate()
            try: client.wait(timeout=4)
            except sp.TimeoutExpired:
                client.kill()
                client.wait()
        restore()
if __name__=='__main__':
    import signal
    signal.signal(signal.SIGHUP,signal.default_int_handler)
    if os.geteuid(): sys.exit('Run with sudo')
    if sys.argv[1:]==['local']: restore()
    elif len(sys.argv)==4 and sys.argv[1]=='lan': lan(*sys.argv[2:])
    elif len(sys.argv)==4 and sys.argv[1]=='accounts': lan(*sys.argv[2:],accounts=True)
    else: sys.exit('lan <pc1> <pc2> | accounts <pc1> <pc2> | local')
