/* Isolated WP1 fixture; no stored credentials, automatic reconnect or CDN. */
(() => {
  'use strict';
  const term = new Terminal({scrollback:500,cols:80,rows:24,allowProposedApi:false});
  const fit = new FitAddon.FitAddon(); term.loadAddon(fit);
  const status = document.getElementById('status'), disconnect = document.getElementById('disconnect');
  let socket, pendingWrites = 0;
  term.open(document.getElementById('terminal'));
  document.getElementById('terminal').style.height = '65vh';
  function resize() {
    fit.fit();
    const rows = Math.max(2,Math.min(300,term.rows)), cols = Math.max(2,Math.min(500,term.cols));
    if (socket?.readyState === WebSocket.OPEN) socket.send('R'+String(rows).padStart(3,'0')+String(cols).padStart(3,'0'));
  }
  function send(bytes) {
    if (socket?.readyState !== WebSocket.OPEN) return;
    if (socket.bufferedAmount > 32768) { socket.close(); status.textContent = 'Disconnected: input overload'; return; }
    for (let offset=0;offset<bytes.length;offset+=4096) socket.send(bytes.slice(offset,offset+4096));
  }
  term.onData(data => send(new TextEncoder().encode(data)));
  term.onBinary(data => send(Uint8Array.from(data,c=>c.charCodeAt(0))));
  document.getElementById('fixture').onsubmit = async event => {
    event.preventDefault();
    if (socket && socket.readyState < WebSocket.CLOSING) return;
    const field=document.getElementById('token'), token=field.value;field.value='';
    status.textContent='Connecting';
    try {
      const reply=await fetch('/fixture',{method:'POST',body:token,credentials:'same-origin',cache:'no-store'});
      if (!reply.ok) throw Error('Fixture authentication denied');
      socket=new WebSocket('ws://'+location.host+'/terminal','sb-wp1');socket.binaryType='arraybuffer';
      socket.onopen=()=>{status.textContent='Connected (unprivileged fixture)';disconnect.disabled=false;resize();term.focus();};
      socket.onmessage=event=>{
        if (!(event.data instanceof ArrayBuffer)) { socket.close(); return; }
        pendingWrites+=event.data.byteLength;
        if(pendingWrites>262144){socket.close();return;}
        const n=event.data.byteLength;term.write(new Uint8Array(event.data),()=>{pendingWrites-=n;});
      };
      socket.onclose=()=>{status.textContent='Disconnected';disconnect.disabled=true;};
      socket.onerror=()=>{status.textContent='Connection failed';};
    } catch(error) { status.textContent=error.message; }
  };
  disconnect.onclick=()=>{if(socket?.readyState===WebSocket.OPEN){socket.send('close');socket.close();}};
  window.addEventListener('resize',resize);
  window.addEventListener('pagehide',()=>socket?.close());
  resize();
})();
