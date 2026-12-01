(() => {
    'use strict';
    const clockOrigins=new Map();
    let active = false, timer, request, observer, generation = 0, rows = [], events = [], eventCursor = 0, plots = [], seconds = 900, snapshot, userEvents = [], userCursor = 0, zoomRange = null, syncing = false, rendering = false;
    const fmt = n => n == null || n < 0 ? 'Unavailable' : Number(n).toLocaleString(undefined, {maximumFractionDigits: 1});
    function stopPolling() { clearTimeout(timer); request?.abort(); request = null; }
    window.audioDiagnosticsPageCleanup = () => {
        active = false; generation++; stopPolling(); observer?.disconnect();
        plots.forEach(p => p.destroy()); plots = []; rows = []; events = []; eventCursor = 0; snapshot = undefined; userEvents=[];userCursor=0;zoomRange=null;
        document.removeEventListener('visibilitychange', visibility);
    };
    function visibility() {
        if (document.hidden) {generation++; stopPolling();}
        else if (active) poll(generation);
    }
    function markers(u) {
        const ctx=u.ctx, min=u.scales.x.min, max=u.scales.x.max;
        if(!Number.isFinite(min)||max<=min)return;
        const bins=Math.max(1,Math.min(160,Math.floor(u.bbox.width/6))), groups=new Map();
        const add=(time,kind,label)=>{const x=time/1000000;if(x<min||x>max)return;const bucket=Math.floor((x-min)/(max-min)*bins), key=kind+':'+bucket;const item=groups.get(key);if(item)item.count++;else groups.set(key,{time:x,kind,label,count:1});};
        for(const e of events){
            if(e.type===7||e.source==='output'&&e.type===6)add(e.time_us,'output','Output shortage/XRUN');
            else if(e.type>=2100&&e.type<=2250)add(e.time_us,'session',`Pipeline ${e.type}`);
            else if(document.getElementById('audio-overlays')?.checked&&e.type===1000)add(e.time_us,'decoder','Decoder warning');
        }
        for(const e of userEvents)add(e.time_us,'user','Audible stutter');
        for(const session of snapshot?.sessions||[]){add(session.first_observed_ms*1000,'session',session.codec_label||'Session');if(session.stopped_ms)add(session.stopped_ms*1000,'session','Stop/change');}
        ctx.save();ctx.beginPath();ctx.rect(u.bbox.left,u.bbox.top,u.bbox.width,u.bbox.height);ctx.clip();
        for(const item of groups.values()){
            const x=u.valToPos(item.time,'x',true);ctx.strokeStyle={output:'#c83a35',decoder:'#c77d12',user:'#2677b9',session:'#298c65'}[item.kind];
            ctx.beginPath();ctx.moveTo(x,u.bbox.top);ctx.lineTo(x,u.bbox.top+u.bbox.height);ctx.stroke();
            if(item.kind==='user'||item.kind==='session'){ctx.fillStyle=ctx.strokeStyle;ctx.fillText?.(item.label+(item.count>1?' x'+item.count:''),x+3,u.bbox.top+12);}
        }ctx.restore();
    }
    function chart(id,column,label,color,factor=1) {
        const element=document.getElementById(id),status=document.createElement('p'),tip=document.createElement('p');element.appendChild(status);element.appendChild(tip);
        const band=column===5||column===8;
        const extras=column===40?[[41,'FIFO consumed'],[42,'ALSA submitted'],[43,'ALSA accepted'],[60,'Hardware progression']]:column===44?[[45,'Compressed FIFO consumed']]:column===46?[[47,'Output stage']]:column===49?[[61,'ALSA hardware clock'],[-1,'Monotonic wall elapsed']]:column===54?[[55,'ALSA available']]:column===9?[[10,'Corrupt-frame warnings']]:column===29?[[30,'Forwarded audio']]:column===32?[[33,'Output process'],[34,'Decoder thread'],[35,'UI/main thread'],[36,'sbproxy'],[37,'Base'],[38,'Web'],[39,'Other processes']]:column===21?[[14,'Kernel available'],[31,'Reclaimable estimate']]:column===2?[[3,'Forwarded total']]:column===5?[[16,'Interval minimum'],[17,'Interval maximum']]:column===8?[[18,'Interval minimum'],[19,'Interval maximum']]:[];
        const plot=new uPlot({width:element.clientWidth||400,height:210,padding:[14,22,6,6],
            axes:[{}, {size:92,gap:10,values:(u,values)=>values.map(value=>fmt(value))}],
            cursor:{sync:{key:'audio-diagnostics',scales:['x',null]},drag:{x:true,y:false,setScale:true}},
            scales:{x:{time:false},y:{range:(u,min,max)=>[0,Math.max(max||1,1)*1.12]}},
            series:[{label:'Seconds since boot'},{label,stroke:color,width:2,spanGaps:false},...extras.map((e,i)=>({label:e[1],stroke:band?'transparent':['#9a7b52','#298c65','#a04fb8','#2677b9','#c77d12','#777','#8b4968'][i%7],width:band?0:1,spanGaps:false,points:{show:false}}))],
            bands:band?[{series:[3,2],fill:'rgba(41,140,101,0.14)'}]:[],
            hooks:{draw:[markers],setScale:[(u,key)=>{
                if(key!=='x'||syncing||rendering||!Number.isFinite(u.scales.x.min))return;
                zoomRange={min:u.scales.x.min,max:u.scales.x.max};syncing=true;plots.forEach(other=>{if(other!==u)other.setScale('x',zoomRange);});syncing=false;
            }],setCursor:[u=>{const index=u.cursor.idx;if(index==null||!u.data?.[0]?.length){tip.textContent='';return;}tip.textContent=`${fmt(u.data[0][index])} s | `+u.series.slice(1).map((series,i)=>`${series.label}: ${fmt(u.data[i+1]?.[index])}`).join(' | ');}]}},[[],[],...extras.map(()=>[])],element);
        plot.audioStatus=status;plot.audioExtras=extras;plot.audioColumn=column;plot.audioFactor=factor;plot.audioLabel=label;plots.push(plot);
    }
    function value(row,column,plot) {
        if(plot.audioColumn===49){const base=clockOrigins.get(`${row[50]}:${column}`);if(base==null)return null;if(column===-1)return row[0]-base;return row[column]>=0?row[column]-base:null;}
        const n=row[column];if(n==null||n<0||(column===9||column===10)&&!(row[15]&8))return null;
        if(plot.audioColumn===8&&column!==8)return row[24]>0&&row[25]>0?n*1000/(row[24]*row[25]):null;
        return n*plot.audioFactor;
    }
    function eventDetails() {
        const histogram=new Map();for(const e of events)if(e.type===1000||e.type===1100||e.type===1101)histogram.set(`${e.type===1000?'FDK':e.type===1100?'MAD recoverable':'MAD fatal'}:${e.value}`,(histogram.get(`${e.type===1000?'FDK':e.type===1100?'MAD recoverable':'MAD fatal'}:${e.value}`)||0)+1);
        const codes={4097:'TRANSPORT_SYNC_ERROR',16386:'PARSE_ERROR',16388:'DECODE_FRAME_ERROR',16390:'INVALID_CODE_BOOK',16394:'UNSUPPORTED_GAIN_CONTROL_DATA',16395:'UNSUPPORTED_SBA',16396:'TNS_READ_ERROR'};
        const body=document.getElementById('audio-histogram');body.textContent='';
        for(const [key,count] of [...histogram].sort((a,b)=>b[1]-a[1])){const [domain,number]=key.split(':'),code=Number(number);const tr=document.createElement('tr');for(const text of [domain+' 0x'+code.toString(16).toUpperCase(),domain==='FDK'?(codes[code]||'Other FDK code'):'libmad return code; warning count is not lost frames',count]){const td=document.createElement('td');td.textContent=text;tr.appendChild(td);}body.appendChild(tr);}
        if(!histogram.size)body.textContent=snapshot?.sources?.mp3?.producer_version<3&&snapshot?.sources?.decoder?.cumulative?.codec_id===109?'Raw libmad codes are unsupported by the active native build; the legacy aggregate error counter is separate.':'No raw decoder errors retained in this window.';
        const table=document.getElementById('audio-event-table');table.textContent='';
        const detailed=[...events.filter(e=>e.type===1000||e.type===1100||e.type===1101||e.type>=2100&&e.type<=2250||e.type===7||e.source==='output'&&e.type===6),...userEvents.map(e=>({...e,source:'user',value:'audible_stutter'}))].sort((a,b)=>b.time_us-a.time_us).slice(0,100);
        for(const event of detailed){const tr=document.createElement('tr');for(const text of [fmt(event.time_us/1000000),event.source,(event.type===1000||event.type===1100||event.type===1101)?'0x'+event.value.toString(16).toUpperCase():event.value,event.session??`Generation ${event.playback_generation??'unavailable'} | producer ${event.producer_pid||''} | event ${event.type??''}`]){const td=document.createElement('td');td.textContent=text;tr.appendChild(td);}table.appendChild(tr);}
    }
    function show(data) {
        if (snapshot?.collector_id && snapshot.collector_id !== data.collector_id) {rows = []; events = []; eventCursor = 0;userEvents=[];userCursor=0;}
        snapshot = data;
        for(const e of data.user_events||[])if(e.id>userCursor)userEvents.push(e);userCursor=data.user_event_cursor||userCursor;
        const status = document.getElementById('audio-status');
        status.textContent = data.enabled ? `Session ${data.session ? data.session_id : 'not started'} | ${data.history_bytes.toLocaleString()} bytes allocated for history | ${data.interval_ms} ms sampling | ${data.playback_control?.state || 'native observation'}` : 'Diagnostics disabled. See README for startup configuration.';
        for (const r of data.history) if (!rows.length || r[0] > rows[rows.length - 1][0]) rows.push(r);
        const cutoff = data.monotonic_ms - seconds * 1000;
        rows = rows.filter(r => r[0] >= cutoff).slice(-3600);
        for (const e of data.events || []) if (e.id > eventCursor) events.push(e);
        eventCursor = data.event_cursor || eventCursor;
        events = events.filter(e => e.time_us / 1000 >= cutoff).slice(-4096);
        userEvents=userEvents.filter(e=>e.time_us/1000>=cutoff).slice(-256);
        clockOrigins.clear();for(const r of rows){for(const column of [49,61])if(r[column]>=0&&!clockOrigins.has(`${r[50]}:${column}`))clockOrigins.set(`${r[50]}:${column}`,r[column]);if((r[49]>=0||r[61]>=0)&&!clockOrigins.has(`${r[50]}:-1`))clockOrigins.set(`${r[50]}:-1`,r[0]);}
        rendering=true;
        plots.forEach(p => {
            const columns=[p.audioColumn,...p.audioExtras.map(extra=>extra[0])];
            const values=columns.map(column=>rows.map(r=>value(r,column,p)));
            const available=values.some(series=>series.some(value=>value!==null));
            p.root.hidden=!available;
            const visible=rows.filter(r=>!zoomRange||r[0]/1000>=zoomRange.min&&r[0]/1000<=zoomRange.max).map(r=>value(r,p.audioColumn,p)).filter(n=>n!==null);
            const current=rows.length?value(rows[rows.length-1],p.audioColumn,p):null;
            p.audioStatus.textContent=available?`${p.audioLabel} | Current ${fmt(current)} | Min ${fmt(visible.length?Math.min(...visible):null)} | Max ${fmt(visible.length?Math.max(...visible):null)} | Average ${fmt(visible.length?visible.reduce((a,b)=>a+b,0)/visible.length:null)}`:`${p.audioLabel}: unavailable (missing, stale or not yet observed telemetry)`;
            p.setData([rows.map(r=>r[0]/1000),...values],!zoomRange);
        });rendering=false;eventDetails();

        const current = rows[rows.length - 1];
        const stream = data.sources.stream, decoder = data.sources.decoder;
        const peer = stream.cumulative.peer_ipv4;
        document.getElementById('audio-stream').textContent = `Stream: ${data.stream_url || 'Unavailable'} | Native stream peer: ${stream.available && peer ? [24,16,8,0].map(n => (peer >>> n) & 255).join('.') + ':' + stream.cumulative.peer_port : 'Unavailable'} | Codec ID: ${decoder.available && decoder.cumulative.codec_id ? `${({97:'AAC',109:'MP3'})[decoder.cumulative.codec_id] || 'Unknown'} (${String.fromCharCode(decoder.cumulative.codec_id)})` : 'Unavailable'} | Output rate: ${data.sources.output.available ? fmt(data.sources.output.cumulative.sample_rate) + ' Hz' : 'Unavailable'}`;
        const memory=current ? (current[14]>=0?`MemAvailable: ${fmt(current[14])} KiB`:`MemAvailable unsupported by kernel | Free: ${fmt(current[21])} KiB | Reclaimable estimate: ${fmt(current[31])} KiB`) : 'Waiting for memory samples';
        document.getElementById('audio-buffers').textContent = current ? `Compressed: ${fmt(current[5])} bytes | PCM: ${fmt(current[6])} bytes / ${fmt(current[7])} frames / ${fmt(current[8])} ms | ${memory}` : 'Waiting for samples';
        const body = document.getElementById('audio-sources'); body.textContent = '';
        for (const [name, source] of Object.entries(data.sources)) {
            const tr = document.createElement('tr');
            const v = source.cumulative, session = source.session_counters;
            const age = (data.monotonic_ms % 4294967296 - v.updated_ms + 4294967296) % 4294967296;
            const values = [name, `ABI ${source.producer_version ?? 'unknown'} | ${source.last_update_ms ? fmt((data.monotonic_ms-source.last_update_ms+4294967296)%4294967296/1000)+' s since update':'not observed'}${source.failure_reason?' | '+source.failure_reason:''}`, source.state === 'unsupported_abi' ? 'Unsupported ABI' : source.state === 'stale' ? 'Stale observation' : !source.available ? 'Unavailable' : v.updated_ms == null ? 'Counters available' : !v.updated_ms ? 'Waiting for activity' : age > 5000 ? 'No recent activity' : 'Receiving measurements',
                source.available ? `${fmt(session.sync_errors)} / ${fmt(v.sync_errors)}` : '-',
                source.available ? `${fmt(session.corrupt_frames)} / ${fmt(v.corrupt_frames)}` : '-',
                source.available ? `${fmt(session.underruns)} / ${fmt(v.underruns)}` : '-',
                source.available ? `${fmt(session.errors)} / ${fmt(v.errors)}` : '-'];
            for (const value of values) {const td = document.createElement('td'); td.textContent = value; tr.appendChild(td);} body.appendChild(tr);
        }
        document.getElementById('audio-flow').textContent = Object.entries(data.pipeline_flow?.sources||{}).map(([name,f])=>{const m=f.metrics||{},stage=m.execution_stage;const legacy=data.sources?.[{pcm:'pcm',output:'output',decoder:'decoder',stream:'stream',mp3:'mp3'}[name]];const state=!f.available&&legacy?.producer_version<3?'unsupported by active native ABI '+legacy.producer_version:f.state;return `${name}: ${state}; stage ${stage?.state==='valid'?(data.pipeline_flow.stage_names[stage.value]||stage.value):stage?.state||'unsupported'}; FIFO ${f.fifo_snapshot_state}; accounting residual ${f.accounting_residual_frames??'unavailable'} frames`;}).join(' | ');
        document.getElementById('audio-details').textContent = JSON.stringify({pipeline_flow:data.pipeline_flow,sources: data.sources, threads: data.threads, processes: data.processes, proxy_connections: data.proxy_connections, playback_control: data.playback_control, native_event_drops: data.native_event_drops, event_overwrites: data.event_overwrites, session_metadata_overwrites: data.session_metadata_overwrites, limitations: data.limitations}, null, 2);
    }
    async function poll(token) {
        if (!active || document.hidden || request || token !== generation) return;
        const controller = new AbortController(); request = controller;
        try {
            const since = rows.length ? rows[rows.length - 1][0] : 0;
            const response = await fetch('/api/audio-diagnostics?since_ms=' + since + '&after_event=' + eventCursor + '&after_user_event=' + userCursor, {cache: 'no-store', signal: controller.signal});
            if (response.status === 401) {window.showPairing?.(); return;}
            if (!response.ok) throw new Error('HTTP ' + response.status);
            const data = await response.json();
            if (active && token === generation) show(data);
        } catch (error) {
            if (active && token === generation && error.name !== 'AbortError') document.getElementById('audio-status').textContent = error.message;
        } finally {
            if (request === controller) request = null;
            if (active && !document.hidden && token === generation) timer = setTimeout(() => poll(token), Math.max(snapshot?.interval_ms || 1000, 2000));
        }
    }
    window.audioDiagnosticsPage = async () => {
        window.audioDiagnosticsPageCleanup(); active = true;
        document.getElementById('app').innerHTML = `<section class="card"><h2>Audio Diagnostics</h2><p id="audio-status">Loading measurements...</p><p>History <select id="audio-window"><option value="300">5 minutes</option><option value="900" selected>15 minutes</option><option value="3600">60 minutes</option></select> <a href="/api/audio-diagnostics/report" download>Export diagnostic report</a></p><p><button id="audio-mark">Mark audible stutter</button> <span id="audio-mark-result"></span> <label><input id="audio-overlays" type="checkbox"> Optional decoder warning overlays</label> <button id="audio-reset-zoom">Reset zoom</button></p><p id="audio-stream"></p><p id="audio-buffers"></p><p>History is bounded by the collector configuration. Green markers: playback sessions and codec changes (controller observations at sampler resolution). Gray: stop/change. Red: output shortages/XRUN. Blue: user-observed stutters. Decoder warnings use the separate interval-rate chart; optional overlays are aggregated to visible pixel density. Drag to zoom any chart; crosshairs and tooltips are synchronized. Event markers use native timestamps. Times are seconds since boot. Metrics that lack native instrumentation are unavailable.</p><p id="audio-flow"></p><div id="audio-network"></div><div id="audio-audio-network"></div><div id="audio-cpu"></div><div id="audio-cpu-parts"></div><div id="audio-memory"></div><div id="audio-compressed"></div><div id="audio-pcm"></div><div id="audio-errors"></div><div id="audio-frame-rates"></div><div id="audio-compressed-rates"></div><div id="audio-stages"></div><div id="audio-playstate"></div><div id="audio-clock"></div><div id="audio-alsa-buffer"></div></section><section class="card"><h3>Pipeline counters (session / cumulative)</h3><div class="table-wrap"><table><thead><tr><th>Stage</th><th>Producer / failure</th><th>Measurement status</th><th>AAC sync</th><th>Corrupt frames</th><th>Underruns</th><th>Errors</th></tr></thead><tbody id="audio-sources"></tbody></table></div><h3>Raw FDK / libmad error-code histogram</h3><p>Counts raw FDK codes and separate recoverable/fatal libmad return codes; no duplicate counter events. Native events remain intact in the report.</p><table><thead><tr><th>Code</th><th>FDK meaning</th><th>Count</th></tr></thead><tbody id="audio-histogram"></tbody></table><h3>Latest 100 detailed events</h3><table><thead><tr><th>Monotonic seconds</th><th>Source</th><th>Code / value</th><th>Session / producer</th></tr></thead><tbody id="audio-event-table"></tbody></table><details><summary>Native metrics, thread CPU and measurement limitations</summary><pre id="audio-details"></pre></details><p>Stream URL is redacted before entering native telemetry. See the report for build, format and metric availability metadata. Compressed payload capture is opt-in and off by default; see the README for capture/replay tools and planned producer activation.</p></section>`;
        seconds = 900;
        document.getElementById('audio-window').onchange = e => {seconds = Number(e.target.value); generation++; rows = []; events = []; eventCursor = 0;userCursor=0;userEvents=[];zoomRange=null; stopPolling(); poll(generation);};
        chart('audio-network', 2, 'Total proxy incoming bodies (kbit/s)', '#2677b9', 0.001);
        chart('audio-audio-network', 29, 'Audio responses incoming (kbit/s)', '#298c65', 0.001);
        chart('audio-memory', 21, 'Free memory (KiB); kernel available and estimate separate', '#298c65');
        chart('audio-cpu-parts', 32, 'SqueezePlay total (% of one CPU)', '#2677b9');
        chart('audio-cpu', 4, 'CPU utilization (%)', '#a04fb8');
        chart('audio-compressed', 5, 'Compressed buffer (KiB)', '#298c65',1/1024);
        chart('audio-pcm', 8, 'PCM buffer (ms)', '#c77d12');
        chart('audio-errors',9,'Sync warnings / sampling interval','#c77d12');
        chart('audio-frame-rates',40,'PCM produced / consumed / ALSA (frames/s)','#298c65');
        chart('audio-compressed-rates',44,'Compressed incoming / consumed (bytes/s)','#2677b9');
        chart('audio-stages',46,'Execution state (stage ID; see live state summary)','#a04fb8');
        chart('audio-playstate',48,'Native playback state (bitmask)','#8b4968');
        chart('audio-clock',49,'Playback / hardware clock versus wall time (ms since generation observation)','#2677b9');
        chart('audio-alsa-buffer',54,'ALSA delay / available (frames)','#298c65');
        document.getElementById('audio-overlays').onchange=()=>plots.forEach(p=>p.redraw?.());
        document.getElementById('audio-reset-zoom').onclick=()=>{zoomRange=null;syncing=true;plots.forEach(p=>{if(rows.length)p.setScale('x',{min:rows[0][0]/1000,max:rows[rows.length-1][0]/1000});});syncing=false;};
        document.getElementById('audio-mark').onclick=async()=>{const button=document.getElementById('audio-mark');button.disabled=true;try{const response=await fetch('/api/audio-diagnostics/mark',{method:'POST',headers:{'Content-Type':'application/json'},body:'{}'});if(!response.ok)throw new Error('HTTP '+response.status);const mark=await response.json();document.getElementById('audio-mark-result').textContent=`Marked at ${fmt(mark.time_us/1000000)} seconds since boot (server receipt time).`;}catch(error){document.getElementById('audio-mark-result').textContent=error.message;}finally{button.disabled=false;}};
        observer = new ResizeObserver(() => plots.forEach(p => p.setSize({width: p.root.parentElement.clientWidth || 400, height: 190})));
        plots.forEach(p => observer.observe(p.root.parentElement));
        document.addEventListener('visibilitychange', visibility); await poll(generation);
    };
})();
