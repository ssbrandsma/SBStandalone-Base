"""Compile and exercise the same profile predicate used by the ARM runtime."""
import subprocess,tempfile,unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]

class NativeProfile(unittest.TestCase):
    def test_exact_baby_firmware_profiles(self):
        program=r'''
#include "network_profile.h"
#include <assert.h>
int main(void) {
 const char *baby="Hardware : Logitech MX25 Baby Board\n";
 assert(sb_network_baby_allowed(baby,"7.7.3 r16676\n"));
 assert(sb_network_baby_allowed(baby,"9.0.2 r17160"));
 assert(sb_network_baby_allowed(baby,"9.0.2 r17160\r\nmetadata"));
 assert(!sb_network_baby_allowed(baby,"9.0.2 r171600"));
 assert(!sb_network_baby_allowed(baby,"9.0.2 r17146"));
 assert(!sb_network_baby_allowed(baby,"9.0.1 r17084"));
 assert(!sb_network_baby_allowed(baby,"7.7.2 r9663"));
 assert(!sb_network_baby_allowed("Logitech Fab4 Board","9.0.2 r17160"));
 assert(!sb_network_baby_allowed(0,"9.0.2 r17160"));
 assert(!sb_network_baby_allowed(baby,0));
 return 0;
}
'''
        with tempfile.TemporaryDirectory() as d:
            source=Path(d)/'profile.c';exe=Path(d)/'profile'
            source.write_text(program)
            subprocess.run(['cc','-std=c99','-Wall','-Wextra','-Werror','-I',str(ROOT/'native/sbbase/src'),str(source),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],check=True)

if __name__=='__main__':unittest.main()
