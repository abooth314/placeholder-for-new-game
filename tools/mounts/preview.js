/* Interactive, offline workshop. The game never loads this file or its data. */
(() => {
  const $=s=>document.querySelector(s), $$=s=>Array.from(document.querySelectorAll(s));
  const params=new URLSearchParams(location.search), silent=params.get('silent')==='1';
  const stage=$('#stage'), list=$('#mount-list'), timeline=$('#time');
  const names={swordsman:'Swordsman',archer:'Archer',cleric:'Cleric',arcanist:'Arcanist',oathkeeper:'Oathkeeper',infiltrator:'Infiltrator'};
  const byName=Object.fromEntries(Object.entries(names).map(([k,v])=>[v,k]));
  const data=WORKSHOP_DATA, designs=data.designs.mounts, motion=data.motion;
  let chosen=designs.find(d=>d.id===params.get('design'))||designs[0];
  let riderId=names[params.get('rider')]?params.get('rider'):(byName[chosen.affinity]||'swordsman');
  let mount,rider, paused=params.get('still')==='1', audioOn=false, audioExplicit=false;
  let state={clip:params.get('mode')||'idle',fraction:Number(params.get('t')||0),time:Number(params.get('time')||0),x:0,z:0,specialTime:params.has('special')?Number(params.get('special')):-1};
  let last=0,lastContacts={},frame;
  const scene=new THREE.Scene(); scene.background=new THREE.Color('#1b3028');
  scene.fog=new THREE.Fog('#1b3028',12,24);
  const camera=new THREE.PerspectiveCamera(38,1,.05,80);
  const renderer=new THREE.WebGLRenderer({antialias:true,alpha:false,preserveDrawingBuffer:true});
  renderer.setPixelRatio(Math.min(devicePixelRatio||1,1.5)); renderer.shadowMap.enabled=true;
  renderer.shadowMap.type=THREE.PCFSoftShadowMap; renderer.outputColorSpace=THREE.SRGBColorSpace;
  renderer.toneMapping=THREE.ACESFilmicToneMapping; renderer.toneMappingExposure=1.22;
  stage.prepend(renderer.domElement);
  scene.add(new THREE.HemisphereLight('#d7e9da','#495a41',2.0));
  const key=new THREE.DirectionalLight('#fff0d0',2.5); key.position.set(-3.5,7,4.5); key.castShadow=true;
  key.shadow.mapSize.set(2048,2048); Object.assign(key.shadow.camera,{left:-5,right:5,top:5,bottom:-5,near:.1,far:20});
  key.shadow.bias=-.00015; key.shadow.normalBias=.025; scene.add(key);
  const fill=new THREE.DirectionalLight('#92c2bd',1.35); fill.position.set(4,3,-4); scene.add(fill);
  const floor=new THREE.Mesh(new THREE.CircleGeometry(4.3,96),new THREE.MeshStandardMaterial({color:'#475a49',roughness:.95}));
  floor.rotation.x=-Math.PI/2; floor.receiveShadow=true; scene.add(floor);
  const lip=new THREE.Mesh(new THREE.CylinderGeometry(4.28,4.38,.14,96),new THREE.MeshStandardMaterial({color:'#26392f',roughness:.85}));
  lip.position.y=-.09; lip.receiveShadow=true; scene.add(lip);
  const ring=new THREE.Mesh(new THREE.TorusGeometry(3.90,.015,6,120),new THREE.MeshStandardMaterial({color:'#a79870',metalness:.45,roughness:.6}));
  ring.rotation.x=Math.PI/2; ring.position.y=.006; scene.add(ring);
  let azimuth=Number(params.get('azimuth')||-.9), elevation=Number(params.get('elevation')||.27), distance=Number(params.get('distance')||6.5);
  function cameraUpdate(){const target=new THREE.Vector3(0,1.35,0);camera.position.set(Math.sin(azimuth)*Math.cos(elevation)*distance,1.35+Math.sin(elevation)*distance,Math.cos(azimuth)*Math.cos(elevation)*distance);camera.lookAt(target);}
  function resize(){const w=stage.clientWidth,h=stage.clientHeight; if(!w||!h)return;renderer.setSize(w,h,false);camera.aspect=w/h;camera.updateProjectionMatrix();cameraUpdate();}
  window.addEventListener('resize',resize);
  let drag=null;
  renderer.domElement.addEventListener('pointerdown',e=>{drag={x:e.clientX,y:e.clientY};renderer.domElement.setPointerCapture(e.pointerId)});
  renderer.domElement.addEventListener('pointermove',e=>{if(!drag)return;azimuth-=(e.clientX-drag.x)*.007;elevation=Math.max(-.03,Math.min(.9,elevation+(e.clientY-drag.y)*.005));drag={x:e.clientX,y:e.clientY};cameraUpdate();renderOnce();});
  renderer.domElement.addEventListener('pointerup',()=>drag=null);
  renderer.domElement.addEventListener('wheel',e=>{e.preventDefault();distance=Math.max(4.3,Math.min(12,distance*Math.exp(e.deltaY*.001)));cameraUpdate();renderOnce();},{passive:false});
  function html(s){const e=document.createElement('span');e.textContent=s;return e.innerHTML;}
  function drawList(){list.innerHTML=designs.map(d=>`<button class="mount-card ${d===chosen?'active':''}" data-id="${html(d.id)}"><span class="swatch" style="background:linear-gradient(145deg,${html(d.colors.light)},${html(d.colors.coat)} 55%,${html(d.colors.dark)})"></span><span><span class="mount-name">${html(d.name)}</span><span class="mount-affinity">${html(d.affinity)}</span></span></button>`).join('');
    $$('.mount-card').forEach(b=>b.addEventListener('click',()=>selectMount(b.dataset.id,true)));}
  $('#count').textContent=designs.length;
  $('#rider').innerHTML=Object.entries(names).map(([id,name])=>`<option value="${id}">${name}</option>`).join('');
  function selectRider(id){riderId=id;$('#rider').value=id;if(rider)mount.torso.remove(rider.root);rider=Workshop.createRider(id,data.actorArt);mount.torso.add(rider.root);renderOnce();}
  function selectMount(id,selectAffinity){
    chosen=designs.find(d=>d.id===id)||designs[0]; if(mount)scene.remove(mount.root);
    mount=Workshop.createMount(chosen);scene.add(mount.root);rider=null;
    if(selectAffinity && byName[chosen.affinity]) riderId=byName[chosen.affinity];
    selectRider(riderId);drawList();
    $('#name').textContent=$('#stage-name').textContent=chosen.name;
    $('#affinity').textContent=$('#stage-affinity').textContent=chosen.affinity+' affinity';
    $('#description').textContent=chosen.description;lastContacts={};renderOnce();
  }
  $('#rider').addEventListener('change',e=>selectRider(e.target.value));
  function mode(mode){
    state.clip=mode;state.fraction=0;state.specialTime=-1;paused=false;last=0;
    if(mode==='move' && Math.hypot(state.x,state.z)<.01){state.z=1;$('#dir-z').value=100;}
    if(mode!=='move'){state.x=state.z=0;$('#dir-x').value=$('#dir-z').value=0;}
    $$('.btn[data-mode]').forEach(b=>b.classList.toggle('active',b.dataset.mode===mode));
    $('#play').textContent='Pause';renderOnce();
  }
  $$('.btn[data-mode]').forEach(b=>b.addEventListener('click',()=>mode(b.dataset.mode)));
  function setDirection(x,z){if(state.clip!=='move')mode('move');state.x=x;state.z=z;$('#dir-x').value=Math.round(x*100);$('#dir-z').value=Math.round(z*100);renderOnce();}
  $$('[data-dir]').forEach(b=>b.addEventListener('click',()=>{const [x,z]=b.dataset.dir.split(',').map(Number);setDirection(x,z);}));
  function sliders(){setDirection(Number($('#dir-x').value)/100,Number($('#dir-z').value)/100);}
  $('#dir-x').addEventListener('input',sliders);$('#dir-z').addEventListener('input',sliders);
  $('#play').addEventListener('click',()=>{if(paused&&(state.clip==='mount'||state.clip==='dismount')&&state.fraction>=1)state.fraction=0;paused=!paused;last=0;$('#play').textContent=paused?'Play':'Pause';});
  timeline.addEventListener('input',()=>{paused=true;$('#play').textContent='Play';state.fraction=Number(timeline.value)/1000;
    if(state.clip==='idle'||state.clip==='move')state.time=state.fraction*chosen.gait.cycle;renderOnce();});
  function soundLabel(){$('#sound-toggle').textContent=audioOn?'Sound on':'Sound off';}
  $('#sound-toggle').addEventListener('click',()=>{audioExplicit=true;audioOn=!audioOn;soundLabel();});
  function playSound(kind, explicit=false, automatic=false){
    if(silent)return;
    if(automatic&&!audioOn)return;
    if(!automatic&&(explicit || !audioExplicit))audioOn=true;
    soundLabel();if(!audioOn)return;
    const audio=new Audio('sounds/'+chosen.sounds[kind]+'.wav');audio.volume=kind==='tack'?.55:.78;
    audio.play().catch(()=>{$('#sound-note').textContent='Your browser blocked playback. Click a sound button to allow audio.';});
  }
  $$('[data-sound]').forEach(b=>b.addEventListener('click',()=>playSound(b.dataset.sound,true)));
  function special(){
    if(Math.hypot(state.x,state.z)>.025){$('#sound-note').textContent='Stop the mount first to perform its stationary call.';return;}
    if(state.clip!=='idle')mode('idle');state.specialTime=0;paused=false;last=0;$('#play').textContent='Pause';playSound('voice');
  }
  $('#special').addEventListener('click',special);
  window.addEventListener('keydown',e=>{const active=document.activeElement;const editing=active.tagName==='SELECT'||active.tagName==='TEXTAREA'||(active.tagName==='INPUT'&&active.type!=='range');if(e.code==='Space'&&!editing){e.preventDefault();special();}});
  function update(dt){
    if(!paused){state.time+=dt;if(state.specialTime>=0)state.specialTime+=dt;
      if(state.clip==='mount'||state.clip==='dismount') {state.fraction=Math.min(1,state.fraction+dt/motion[state.clip].seconds);if(state.fraction>=1){paused=true;$('#play').textContent='Play';}}
      else state.fraction=(state.time%chosen.gait.cycle)/chosen.gait.cycle;
    }
    frame=MountMotion.animate(mount,rider,motion,state);
    if(!paused&&state.clip==='move'&&frame.speed>.06)for(const c of frame.contacts){
      const old=lastContacts[c.key];if(old!==undefined&&old>.75&&c.phase<.25){playSound('step',false,true);if(c.key==='front_left'&&Math.random()<.4)playSound('tack',false,true);}lastContacts[c.key]=c.phase;
    }else lastContacts={};
    timeline.value=Math.round(state.fraction*1000);
    const duration=(state.clip==='mount'||state.clip==='dismount')?motion[state.clip].seconds:chosen.gait.cycle;
    $('#clock').textContent=(state.fraction*duration).toFixed(2)+' / '+duration.toFixed(2)+' s';
  }
  function renderOnce(){if(!mount||!rider)return;update(0);renderer.render(scene,camera);}
  function tick(ms){const dt=last?Math.min((ms-last)/1000,.05):0;last=ms;update(dt);renderer.render(scene,camera);requestAnimationFrame(tick);}
  resize();selectMount(chosen.id,false);
  if(state.clip==='move'){state.x=Number(params.get('x')||0);state.z=Number(params.get('z')||1);$('#dir-x').value=state.x*100;$('#dir-z').value=state.z*100;}
  $$('.btn[data-mode]').forEach(b=>b.classList.toggle('active',b.dataset.mode===state.clip));
  $('#play').textContent=paused?'Play':'Pause';
  window.mountWorkshop={data,getState:()=>({...state,mount:chosen.id,rider:riderId,frame}),setMode:mode,setDirection,selectMount:id=>selectMount(id,false),selectRider,render:renderOnce};
  requestAnimationFrame(tick);
})();
