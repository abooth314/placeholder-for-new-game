/* Optional Windows Chrome smoke test and silent collection captures. */
const fs=require('fs'),path=require('path'),{spawn}=require('child_process'),{pathToFileURL}=require('url'),assert=require('assert');
const root=path.resolve(__dirname,'../..'),out=path.join(root,'out','mount-atelier');
const chrome=process.env.MOUNT_CHROME||'C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe';
const profile=path.join(out,'scratch-browser-'+Date.now()), captureDir=path.join(out,'captures');
const designs=JSON.parse(fs.readFileSync(path.join(root,'assets/mounts/designs.json'),'utf8')).mounts;
const rider={Swordsman:'swordsman',Archer:'archer',Cleric:'cleric',Arcanist:'arcanist',Oathkeeper:'oathkeeper',Infiltrator:'infiltrator'};
const wait=ms=>new Promise(r=>setTimeout(r,ms));
fs.mkdirSync(profile,{recursive:true});fs.mkdirSync(captureDir,{recursive:true});
const url=pathToFileURL(path.join(out,'Mount Atelier.html')).href+'?silent=1&still=1';
const child=spawn(chrome,['--headless=new','--no-first-run','--disable-extensions','--disable-background-networking',
  '--enable-unsafe-swiftshader','--use-angle=swiftshader','--mute-audio','--remote-allow-origins=*',
  '--remote-debugging-port=0',`--user-data-dir=${profile}`,'--window-size=1400,900',url],{windowsHide:true,stdio:'ignore'});
let socket,sequence=0;const pending=new Map(),exceptions=[];
async function main(){
  const portFile=path.join(profile,'DevToolsActivePort');
  for(let n=0;n<150&&!fs.existsSync(portFile);n++)await wait(100);
  if(!fs.existsSync(portFile))throw Error('Chrome did not expose its local debugging port');
  const port=fs.readFileSync(portFile,'utf8').split(/\r?\n/)[0];
  let pages=[];
  for(let n=0;n<100;n++) {pages=await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();if(pages.some(p=>p.type==='page'&&p.url.startsWith('file:')))break;await wait(100);}
  const page=pages.find(p=>p.type==='page'&&p.url.startsWith('file:'));assert(page,'Missing workshop page');
  socket=new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((resolve,reject)=>{socket.onopen=resolve;socket.onerror=reject;});
  socket.onmessage=e=>{const m=JSON.parse(e.data);if(m.id&&pending.has(m.id)){const p=pending.get(m.id);pending.delete(m.id);m.error?p.reject(Error(m.error.message)):p.resolve(m.result);}
    if(m.method==='Runtime.exceptionThrown')exceptions.push(m.params.exceptionDetails.text);};
  function send(method,params={}){return new Promise((resolve,reject)=>{const id=++sequence;pending.set(id,{resolve,reject});socket.send(JSON.stringify({id,method,params}));});}
  async function evaluate(expression){const r=await send('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true});
    if(r.exceptionDetails)throw Error(r.exceptionDetails.exception?.description||r.exceptionDetails.text);return r.result.value;}
  await send('Runtime.enable');await send('Page.enable');
  let ready=false;for(let n=0;n<100;n++){ready=await evaluate('Boolean(window.mountWorkshop)');if(ready)break;await wait(100);}assert(ready,'Workshop failed to initialize');
  assert.strictEqual(await evaluate('document.querySelectorAll(".mount-card").length'),8);
  assert.strictEqual(await evaluate('document.querySelector("#rider").options.length'),6);
  assert((await evaluate('document.createElement("audio").canPlayType("audio/wav")')).length>0,'Browser cannot decode WAV');
  await evaluate('document.querySelector("[data-mode=mount]").click(); const s=document.querySelector("#time");s.value=540;s.dispatchEvent(new Event("input",{bubbles:true}));');
  let state=await evaluate('window.mountWorkshop.getState()');assert.strictEqual(state.clip,'mount');assert(Math.abs(state.fraction-.54)<.001);
  await evaluate('document.querySelector("[data-mode=dismount]").click()');state=await evaluate('window.mountWorkshop.getState()');assert.strictEqual(state.clip,'dismount');
  await evaluate(`document.querySelector('[data-dir="1,0"]').click();const x=document.querySelector('#dir-x'),z=document.querySelector('#dir-z');x.value=60;x.dispatchEvent(new Event('input',{bubbles:true}));z.value=80;z.dispatchEvent(new Event('input',{bubbles:true}));`);state=await evaluate('window.mountWorkshop.getState()');assert.strictEqual(state.clip,'move');assert(Math.abs(state.x-.6)<1e-6&&Math.abs(state.z-.8)<1e-6&&Math.abs(state.frame.speed-1)<1e-6);
  await evaluate('document.querySelector("#special").click()');assert((await evaluate('document.querySelector("#sound-note").textContent')).includes('Stop'));
  await evaluate('window.mountWorkshop.setDirection(0,0); document.querySelector("#dir-x").focus(); window.dispatchEvent(new KeyboardEvent("keydown",{code:"Space",bubbles:true}));');
  await wait(550);state=await evaluate('window.mountWorkshop.getState()');assert.strictEqual(state.clip,'idle');assert(state.specialTime>=0,`Space did not start the special: ${JSON.stringify(state)}`);
  await evaluate('window.mountWorkshop.setMode("idle");document.querySelector("#play").click()');
  const rect=await evaluate('(()=>{const r=document.querySelector("#stage").getBoundingClientRect();return {x:r.x,y:r.y,width:r.width,height:r.height,scale:1}})()');
  for(const d of designs) {
    await evaluate(`window.mountWorkshop.selectMount(${JSON.stringify(d.id)});window.mountWorkshop.selectRider(${JSON.stringify(rider[d.affinity]||'swordsman')})`);
    await evaluate('new Promise(r=>requestAnimationFrame(()=>requestAnimationFrame(r)))');
    state=await evaluate('window.mountWorkshop.getState()');assert.strictEqual(state.mount,d.id);assert.strictEqual(state.rider,rider[d.affinity]||'swordsman');
    const image=await send('Page.captureScreenshot',{format:'png',clip:rect,captureBeyondViewport:false});
    fs.writeFileSync(path.join(captureDir,d.id+'.png'),Buffer.from(image.data,'base64'));
  }
  assert.deepStrictEqual(exceptions,[]);
  const report={status:'passed',browser:'Chrome headless with software WebGL, muted',designs:designs.length,riders:6,
    checks:['offline startup','class and design selection','mount and dismount controls','direction blend','stationary Space call','WAV browser support'],exceptions};
  fs.writeFileSync(path.join(out,'browser-test.json'),JSON.stringify(report,null,2)+'\n');console.log(JSON.stringify(report));
  await send('Browser.close').catch(()=>{});
}
main().catch(e=>{console.error(e.stack||e);process.exitCode=1;}).finally(async()=>{if(socket)socket.close();await wait(250);if(child.exitCode===null)child.kill();});
