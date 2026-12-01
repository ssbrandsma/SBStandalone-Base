#!/usr/bin/env python3
"""Opt-in transport smoke check; does not claim native decoder qualification."""
import json, os, pathlib, socket, subprocess, sys, tempfile, time, urllib.request

def main():
    records=[]
    with tempfile.TemporaryDirectory() as temp:
        port=23500+os.getpid()%1000
        process=subprocess.Popen([sys.argv[1],'--listen',f'127.0.0.1:{port}'],env=os.environ|{'SB_AUDIO_DIAG_DIR':temp},stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        try:
            for _ in range(100):
                try:socket.create_connection(('127.0.0.1',port),.1).close();break
                except OSError:time.sleep(.05)
            for codec in ['aac-320','mp3-96']:
                count=0;start=time.monotonic();record={'stream':f'https://live1.sr.se/p3-{codec}','test':'proxy transport only'}
                try:
                    with urllib.request.urlopen(f'http://127.0.0.1:{port}/https/live1.sr.se/p3-{codec}',timeout=12) as response:
                        record['status']=response.status;record['content_type']=response.headers.get('Content-Type')
                        while time.monotonic()-start<6:
                            block=response.read(8192)
                            if not block:break
                            count+=len(block)
                    record['bytes']=count;record['elapsed_seconds']=round(time.monotonic()-start,3)
                    record['received_payload_bps']=round(count*8/(time.monotonic()-start))
                    record['result']='passed' if count else 'no body'
                except Exception as error:record['result']='failed';record['error']=str(error)
                records.append(record)
        finally:process.terminate();process.wait(timeout=5)
    print(json.dumps(records,indent=2))
if __name__=='__main__':main()
