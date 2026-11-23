/* Production transport only; no Linux credentials or terminal history persisted. */
(() => {
  'use strict';
  const byId=id=>document.getElementById(id), policyStatus=byId('policy-status'),status=byId('connection-status');
  const terminal=new Terminal({scrollback:500,cols:80,rows:24,allowProposedApi:false,
    linkHandler:{activate:()=>{},allowNonHttpProtocols:false}});
  const fit=new FitAddon.FitAddon();terminal.loadAddon(fit);terminal.open(byId('terminal'));
  // Do not honor output-driven clipboard, title or hyperlink side effects.
  for(const code of [0,1,2,8,52])terminal.parser.registerOscHandler(code,()=>true);
  let socket,config,connected=false,pendingWrites=0,sticky=false,busy=false;
  const encoder=new TextEncoder();
  async function finishCleanup(){
    busy=true;controls();
    try{
      for(let attempt=0;attempt<60;attempt++){
        const state=await api('config');
        if(!state.busy)return;
        await new Promise(resolve=>setTimeout(resolve,100));
      }
      sticky=true;status.textContent='Previous session is still closing. Try again shortly.';
    }catch(error){sticky=true;status.textContent=error.message;}
    finally{busy=false;controls();}
  }
  function controls(){
    const allowed=!!config?.enabled&&config.available&&!config.maintenance;
    byId('connect').disabled=!allowed||busy||!!socket;
    byId('username').disabled=!allowed||busy||!!socket;byId('password').disabled=!allowed||busy||!!socket;
    byId('disconnect').disabled=!socket;
    byId('save-policy').disabled=!config||config.maintenance||busy;
    for(const id of ['enabled','allow-root','allow-remote','idle'])byId(id).disabled=!config||config.maintenance||busy;
  }
  async function api(path,options={}){
    const res=await fetch('/api/terminal/'+path,{credentials:'same-origin',cache:'no-store',...options});
    const body=await res.json();if(!res.ok)throw Error(body.error||'Terminal request failed');return body;
  }
  async function loadConfig(){
    try{config=await api('config');byId('enabled').checked=config.enabled;byId('allow-root').checked=config.allow_root;
      byId('allow-remote').checked=config.allow_remote;byId('idle').value=config.idle_seconds;
      byId('exposure').textContent='Access scope: '+config.exposure+'.';
      policyStatus.textContent=!config.available?'Terminal helper or Linux account policy is unsupported. Keep terminal disabled until compatibility is verified.':
        config.maintenance?'Terminal unavailable while management is read-only or maintenance is active.':
        config.enabled?'Enabled. Every session requires a fresh Linux login.':'Disabled. A paired administrator may enable terminal access here.';
    }catch(error){config=null;policyStatus.textContent=error.message;}controls();
  }
  function resize(){fit.fit();if(connected&&socket?.readyState===WebSocket.OPEN){
    const rows=Math.max(2,Math.min(300,terminal.rows)),cols=Math.max(2,Math.min(500,terminal.cols));
    socket.send('R'+String(rows).padStart(3,'0')+String(cols).padStart(3,'0'));}}
  function send(bytes){if(!connected||socket?.readyState!==WebSocket.OPEN)return;
    if(socket.bufferedAmount>32768){status.textContent='Input backlog exceeded; disconnecting.';sticky=true;socket.close();return;}
    for(let off=0;off<bytes.length;off+=4096){
      if(socket.bufferedAmount>32768){status.textContent='Input backlog exceeded; disconnecting.';sticky=true;socket.close();return;}
      socket.send(bytes.slice(off,off+4096));}}
  terminal.onData(data=>send(encoder.encode(data)));terminal.onBinary(data=>send(Uint8Array.from(data,c=>c.charCodeAt(0))));
  byId('policy').onsubmit=async event=>{event.preventDefault();busy=true;controls();
    try{await api('config',{method:'PUT',headers:{'Content-Type':'application/json'},body:JSON.stringify({
      enabled:byId('enabled').checked,allow_root:byId('allow-root').checked,allow_remote:byId('allow-remote').checked,
      idle_seconds:Number(byId('idle').value)})});await loadConfig();}
    catch(error){policyStatus.textContent=error.message;}finally{busy=false;controls();}};
  byId('login').onsubmit=async event=>{event.preventDefault();if(socket||busy)return;
    const auth={type:'auth',username:byId('username').value.trim(),password:byId('password').value};byId('password').value='';
    busy=true;sticky=false;status.textContent='Preparing secure terminal…';controls();
    try{const attachment=await api('attach',{method:'POST'});
      socket=new WebSocket('wss://'+location.host+'/api/terminal/ws',['sb-terminal-v1','nonce.'+attachment.nonce]);socket.binaryType='arraybuffer';
      socket.onopen=()=>{status.textContent='Authenticating Linux account…';socket.send(JSON.stringify(auth));auth.password='';controls();};
      socket.onmessage=event=>{
        if(event.data instanceof ArrayBuffer){if(!connected)return;const n=event.data.byteLength;pendingWrites+=n;
          if(pendingWrites>262144){sticky=true;status.textContent='Display backlog exceeded; disconnected.';socket.close();return;}
          terminal.write(new Uint8Array(event.data),()=>{pendingWrites-=n;});return;}
        let message;try{message=JSON.parse(event.data);}catch(_){socket.close();return;}
        if(message.state==='connected'){connected=true;busy=false;status.textContent='Connected';resize();controls();terminal.focus();}
        else if(message.state==='error'){sticky=true;status.textContent=message.message||'Linux login failed.';}
        else if(message.state==='exited'){sticky=true;status.textContent='Shell exited with status '+message.exit_status+'.';}
        else if(!sticky)status.textContent='Disconnected';
      };
      socket.onclose=()=>{auth.password='';socket=null;connected=false;if(!sticky)status.textContent='Disconnected (closed, timed out, or access revoked).';finishCleanup();};
      socket.onerror=()=>{sticky=true;status.textContent='Secure terminal connection failed.';};
    }catch(error){auth.password='';status.textContent=error.message;busy=false;controls();}};
  byId('disconnect').onclick=()=>{if(socket?.readyState===WebSocket.OPEN){socket.send('close');socket.close();}};
  window.addEventListener('resize',resize);window.addEventListener('pagehide',()=>socket?.close());
  controls();resize();loadConfig();
})();
