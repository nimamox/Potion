"use strict";
const fs = require('node:fs'), vm = require('node:vm'), assert = require('node:assert/strict');
const source = fs.readFileSync(process.argv[2], 'utf8');
const helpers = source.slice(source.indexOf('    /* HTML_EMBED_BEGIN */'), source.indexOf('    /* HTML_EMBED_END */'));
const nodes = {}, requests = [], warnings = [];
let allowSandbox = true;
function node() {
  return {className:'hidden', scrollTop:73, children:[], attributes:{},
    getAttribute(k){return this.attributes[k];}, setAttribute(k,v){this.attributes[k]=v;},
    appendChild(child){this.children.push(child); child.parentNode=this;},
    getElementsByTagName(){return this.children;}, focus(){nodes['page-content'].scrollTop=0;}};
}
for (const id of ['page-content','html-embed-dialog','html-embed-frame','html-embed-loading','html-embed-close']) nodes[id]=node();
const reader = nodes['page-content'];
const button = node(); button.attributes['data-potion-embed']='0123456789abcdef0123456789abcdef';
reader.appendChild(button);
const ctx = {positionRestoring:true, finishReadingRestore(){ctx.positionRestoring=false;reader.scrollTop=0;}, currentReadingPosition:()=>({blockIndex:3}), API:'http://127.0.0.1:8766', id:key=>nodes[key],
 show:e=>{e.className='visible';}, hide:e=>{e.className='hidden';},
 clear:e=>{e.children.forEach(c=>{c.parentNode=null;});e.children=[];}, warning:e=>warnings.push(e),
 document:{createElement:()=>{const frame=node(); if(allowSandbox) frame.sandbox={};
 Object.defineProperty(frame,'src',{set(value){requests.push(value);}});return frame;}}};
