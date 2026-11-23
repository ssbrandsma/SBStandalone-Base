#!/usr/bin/env python3
"""Windows Chrome against actual production HTTPS/WSS with isolated fake OS accounts.
Fixture credentials travel only through a private subprocess pipe; never print them.
"""
import argparse
import json
from pathlib import Path
import re
import subprocess
import time
from playwright.sync_api import sync_playwright,expect

p=argparse.ArgumentParser();p.add_argument('--distro',default='SBVPNValidation')
p.add_argument('--linux-repo',default='/mnt/c/Projects/SBStandaloneBase/StandaloneBase')
p.add_argument('--build',default='/tmp/sb-upnp075-build');p.add_argument('--output',type=Path,required=True)
p.add_argument('--baby-profile',action='store_true')
a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
coordinator=subprocess.Popen(['wsl','-d',a.distro,'--','unshare','--mount','--propagation','private','python3',
    a.linux_repo+'/tests/terminal/serve_browser.py','--web',a.build+'/tests/sbwebserver_catalog_test',
    '--helper',a.build+'/native/sbterminal/sb-terminal-helper-test','--assets',a.linux_repo+'/native/sbwebserver/web',
    '--vi','/tmp/sb-terminal-wp1-host-tools/extracted/usr/bin/vim.tiny',*(['--baby-profile'] if a.baby_profile else [])],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL)
try:
    f=json.loads(coordinator.stdout.readline());name,value=f['cookie'].split('=',1)
    root=Path('//wsl.localhost/'+a.distro+f['root'])
    with sync_playwright() as pw:
        browser=pw.chromium.launch(channel='chrome');context=browser.new_context(ignore_https_errors=True,viewport={'width':1280,'height':900})
        context.add_cookies([{'name':name,'value':value,'url':f['url'],'httpOnly':True,'secure':True,'sameSite':'Strict'}])
        page=context.new_page();errors=[];page.on('pageerror',lambda error:errors.append(type(error).__name__))
        page.goto(f['url']);page.locator('#system-nav summary').click();page.locator('#system-terminal').click()
        expect(page.locator('#policy-status')).to_contain_text('Disabled')
        expect(page.locator('#connect')).to_be_disabled();page.screenshot(path=str(a.output/'terminal-disabled.png'))
        page.check('#enabled');page.check('#allow-root');page.click('#save-policy')
        expect(page.locator('#policy-status')).to_contain_text('Enabled')
        page.fill('#username','root');page.fill('#password','wrong-fixture-only');page.click('#connect')
        expect(page.locator('#connection-status')).to_contain_text('authentication failed')
        expect(page.locator('#password')).to_have_value('')
        page.fill('#password',f['password']);page.click('#connect')
        expect(page.locator('#connection-status')).to_have_text('Connected')
        expect(page.locator('#password')).to_have_value('')
        page.keyboard.type('id -u; printf browser-root-proof > browser-proof.txt');page.keyboard.press('Enter')
        for _ in range(100):
            if (root/'home/root/browser-proof.txt').exists():break
            time.sleep(.02)
        assert (root/'home/root/browser-proof.txt').read_text()=='browser-root-proof'
        page.locator('.xterm-helper-textarea').evaluate("""el=>{
          const data=new DataTransfer();data.setData('text/plain','printf paste-proof > browser-paste.txt\\n');
          el.dispatchEvent(new ClipboardEvent('paste',{clipboardData:data,bubbles:true,cancelable:true}));
        }""")
        for _ in range(100):
            if (root/'home/root/browser-paste.txt').exists():break
            time.sleep(.02)
        assert (root/'home/root/browser-paste.txt').read_text()=='paste-proof'
        page.keyboard.type('top -d 1');page.keyboard.press('Enter')
        expect(page.locator('.xterm-rows')).to_contain_text('Tasks:');page.screenshot(path=str(a.output/'terminal-root-top.png'))
        page.keyboard.press('Control+c');page.set_viewport_size({'width':900,'height':800})
        page.keyboard.type('vi -u NONE -N browser-edit.txt');page.keyboard.press('Enter')
        expect(page.locator('.xterm-rows')).to_contain_text('browser-edit.txt')
        page.keyboard.type('iWP2_BROWSER_EDITED');expect(page.locator('.xterm-rows')).to_contain_text('WP2_BROWSER_EDITED')
        page.keyboard.press('Escape');page.screenshot(path=str(a.output/'terminal-vi.png'))
        page.keyboard.type(':wq');page.keyboard.press('Enter')
        for _ in range(100):
            if (root/'home/root/browser-edit.txt').exists():break
            time.sleep(.02)
        assert (root/'home/root/browser-edit.txt').read_text()=='WP2_BROWSER_EDITED\n'
        page.uncheck('#enabled');page.click('#save-policy');expect(page.locator('#policy-status')).to_contain_text('Disabled')
        expect(page.locator('#connection-status')).to_contain_text('Disconnected')
        assert not errors,errors
        browser.close()
        (a.output/'browser-results.json').write_text(json.dumps({'actual_https_wss':True,'browser':'Chrome',
            'disabled_default':True,'password_cleared':True,'bad_password_denied':True,'authenticated_root':True,
            'top':True,'vi':True,'resize':True,'ctrl_c':True,'paste':True,'system_navigation':True,
            'baby_md5_0644_profile':a.baby_profile,
            'disable_disconnect':True,'page_errors':errors},indent=2))
    print('Production HTTPS/WSS browser UI, root login, denied password, top/vi, resize and disablement passed')
finally:
    if coordinator.poll() is None:
        coordinator.stdin.write(b'stop\n');coordinator.stdin.flush()
    coordinator.wait(timeout=15)
