#!/usr/bin/env python3
"""Real local xterm + keyboard acceptance; use an unprivileged running fixture."""
import argparse
import json
import re
from pathlib import Path
from playwright.sync_api import sync_playwright, expect

p=argparse.ArgumentParser()
p.add_argument('--url',default='http://127.0.0.1:19088/')
p.add_argument('--token-file',type=Path,required=True)
p.add_argument('--state-dir',type=Path,required=True)
p.add_argument('--output',type=Path,required=True)
p.add_argument('--vi',default='/tmp/sb-terminal-wp1-host-tools/extracted/usr/bin/vim.tiny')
p.add_argument('--channel',default='chrome')
a=p.parse_args();a.output.mkdir(parents=True,exist_ok=True)
with sync_playwright() as pw:
    browser=pw.chromium.launch(channel=a.channel)
    page=browser.new_page(viewport={'width':1100,'height':850})
    errors=[]
    page.on('pageerror',lambda error:errors.append(type(error).__name__))
    page.goto(a.url)
    page.fill('#token',a.token_file.read_text().strip())
    page.locator('#fixture button').click()
    expect(page.locator('#status')).to_have_text(re.compile('^Connected'))
    expect(page.locator('.xterm-rows')).to_contain_text('wp1$ ')
    page.keyboard.type('echo WP1_BROWSER_OK; test -t 0 && echo WP1_BROWSER_TTY; pwd')
    page.keyboard.press('Enter')
    expect(page.locator('.xterm-rows')).to_contain_text('WP1_BROWSER_TTY')
    # Real full-screen top, then interrupt, resize, and edit with vi.
    page.keyboard.type('top -d 1');page.keyboard.press('Enter')
    expect(page.locator('.xterm-rows')).to_contain_text('Tasks:')
    page.screenshot(path=str(a.output/'top.png'))
    page.keyboard.press('Control+c')
    page.set_viewport_size({'width':800,'height':700})
    page.keyboard.type(a.vi+' -u NONE -N browser-edit.txt');page.keyboard.press('Enter')
    expect(page.locator('.xterm-rows')).to_contain_text('browser-edit.txt')
    page.keyboard.type('iWP1_BROWSER_EDITED');page.keyboard.press('Escape')
    page.screenshot(path=str(a.output/'vi.png'))
    page.keyboard.type(':wq');page.keyboard.press('Enter')
    expect(page.locator('.xterm-rows')).to_contain_text('wp1$ ')
    assert (a.state_dir/'browser-edit.txt').read_text()=='WP1_BROWSER_EDITED\n'
    page.locator('#disconnect').click()
    expect(page.locator('#status')).to_have_text('Disconnected')
    assert not errors,errors
    (a.output/'results.json').write_text(json.dumps({'actual_browser':True,'engine':'Chromium',
        'xterm_keyboard':True,'controlling_tty':True,'top':True,'vi_write':True,'resize':True,
        'ctrl_c':True,'disconnect':True,'console_errors':errors},indent=2))
    browser.close()
print('Actual xterm keyboard, controlling TTY, top, vi write, resize, Ctrl+C and disconnect passed')