vm.createContext(ctx);vm.runInContext(helpers,ctx);
ctx.prepareHtmlEmbeds();
assert.equal(requests.length,0,'page preparation must not request attachment HTML');
button.onclick();
assert.equal(requests.length,1);
assert.equal(requests[0],'http://127.0.0.1:8766/api/embeds/0123456789abcdef0123456789abcdef');
const frame=nodes['html-embed-frame'].children[0];
assert.equal(frame.attributes.sandbox,'allow-scripts');
assert.equal(frame.attributes.referrerpolicy,'no-referrer');
const openingTop=73;
assert.equal(reader.scrollTop,openingTop,'opening finishes a stale restore without moving the reader');
reader.scrollTop=815; // Simulate background layout/focus moving the reader while covered.
ctx.closeHtmlEmbed();
assert.equal(reader, nodes['page-content']);
assert.equal(reader.children[0],button,'reader node identity survives closing');
assert.equal(reader.scrollTop,openingTop,'close restores the position at which the popup was opened');
assert.equal(frame.parentNode,null,'close destroys the iframe browsing context');
assert.equal(nodes['html-embed-dialog'].className,'hidden');
button.onclick();
assert.equal(requests.length,2,'reopening is an explicit fresh load');
ctx.closeHtmlEmbed();
allowSandbox=false;
button.onclick();
assert.equal(requests.length,2,'unsupported browsers never execute unisolated content');
assert.equal(warnings.length,1);
button.attributes['data-potion-embed']='../../api/auth';
button.onclick();
assert.equal(requests.length,2);
assert.doesNotMatch(helpers,/page-content"\)\.innerHTML\s*=|\bopenPage\(|request\(/,'popup lifecycle cannot reload the page');
console.log('On-demand HTML popup: no prefetch, isolated frame, close/reopen, reader preservation passed');

// Execute the production bootstrap against the APIs actually missing on KOA1.
if (process.argv[3]) {
  const {execFileSync}=require('node:child_process');
  const html=execFileSync(process.argv[3],{input:JSON.stringify({html:'',id:'0123456789abcdef0123456789abcdef'}),encoding:'utf8'});
  const bootstrap=html.match(/<script>([\s\S]*?)<\/script>/)[1];
  function OldNodeList(){this.length=0;}
  function OldClassList(){this.values={};}
  OldClassList.prototype.contains=function(k){return !!this.values[k];};
  OldClassList.prototype.add=function(k){this.values[k]=true;};
  OldClassList.prototype.remove=function(k){delete this.values[k];};
  OldClassList.prototype.toggle=function(k){if(this.contains(k))this.remove(k);else this.add(k);return this.contains(k);};
  function OldCanvas(){this.webkitLineDash=[];}
  const handlers={},browser={
    window:{addEventListener:(name,callback)=>{handlers['window-'+name]=callback;}},
    document:{querySelectorAll:()=>new OldNodeList(),
      createElement:tag=>tag==='canvas'?{getContext:()=>new OldCanvas()}:{classList:new OldClassList()},
      addEventListener:(name,callback)=>{handlers[name]=callback;},
      createEvent:()=>({initEvent(name){this.type=name;}})}};
  vm.createContext(browser);vm.runInContext(bootstrap,browser);
  const list=new OldNodeList();list[0]='first';list[1]='second';list.length=2;
  const seen=[];list.forEach(v=>seen.push(v));assert.deepEqual(seen,['first','second']);
  const tokens=new OldClassList();tokens.toggle('active',true);tokens.toggle('active',true);
  assert.equal(tokens.contains('active'),true);tokens.toggle('active',false);assert.equal(tokens.contains('active'),false);
  const canvas=new OldCanvas();canvas.setLineDash([3,5]);assert.deepEqual(canvas.webkitLineDash,[3,5]);
  const changed=[];handlers.change({target:{tagName:'INPUT',getAttribute:()=> 'range',dispatchEvent:e=>changed.push(e.type)}});
  assert.deepEqual(changed,['input']);
  assert.doesNotMatch(bootstrap,/\b(?:const|let)\s+|=>/);
  console.log('Mesquite compatibility: NodeList, forced class toggles, Canvas dashes and slider change events passed');
}

// Exercise the real native-generated adaptation against a stateful Canvas.
if (process.argv[3]) {
  const {execFileSync}=require('node:child_process');
  function wrap(body){return execFileSync(process.argv[3],{input:JSON.stringify({html:body,id:'0123456789abcdef0123456789abcdef'}),encoding:'utf8'});}
  const script=`function prepare(el,w,h){el.width = Math.round(w*2);el.height=Math.round(Math.max(h,20));var g=el.getContext("2d");}
var example="el.width=Math.round(w)";
var expression=/el.width=Math.round(w)/;
if(true) /el.height=Math.round(h)/.test(example);
var scale=12/(2+1);
var img={};img.width=Math.round(12);`;
  const output=wrap('<script id="fixture">'+script+'</script>');
  const adapted=output.match(/<script id="fixture">([\s\S]*?)<\/script>/)[1];
  assert.match(adapted,/__potionCanvasSize\(el,"width",Math.round\(w\*2\)\)/);
  assert.match(adapted,/__potionCanvasSize\(el,"height",Math.round\(Math.max\(h,20\)\)\)/);
  assert.ok(adapted.includes('var example="el.width=Math.round(w)"'));
  assert.ok(adapted.includes('var expression=/el.width=Math.round(w)/'));
  assert.ok(adapted.includes('/el.height=Math.round(h)/.test(example)'));
  assert.ok(adapted.includes('img.width=Math.round(12)'));
  const comments='function f(el){/* el.width=Math.round(w); */\n// el.height=Math.round(h);\nel.width=Math.round(20)+1;el.getContext("2d");}';
  assert.ok(wrap('<script>'+comments+'</script>').endsWith('<script>'+comments+'</script>'));
  const text='<script type="text/plain" data-example=">">'+script+'</script>';
  assert.ok(wrap(text).endsWith(text),'non-JavaScript script blocks are unchanged');
  const malformed='function f(el){el.width=Math.round(w);el.getContext("2d");/*';
  assert.ok(wrap('<script>'+malformed+'</script>').endsWith('<script>'+malformed+'</script>'));

  function environment(modern){
    function Context(canvas){this.canvas=canvas;this.reset();}
    Context.prototype.reset=function(){this.state={clip:'full',transform:'identity',fill:'black',alpha:1};this.stack=[];this.path=[];this.pixels=[];this.tainted=false;};
    Context.prototype.save=function(){this.stack.push({...this.state});};
    Context.prototype.restore=function(){if(this.stack.length)this.state=this.stack.pop();};
    Context.prototype.clearRect=function(){assert.equal(this.state.clip,'full');assert.equal(this.state.transform,'identity');this.pixels=[];};
    Context.prototype.beginPath=function(){this.path=[];};
    Context.prototype.getImageData=function(){if(this.tainted)throw new Error('SecurityError');return{};};
    if(modern)Context.prototype.setLineDash=function(){};
    function Canvas(){this.tagName='CANVAS';this.size={width:300,height:150};this.nativeResets=0;this.context=new Context(this);}
    for(const name of ['width','height'])Object.defineProperty(Canvas.prototype,name,{get(){return this.size[name];},set(value){this.nativeResets++;this.size[name]=value;this.context.reset();}});
    Canvas.prototype.getContext=function(){return this.context;};
    const runtime={document:{querySelectorAll:()=>[],createElement:tag=>tag==='canvas'?new Canvas():{classList:null},addEventListener(){}} ,addEventListener(){}};
    runtime.window=runtime;vm.createContext(runtime);vm.runInContext(output.match(/<script>([\s\S]*?)<\/script>/)[1],runtime);vm.runInContext(adapted,runtime);
    return{runtime,Canvas,Context};
  }
  const {runtime,Canvas}=environment(false),canvas=new Canvas(),context=canvas.context;
  runtime.prepare(canvas,320,300);
  assert.equal(canvas.width,640);assert.equal(canvas.height,300);
  const initialResets=canvas.nativeResets;
  context.save();context.state.clip='half';context.state.transform='rotated';
  context.save();context.state.fill='red';context.state.alpha=.25;context.path.push('curve');context.pixels.push('paint');
  runtime.prepare(canvas,320,300);
  assert.equal(canvas.nativeResets,initialResets,'same dimensions never destroy the native drawing surface');
  assert.deepEqual(context.state,{clip:'full',transform:'identity',fill:'black',alpha:1});
  assert.deepEqual(context.path,[]);assert.deepEqual(context.pixels,[]);
  assert.equal(context._potionCanvasReset.depth,0,'reset discards unbalanced user saves');
  context.state.fill='green';context.restore();assert.equal(context.state.fill,'green','unmatched restore remains a no-op');
  runtime.prepare(canvas,400,300);
  assert.equal(canvas.width,800);assert.equal(canvas.nativeResets,initialResets+1,'real size changes use the native setter');
  context.tainted=true;
  runtime.__potionCanvasSize(canvas,'width',800);
  assert.equal(canvas.nativeResets,initialResets+2,'native reset clears origin taint');assert.equal(context.tainted,false);
  const ordinary={width:1};assert.equal(runtime.__potionCanvasSize(ordinary,'width',27),27);assert.equal(ordinary.width,27);
  const modern=environment(true),modernCanvas=new modern.Canvas();
  modern.runtime.prepare(modernCanvas,320,300);const before=modernCanvas.nativeResets;
  modern.runtime.prepare(modernCanvas,320,300);
  assert.equal(modernCanvas.nativeResets,before+2,'modern browsers retain their native reset implementation');
  console.log('Legacy Canvas reset: source isolation, pixels, clips, transforms, saved state, actual resize, taint and modern behavior passed');
}
