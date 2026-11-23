"""Exercise Base's actual PID/liveness helpers without a shell or native daemons."""
import tempfile,unittest,sys
from pathlib import Path
from lupa.lua51 import LuaRuntime
ROOT=Path(__file__).resolve().parents[2]

class ServiceIdentity(unittest.TestCase):
 def setUp(self):
  self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup)
  self.root=Path(self.temp.name);(self.root/'run').mkdir();(self.root/'proc').mkdir()
  self.lua=LuaRuntime(unpack_returned_tuples=True)
  self.lua.globals().fixture=str(self.root)
  self.lua.execute('''
   local realio=io
   io={open=function(path,mode) return realio.open(path:gsub('^/proc/',fixture..'/proc/'),mode) end}
   os={rename=os.rename,remove=os.remove,execute=function()error('liveness must not fork')end}
   migrationLog={error=function()end}
   lfs={dir=function(path) local i=0;return function()i=i+1;return candidates[i]end end}
   ROOT=fixture..'/bin';RUN=fixture..'/run';candidates={'.','..'}
  ''')
  text=(ROOT/'applet/StandaloneBaseApplet.lua').read_text()
  body=text[text.index('local function pidPath'):text.index('local function launch')]
  self.alive=self.lua.execute(body+'\nreturn alive')
  self.service=self.lua.table_from({'exe':'sbbase','args':'--config /config.json'})
 def process(self,pid,exe='sbbase',args='--config\0/config.json\0'):
  folder=self.root/'proc'/str(pid);folder.mkdir()
  (folder/'cmdline').write_bytes((str(self.root/'bin'/exe)+'\0'+args).encode())
  self.lua.globals().candidates=self.lua.table_from(['.','..']+[p.name for p in (self.root/'proc').iterdir()])
 def test_valid_pid_needs_no_fork(self):
  self.process(123);(self.root/'run/sbbase.pid').write_text('123\n')
  self.assertEqual(self.alive(self.service),(True,'123'))
 def test_missing_pid_is_recovered(self):
  self.process(123)
  self.assertEqual(self.alive(self.service),(True,'123'))
  self.assertEqual((self.root/'run/sbbase.pid').read_text(),'123\n')
 def test_failed_pid_write_does_not_hide_running_process(self):
  self.process(123);(self.root/'run').rmdir()
  self.assertEqual(self.alive(self.service),(True,'123'))
 def test_stale_pid_recovers_actual_service(self):
  self.process(123);self.process(124,'other');(self.root/'run/sbbase.pid').write_text('124\n')
  self.assertEqual(self.alive(self.service),(True,'123'))
 def test_wrong_args_prefix_and_malformed_pid_are_rejected(self):
  self.process(123,'sbbase-other');self.process(124,args='--config\0/other.json\0')
  (self.root/'run/sbbase.pid').write_text('123;kill 1\n')
  self.assertFalse(self.alive(self.service))
 def test_duplicate_untracked_processes_block_adoption(self):
  self.process(123);self.process(124)
  self.assertEqual(self.alive(self.service),(False,None,True))
  self.assertFalse((self.root/'run/sbbase.pid').exists())
if __name__=='__main__':unittest.main()
