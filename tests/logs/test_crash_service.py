from pathlib import Path
from lupa.lua51 import LuaRuntime
import unittest
ROOT=Path(__file__).resolve().parents[2]
class CrashService(unittest.TestCase):
 def context(self,fail=False):
  lua=LuaRuntime(unpack_returned_tuples=True)
  lua.execute('''
   reports={['crashlog.One']=true,['crashlog.Two']=true};executions=0;forwarded=0;clock=100
   package.loaded.lfs={dir=function()local names={};for n in pairs(reports)do names[#names+1]=n end;local i=0;return function()i=i+1;return names[i]end end}
   package.loaded.os={time=function()return clock end,execute=function(command)executions=executions+1;assert(not command:find('crashlog.One',1,true));if not fail then reports={} end;return -1 end}
   package.loaded['jive.utils.log']={logger=function()return {warn=function()end}end}
   manager={callService=function(self,name,value)forwarded=forwarded+1;return name,value end}
  ''')
  lua.globals().fail=fail
  module=lua.execute((ROOT/'applet/CrashArchive.lua').read_text());return lua,module,lua.globals().manager
 def test_startup_archive_precedes_uploader_and_ignores_false_shell_status(self):
  lua,module,manager=self.context();module.install(manager)
  self.assertEqual(lua.globals().executions,1)
  self.assertTrue(manager.callService(manager,'crashLog','/root/crashlog.One'))
  self.assertEqual(lua.globals().forwarded,0)
  self.assertEqual(manager.callService(manager,'otherService','value'),('otherService','value'))
  module.install(manager);self.assertEqual(lua.globals().executions,1)
 def test_failed_archive_never_falls_back_to_cloud_and_debounces(self):
  lua,module,manager=self.context(True);module.install(manager)
  for _ in range(5):self.assertTrue(manager.callService(manager,'crashLog','/root/crashlog.One'))
  for path in ['/root/crashlog.','/root/crashlog.unusual name']:
   self.assertTrue(manager.callService(manager,'crashLog',path))
  self.assertEqual(lua.globals().forwarded,0);self.assertEqual(lua.globals().executions,1)
  lua.globals().clock=111;manager.callService(manager,'crashLog','/root/crashlog.Two')
  self.assertEqual(lua.globals().executions,2)
 def test_meta_installs_archive_even_when_base_runtime_fails(self):
  lua,module,manager=self.context()
  lua.globals().appletManager=manager
  lua.globals().archiveModule=module
  lua.execute('''
   package.loaded['applets.StandaloneBase.CrashArchive']=archiveModule
   package.loaded['applets.StandaloneBase.Platform']={detectJive=function()return {name='baby'}end}
   package.loaded['loop.simple']={class=function()end}
   package.loaded['jive.AppletMeta']={}
   manager.loadApplet=function()assert(manager._standaloneCrashArchive);error('runtime failure')end
   jiveMain={}
  ''')
  meta=lua.execute((ROOT/'applet/StandaloneBaseMeta.lua').read_text(),'crash_meta_test')
  instance=lua.eval('{registerService=function()end}')
  with self.assertRaisesRegex(Exception,'runtime failure'):meta.registerApplet(instance)
  self.assertEqual(lua.globals().executions,1);self.assertEqual(lua.globals().forwarded,0)
 def test_rg35xxh_does_not_invoke_squeezeos_archiver(self):
  lua,module,manager=self.context();lua.globals().appletManager=manager;lua.globals().archiveModule=module
  lua.execute('''
   package.loaded['applets.StandaloneBase.CrashArchive']=archiveModule
   package.loaded['applets.StandaloneBase.Platform']={detectJive=function()return {name='rg35xxh'}end}
   package.loaded['loop.simple']={class=function()end};package.loaded['jive.AppletMeta']={}
   manager.loadApplet=function()assert(not manager._standaloneCrashArchive);error('runtime reached')end
   jiveMain={}
  ''')
  meta=lua.execute((ROOT/'applet/StandaloneBaseMeta.lua').read_text(),'rg_crash_meta_test')
  with self.assertRaisesRegex(Exception,'runtime reached'):meta.registerApplet(lua.eval('{registerService=function()end}'))
  self.assertEqual(lua.globals().executions,0)
if __name__=='__main__':unittest.main()
