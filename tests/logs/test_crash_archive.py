"""Actual native archiver: preservation, private permissions and hostile paths."""
from pathlib import Path
import json,os,subprocess,sys,tempfile,unittest
ROOT=Path(__file__).resolve().parents[2]
class Archive(unittest.TestCase):
 @classmethod
 def setUpClass(cls):
  cls.build=tempfile.TemporaryDirectory();cls.exe=Path(cls.build.name)/'archive'
  main=Path(cls.build.name)/'main.c';main.write_text('#include "crash_archive.h"\nint main(void){return sb_crash_archive_run();}\n')
  subprocess.run(['cc','-std=c99','-Wall','-Wextra','-Werror','-I',str(ROOT/'native/common'),str(main),str(ROOT/'native/common/crash_archive.c'),'-o',str(cls.exe)],check=True)
 @classmethod
 def tearDownClass(cls):cls.build.cleanup()
 def setUp(self):
  self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup)
  self.root=Path(self.temp.name);self.source=self.root/'root';self.source.mkdir();self.archive=self.root/'private/archive'
 def run_archive(self):
  return subprocess.run([str(self.exe)],env=os.environ|{'SB_CRASH_SOURCE_DIR':str(self.source),'SB_CRASH_ARCHIVE_DIR':str(self.archive)},capture_output=True)
 def test_reports_preserved_and_only_eligible_files_moved(self):
  values={'crashlog.Abc123':b'watchdog\n'*10000,'crashlog.XyZ987':b''}
  for name,data in values.items():(self.source/name).write_bytes(data)
  (self.source/'credentials.json').write_bytes(b'private')
  (self.source/'crashlog.link').symlink_to(self.source/'credentials.json')
  (self.source/'crashlog.directory').mkdir()
  os.mkfifo(self.source/'crashlog.fifo')
  result=self.run_archive();self.assertEqual(result.returncode,0,result.stderr)
  self.assertEqual(json.loads(result.stdout)['archived'],2)
  self.assertEqual(sorted(p.read_bytes() for p in self.archive.iterdir()),sorted(values.values()))
  self.assertTrue((self.source/'credentials.json').exists());self.assertTrue((self.source/'crashlog.link').is_symlink())
  self.assertEqual(self.archive.stat().st_mode&0o777,0o700)
  for file in self.archive.iterdir():self.assertEqual(file.stat().st_mode&0o777,0o600)
 def test_archive_directory_symlink_refused_without_source_loss(self):
  (self.source/'crashlog.Abc123').write_text('retain me')
  self.archive.parent.mkdir();elsewhere=self.root/'elsewhere';elsewhere.mkdir();self.archive.symlink_to(elsewhere,target_is_directory=True)
  result=self.run_archive();self.assertNotEqual(result.returncode,0)
  self.assertEqual((self.source/'crashlog.Abc123').read_text(),'retain me');self.assertEqual(list(elsewhere.iterdir()),[])
 def test_reused_source_name_does_not_overwrite_previous_report(self):
  for value in ['first','second']:
   (self.source/'crashlog.same').write_text(value)
   result=self.run_archive();self.assertEqual(result.returncode,0,result.stderr)
  self.assertEqual(sorted(p.read_text() for p in self.archive.iterdir()),['first','second'])
 def test_large_report_uses_bounded_memory(self):
  import resource
  (self.source/'crashlog.large').write_bytes(b'x'*(8*1024*1024))
  def limits():resource.setrlimit(resource.RLIMIT_AS,(16*1024*1024,16*1024*1024))
  result=subprocess.run([str(self.exe)],env=os.environ|{'SB_CRASH_SOURCE_DIR':str(self.source),'SB_CRASH_ARCHIVE_DIR':str(self.archive)},capture_output=True,preexec_fn=limits)
  self.assertEqual(result.returncode,0,result.stderr);self.assertFalse((self.source/'crashlog.large').exists())
if __name__=='__main__':unittest.main()
