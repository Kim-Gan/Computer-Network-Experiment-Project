from pathlib import Path
import re, sys, subprocess, shutil, tempfile, os, time
import xml.etree.ElementTree as ET

path = Path('/etc/freeswitch/dialplan/default.xml')
backup = Path('/root/lablink-dialplan-original.xml')

def patch(s):
    start = s.index('<extension name="Local_Extension">')
    end = s.index('</extension>', start)
    block = s[start:end]
    assert block.count('data="continue_on_fail=true"') == 1
    block = block.replace('data="continue_on_fail=true"', 'data="continue_on_fail=false"')
    block,n = re.subn(r'(<action application="bridge" data="user/[^"]+"\s*/>)\s*<action application="answer"\s*/>\s*<action application="sleep" data="1000"\s*/>\s*<action application="bridge" data="loopback/app=voicemail:[^"]+"\s*/>',r'\1',block)
    if n != 1: raise ValueError('Unexpected voicemail block')
    s = s[:start]+block+s[end:]
    marker = '<extension name="enum">'
    if s.count(marker)!=1: raise ValueError('Unexpected fallback rules')
    s = s.replace(marker,'''<extension name="LabLink_unmatched_1xxx">
      <condition field="destination_number" expression="^1[0-9]{3}$">
        <action application="respond" data="404 Not Found"/>
      </condition>
    </extension>

    '''+marker)
    ET.fromstring(s)
    return s

def replace(text):
    st=path.stat()
    with tempfile.NamedTemporaryFile(dir=path.parent,delete=False) as f:
        f.write(text.encode())
        os.fchown(f.fileno(),st.st_uid,st.st_gid)
        os.fchmod(f.fileno(),st.st_mode & 0o777)
    os.replace(f.name,path)

def reload():
    result=subprocess.run(['fs_cli','-x','reloadxml'],capture_output=True,text=True,timeout=15)
    print(result.stdout,result.stderr)
    if result.returncode or '+OK' not in result.stdout: raise RuntimeError('reloadxml failed')

def main():
    old=path.read_text()
    if sys.argv[1:]==['undo']:
        new=backup.read_text()
        if old!=patch(new): sys.exit('Unexpected edits. Restore manually to avoid overwriting changes.')
    else:
        if 'LabLink_unmatched_1xxx' in old: sys.exit('Already patched')
        new=patch(old)
        if backup.exists() and backup.read_text()!=old: sys.exit('Backup differs. Check before applying.')
        if not backup.exists(): shutil.copy2(path,backup)
    replace(new)
    try: reload()
    except Exception:
        replace(old)
        reload()
        raise
    print('LabLink dialplan OK. Backup:',backup)
if __name__=='__main__': main()
