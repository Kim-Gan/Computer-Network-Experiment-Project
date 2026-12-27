"""Run with python tests/test_accounts.py. Never touches a real directory."""
import json
from pathlib import Path
import sys
import tempfile, uuid, shutil
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'scripts'))
import lablink_accounts as a


class Accounts(unittest.TestCase):
    def setUp(self):
        base = Path(tempfile.gettempdir())/str(uuid.uuid4())
        base.mkdir()
        self.addCleanup(shutil.rmtree,base)
        state = base/'state'
        state.mkdir()
        self.regs='User: 1007@example.org\nTotal items returned: 1'
        replacements = patch.multiple(a, DIRECTORY=base, STATE=state,
            replace=lambda path,data:path.write_bytes(data),
            cli=lambda cmd:self.regs if cmd.startswith('sofia') else '+OK [Success]')
        replacements.start()
        self.addCleanup(replacements.stop)
        a.ATTEMPTS.clear()
        for n in ('1001','1007','1008','1009','1010'):
            pwd = 'Individual123' if n in ('1001','1008') else a.DEFAULT
            (base/(n+'.xml')).write_text(f'''<include><user id="{n}"><params>
                <param name="password" value="{pwd}"/><param name="vm-password" value="123"/>
                </params><variables><variable name="effective_caller_id_name" value="Extension {n}"/>
                </variables></user></include>''')
        self.req=dict(op='register',name='小明',group=a.GROUPS[0],password='DemoTest123')

    def test_signup(self):
        first=a.process(self.req,'A')
        self.assertEqual(first['number'],'1009')
        self.assertNotIn(self.req['password'],json.dumps(first))
        with self.assertRaises(a.Invalid):
            a.process(self.req,'B')
        self.assertEqual(a.process(dict(self.req,name='小王'),'B')['number'],'1010')
        self.assertEqual(len(a.process(dict(op='members'),'B')['members']),2)
        with self.assertRaises(a.Invalid):
            a.process(dict(self.req,name='小张'),'B')
        self.assertEqual(a.read('1001')[3].get('value'),'Individual123')

    def test_change(self):
        a.process(self.req,'A')
        req=dict(op='change',number='1009',old='wrong',password='NewDemo1234')
        with self.assertRaises(a.Invalid):
            a.process(req,'B')
        req['old']=self.req['password']
        a.process(req,'A')
        self.assertEqual(a.read('1009')[3].get('value'),req['password'])
        self.assertIn(b'vm-password',a.read('1009')[1])
        with self.assertRaises(a.Invalid):
            a.process(req,'A')
        a.process(dict(req,number='1001',old='Individual123'),'B')
        with self.assertRaises(a.Invalid):
            a.process(dict(req,number='1007',old=a.DEFAULT),'B')

    def test_profile(self):
        photo=a.base64.b64encode(bytes([127])*64*64*3).decode()
        req=dict(op='profile',number='1001',name='小林',group=a.GROUPS[1],avatar=photo,old='wrong')
        with self.assertRaises(a.Invalid):
            a.process(req,'A')
        req['old']='Individual123'
        with self.assertRaises(a.Invalid):
            a.process(dict(req,avatar='AAAA'),'A')
        reply=a.process(req,'A')
        self.assertEqual(reply['members'][0]['avatar'],photo)
        self.assertEqual(a.read('1001')[3].get('value'),'Individual123')
        a.process(dict(req,name='小王',avatar=''),'A')
        self.assertEqual(a.members()[0]['name'],'小王')
        self.assertFalse(a.members()[0]['avatar'])
        self.assertFalse(list(a.STATE.glob('*.rgb')))
        with self.assertRaises(a.Invalid):
            a.process(dict(self.req,name='小王',group=a.GROUPS[1]),'B')

    def test_rollback(self):
        before=a.read('1009')[1]
        with patch.object(a,'reload_xml',side_effect=[RuntimeError(),None]):
            with self.assertRaises(a.Invalid):
                a.process(self.req,'A')
        self.assertEqual(a.read('1009')[1],before)
        self.assertEqual((a.STATE/'1009.xml').read_bytes(),before)

    def test_invalid(self):
        for req in [dict(self.req,name='x<'),dict(self.req,password='short'),
                    dict(op='change',number='../x',old='a',password='DemoTest123')]:
            with self.assertRaises(a.Invalid):
                a.process(req,'A')


if __name__ == '__main__':
    unittest.main()

