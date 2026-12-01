const fs = require('fs'), vm = require('vm'), assert = require('assert');
const urls = [];
const elements = new Map(), listeners = new Map(), timers = new Map(), charts = [], markerPositions = [];
let requests = 0, aborted = 0, destroyed = 0, nextTimer = 0;
function element() {return {clientWidth: 600, textContent: '', innerHTML: '', appendChild() {}};}
const document = {hidden: false, getElementById(id) {if(!elements.has(id))elements.set(id, element());return elements.get(id);}, createElement: element,
 addEventListener(k,v){listeners.set(k,v);},removeEventListener(k){listeners.delete(k);}};
function uPlot(options) {this.options=options;charts.push(this);this.root={parentElement:{clientWidth:600}};this.setData=data=>{this.data=data;};this.setSize=()=>{};this.destroy=()=>destroyed++;this.scales={x:{min:0,max:2}};this.bbox={left:0,top:0,width:600,height:190};this.valToPos=(value)=>{markerPositions.push(value);return value;};this.ctx=Object.fromEntries(['save','beginPath','rect','clip','moveTo','lineTo','stroke','restore'].map(name=>[name,()=>{}]));}
const cumulative={peer_ipv4:2130706433,peer_port:8765,codec_id:97,sample_rate:48000,updated_ms:1000};
const sources=Object.fromEntries(['stream','decoder','output'].map(name=>[name,{available:true,cumulative,session_counters:{}}]));
const context={window:{},document,uPlot,ResizeObserver:class{observe(){}disconnect(){}},AbortController,
 setTimeout(fn){const id=++nextTimer;timers.set(id,fn);return id;},clearTimeout(id){timers.delete(id);},
 fetch(url,options){urls.push(url);requests++;return new Promise((resolve,reject)=>{options.signal.addEventListener('abort',()=>{aborted++;reject(Object.assign(new Error(),{name:'AbortError'}));});
 if(requests===1)resolve({ok:true,status:200,json:async()=>({enabled:true,session:1,session_id:'1-2-3',history_bytes:1000,interval_ms:1000,monotonic_ms:1000,sources,history:[[1000,1,100,90,5,1000,2000,250,5,0,0,0,1,20,10000,7,500,1500,1000,2500]],events:[{id:1,time_us:1234567,type:7,value:20}],event_cursor:1,sessions:[{logical_id:1,first_observed_ms:1000,stopped_ms:1500,codec_label:"aac"}],threads:[],limitations:[]})});});}};
const source = fs.readFileSync(process.argv[2],'utf8');
assert(!source.includes('\ufffd'), 'Dashboard source must be valid UTF-8');
vm.createContext(context);vm.runInContext(source,context);
(async()=>{
 await context.window.audioDiagnosticsPage();assert.equal(requests,1);assert.equal(timers.size,1);
 assert.equal(charts[0].data[0][0],1);assert.deepEqual(charts.find(chart=>chart.audioColumn===5).data.slice(2),[[500/1024],[1500/1024]]);
 charts.forEach(chart=>chart.options.hooks.draw[0](chart));
 assert.equal(markerPositions.length,42);for(const time of [1.234567,1,1.5])assert.equal(markerPositions.filter(value=>value===time).length,14,'Native events and controller boundaries must align on all charts');
 document.getElementById('audio-window').onchange({target:{value:'3600'}});assert(urls[urls.length-1].includes('since_ms=0&after_event=0'));
 document.hidden=true;listeners.get('visibilitychange')();assert.equal(timers.size,0);
 document.hidden=false;listeners.get('visibilitychange')();assert.equal(requests,3);
 context.window.audioDiagnosticsPageCleanup();await new Promise(resolve=>setImmediate(resolve));
 assert.equal(aborted,2);assert.equal(timers.size,0);assert.equal(listeners.size,0);assert.equal(destroyed,14);
 console.log('PASS native event/chart time alignment, interval extrema, active-page polling, hidden-tab pause, cancellation and cleanup');
})().catch(e=>{console.error(e);process.exitCode=1;});
