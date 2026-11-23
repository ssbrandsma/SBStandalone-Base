'use strict';
const assert=require('assert'),fs=require('fs'),vm=require('vm');
class Element{
 constructor(tag){this.tag=tag;this.childNodes=[];this.dataset={}}
 set textContent(value){this.text=value;this.childNodes=[]}get textContent(){return this.text||''}
 appendChild(child){this.childNodes.push(child);return child}get firstChild(){return this.childNodes[0]}
 removeChild(child){this.childNodes.splice(this.childNodes.indexOf(child),1)}
}
const nodes=new Map(),app={},window={};
const document={querySelector(s){if(!nodes.has(s))nodes.set(s,new Element('div'));return nodes.get(s)},querySelectorAll(){return[]},createElement(tag){return new Element(tag)},createTextNode(text){return {textContent:text}},createDocumentFragment(){return new Element('fragment')}};
const files=[{name:'crashlog.older.txt',size:100,modified:100},{name:'crashlog.new &literal.txt',size:2048,modified:200}];
const context={window,app,document,Date,URLSearchParams,setInterval(){return 1},clearInterval(){},setTimeout(){},fetch:async url=>({ok:true,status:200,json:async()=>url==='/api/logs/crashlogs'?{files,truncated:false}:{boot_id:'fixture',next_cursor:'',lines:[],more:false}})};
vm.runInNewContext(fs.readFileSync(process.argv[2],'utf8'),context);
(async()=>{await window.logsPage();await new Promise(setImmediate);assert(app.innerHTML.includes('Archived crash reports'));const list=nodes.get('#crash-archive-files');assert.equal(list.childNodes.length,2);const link=list.childNodes[0].childNodes[0];assert.equal(link.textContent,'crashlog.new &literal.txt');assert.equal(link.href,'/api/logs/crashlogs/download?file=crashlog.new%20%26literal.txt');assert.equal(link.download,'crashlog.new &literal.txt');assert.equal(link.innerHTML,undefined);assert.equal(nodes.get('#crash-archive-status').textContent,'2 archived reports');window.logsPageCleanup();console.log('Crash archive UI renders sorted authenticated download links as text');})().catch(e=>{console.error(e);process.exitCode=1});
