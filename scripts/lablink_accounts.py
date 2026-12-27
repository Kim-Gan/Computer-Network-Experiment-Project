"""Temporary TLS account service for two trusted LabLink test machines."""
import base64
import collections, hashlib, hmac, ipaddress, json, os, re, socketserver, ssl
import subprocess, sys, tempfile, threading, time
from pathlib import Path
import xml.etree.ElementTree as ET

DIRECTORY = Path('/etc/freeswitch/directory/default')
STATE = Path('/var/lib/lablink-accounts')
POOL = tuple(map(str, range(1007, 1020)))
GROUPS = ('网络通信组', '智能计算组', '多媒体组')
LOCK = threading.Lock()
ATTEMPTS = collections.defaultdict(collections.deque)
DEFAULT = '$$' + '{default_password}'


class Invalid(Exception):
    pass


def cli(command):
    r = subprocess.run(['fs_cli', '-x', command], capture_output=True,
                       check=True, timeout=8, text=True)
    if '-ERR' in r.stdout:
        raise RuntimeError('FreeSWITCH rejected command')
    return r.stdout


def read(number):
    path = DIRECTORY / (number + '.xml')
    if path.is_symlink():
        raise RuntimeError('Unexpected symlink')
    if not path.exists():
        return None
    data = path.read_bytes()
    root = ET.fromstring(data, parser=ET.XMLParser(target=ET.TreeBuilder(insert_comments=True)))
    user = root.find('user')
    if user is None or user.get('id') != number:
        return None
    password = user.find('params/param[@name="password"]')
    variables = user.find('variables')
    if password is None or variables is None or user.find('params/param[@name="a1-hash"]') is not None:
        return None
    return path, data, root, password, variables


def field(variables, name):
    return variables.find('variable[@name="'+name+'"]')


ACCOUNTS = ('1001','1002') + POOL


def avatar(number, variables):
    tag = field(variables, 'lablink_avatar')
    if tag is not None and re.fullmatch('[a-f0-9]{64}', tag.get('value','')):
        path = STATE / (number+'-'+tag.get('value')+'.rgb')
        if path.is_file() and path.stat().st_size == 64*64*3:
            return base64.b64encode(path.read_bytes()).decode('ascii')
    return ''


def update_profile(number, record, name, group, encoded):
    try:
        image = base64.b64decode(encoded, validate=True)
    except ValueError:
        raise Invalid('头像格式错误。')
    if image and len(image)!=64*64*3:
        raise Invalid('头像尺寸错误。')
    variables = record[-1]
    digest = hashlib.sha256(image).hexdigest() if image else ''
    for key, value in [('effective_caller_id_name', name), ('lablink_group', group),
                       ('lablink_avatar', digest)]:
        tag = field(variables,key)
        if tag is None:
            tag = ET.SubElement(variables,'variable',name=key)
        tag.set('value',value)
    target = STATE / (number+'-'+digest+'.rgb')
    if image:
        # Only the fixed-size pixel buffer is stored. No image decoder runs as root.
        target.write_bytes(image)
    commit(record)
    for file in STATE.glob(number+'-*.rgb'):
        if file != target:
            try:
                file.unlink()
            except OSError:
                print('Could not remove previous avatar',flush=True)


def members():
    rows = []
    for number in ACCOUNTS:
        record = read(number)
        if not record:
            continue
        variables = record[-1]
        group = field(variables, 'lablink_group')
        name = field(variables, 'effective_caller_id_name')
        if group is not None and name is not None:
            rows.append(dict(number=number, name=name.get('value'), group=group.get('value'),
                             avatar=avatar(number,variables)))
    return rows


def replace(path, data):
    import grp
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as f:
        tmp = Path(f.name)
        try:
            f.write(data)
            f.flush()
            os.fchown(f.fileno(), 0, grp.getgrnam('freeswitch').gr_gid)
            os.fchmod(f.fileno(), 0o640)
            os.fsync(f.fileno())
            os.replace(tmp, path)
        finally:
            tmp.unlink(missing_ok=True)


def reload_xml():
    if '+OK' not in cli('reloadxml'):
        raise RuntimeError('reloadxml failed')


def commit(record):
    path, original, root, _, _ = record
    if path.read_bytes() != original:
        raise Invalid('分机已被修改，请重试。')
    backup = STATE / path.name
    if not backup.exists():
        with backup.open('xb') as f:
            f.write(original)
    replace(path, ET.tostring(root, encoding='utf-8'))
    try:
        reload_xml()
    except Exception:
        replace(path, original)
        reload_xml()
        raise Invalid('更新失败，已恢复原配置。')


def allocate():
    regs = cli('sofia status profile internal reg')
    if 'Total items returned:' not in regs:
        raise Invalid('无法核对在线分机。')
    for number in POOL:
        record = read(number)
        if not record or re.search(r'\b'+number+r'@', regs):
            continue
        _, _, _, password, variables = record
        name = field(variables, 'effective_caller_id_name')
        if (password.get('value') == DEFAULT and field(variables, 'lablink_group') is None
                and name is not None and name.get('value') == 'Extension '+number):
            return number, record
    raise Invalid('没有可分配的默认分机。')


def process(req, peer):
    if not isinstance(req, dict) or not all(isinstance(v,str) for v in req.values()):
        raise Invalid('请求格式错误。')
    op = req.get('op')
    if op == 'members':
        return dict(ok=True, members=members())
    pwd = req.get('password','')
    if op in ('register','change') and not re.fullmatch(r'(?=.*[A-Za-z])(?=.*[0-9])[A-Za-z0-9!@#._-]{10,64}', pwd):
        raise Invalid('密码须为 10–64 位并包含字母和数字。')
    if op in ('register','profile'):
        name, group = req.get('name','').strip(), req.get('group')
        if not re.fullmatch(r'[\u3400-\u9fffA-Za-z0-9· _-]{1,20}', name) or group not in GROUPS:
            raise Invalid('请检查姓名和课题组。')
        if any(m['name']==name and m['group']==group and
               (op=='register' or m['number']!=req.get('number')) for m in members()):
            raise Invalid('该组已有同名注册成员，请先同步成员核对。')
    if op == 'register':
        number, record = allocate()
        variables = record[-1]
        field(variables,'effective_caller_id_name').set('value',name)
        ET.SubElement(variables,'variable', name='lablink_group', value=group)
    elif op in ('change','profile'):
        now = time.monotonic()
        attempts = ATTEMPTS[peer]
        while attempts and now-attempts[0] > 60:
            attempts.popleft()
        if len(attempts) >= 5:
            raise Invalid('原密码连续错误，请一分钟后再试。')
        number = req.get('number','')
        record = read(number) if number in ACCOUNTS else None
        current = record[3].get('value','') if record else ''
        if not current or '$$' in current or not hmac.compare_digest(
                current.encode(),req.get('old','').encode()):
            attempts.append(now)
            raise Invalid('分机或原密码错误，使用默认密码的分机不可改密。')
        attempts.clear()
        if op=='profile':
            update_profile(number,record,name,group,req.get('avatar',''))
            return dict(ok=True,number=number,members=members())
        if pwd == current:
            raise Invalid('新密码不能与原密码相同。')
    else:
        raise Invalid('未知操作。')
    record[3].set('value',pwd)
    rows = members()
    if op=='register':
        rows.append(dict(number=number,name=name,group=group))
    commit(record)
    return dict(ok=True,number=number,members=rows)


class Handler(socketserver.BaseRequestHandler):
    def handle(self):
        self.request.settimeout(6)
        try:
            with self.server.context.wrap_socket(self.request,server_side=True) as conn:
                conn.settimeout(60)
                with conn.makefile('rb') as stream:
                    line = stream.readline(20481)
                if not line.endswith(b'\n') or len(line)>20480:
                    return
                try:
                    req = json.loads(line)
                    with LOCK:
                        reply = process(req,self.client_address[0])
                except Invalid as e:
                    reply = dict(ok=False,error=str(e))
                except Exception as e:
                    print('Account error:',type(e).__name__,flush=True)
                    reply = dict(ok=False,error='服务器配置异常，请检查分机文件及 FreeSWITCH。')
                conn.sendall(json.dumps(reply,ensure_ascii=False).encode()+b'\n')
                conn.settimeout(2)
                conn.unwrap().close()
        except OSError:
            pass


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True

    def verify_request(self, request, address):
        return address[0] in self.peers


def serve(host, peers):
    os.umask(0o077)
    STATE.mkdir(mode=0o700,exist_ok=True)
    cert, key = STATE/'cert.pem', STATE/'key.pem'
    if not cert.exists():
        subprocess.run(['openssl','req','-x509','-newkey','rsa:2048','-nodes',
                        '-days','365','-subj','/CN=LabLink','-keyout',str(key),
                        '-out',str(cert)],check=True,stderr=subprocess.PIPE)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ssl.TLSVersion.TLSv1_2
    ctx.load_cert_chain(cert,key)
    fingerprint = hashlib.sha256(ssl.PEM_cert_to_DER_cert(cert.read_text())).hexdigest()
    with Server((str(ipaddress.IPv4Address(host)),18444),Handler) as server:
        server.peers = {str(ipaddress.IPv4Address(x)) for x in peers}
        server.context = ctx
        print('Account service:',host,'Fingerprint:',fingerprint[:24],flush=True)
        server.serve_forever()


if __name__ == '__main__':
    import fcntl
    import signal
    if os.geteuid() or len(sys.argv) not in (1,4):
        sys.exit('Run with sudo, no args for host-only mode')
    lock = open('/run/lablink-accounts.lock','w')
    fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
    signal.signal(signal.SIGTERM,signal.default_int_handler)
    try:
        if len(sys.argv)==1:
            serve('192.168.56.10',['192.168.56.1'])
        else:
            serve(sys.argv[1],sys.argv[2:])
    except KeyboardInterrupt:
        pass
