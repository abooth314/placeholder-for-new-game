/* Preview-space gait and rider clips; outcomes and world movement are not simulated. */
const MountMotion = (() => {
  const V=Workshop.V;
  const clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
  const smooth=t=>{t=clamp(t,0,1);return t*t*(3-2*t);};
  const mix=(a,b,t)=>a+(b-a)*t;
  const wrap=t=>((t%1)+1)%1;
  function clipSample(clip,t) {
    t=clamp(t,0,1);
    const keys=clip.keys;
    let i=0; while(i<keys.length-2 && t>keys[i+1].t) i++;
    const a=keys[i], b=keys[i+1], f=smooth((t-a.t)/(b.t-a.t));
    const result={};
    for(const name of ['hip','left','right']) result[name]=a[name].map((v,j)=>mix(v,b[name][j],f));
    for(const name of ['reach','lean']) result[name]=mix(a[name],b[name],f);
    return result;
  }
  function specialEnvelope(time, spec) {
    if(time<0 || time>=spec.seconds) return 0;
    const t=time/spec.seconds;
    return t<spec.rise_until ? smooth(t/spec.rise_until) :
      t<spec.hold_until ? 1 : 1-smooth((t-spec.hold_until)/(1-spec.hold_until));
  }
  function gaitSample(t, phase, stance) {
    const p=wrap(t+phase);
    if(p<stance) return {phase:p,travel:.5-p/stance, lift:0, stance:true};
    const f=(p-stance)/(1-stance);
    return {phase:p,travel:-.5+smooth(f),lift:Math.sin(Math.PI*f),stance:false};
  }
  function bend(a,b,pole,l1,l2) {
    const ray=b.clone().sub(a), distance=Math.max(ray.length(),1e-6), dir=ray.multiplyScalar(1/distance);
    let normal=pole.clone().addScaledVector(dir,-pole.dot(dir));
    if(normal.lengthSq()<1e-8) normal=V(1,0,0).addScaledVector(dir,-dir.x);
    normal.normalize();
    const stretch=Math.max(1,distance/(l1+l2-.002)); l1*=stretch; l2*=stretch;
    const along=clamp((l1*l1+distance*distance-l2*l2)/(2*distance),-l1,l1);
    const outward=Math.sqrt(Math.max(0,l1*l1-along*along));
    return {point:a.clone().addScaledVector(dir,along).addScaledVector(normal,outward),stretch};
  }
  function moveFrame(g,a,b) {
    const ray=b.clone().sub(a), n=Math.max(ray.length(),.00001);
    g.position.copy(a); g.quaternion.setFromUnitVectors(V(0,0,1),ray.multiplyScalar(1/n));
    g.scale.set(1,1,n);
  }
  function localPose(d,key) {
    const span=d.body[0]+.58, stirrup=d.seat_y-.78;
    const hip=V(key.hip[0]*span,.99+(d.seat_y-.99)*key.hip[1],key.hip[2]);
    const foot=name=>{const v=key[name][1];return V(key[name][0]*span,.04+Math.min(v,1)*(stirrup-.04)+Math.max(0,v-1)*.88,key[name][2]);};
    return {hip,left:foot('left'),right:foot('right'),reach:key.reach,lean:key.lean};
  }
  function setRider(rider,pose,d,breath=0) {
    const p=rider.parts, hip=pose.hip;
    p.pelvis.position.copy(hip); p.torso.position.copy(hip); p.torso.rotation.x=pose.lean;
    const q=new THREE.Quaternion().setFromEuler(new THREE.Euler(pose.lean,0,0));
    const torsoPoint=(x,y,z)=>V(x,y,z).applyQuaternion(q).add(hip);
    p.head.position.copy(torsoPoint(0,.64,0)); p.head.quaternion.copy(q);
    let maxStretch=1;
    for(const [name,side] of [['left',-1],['right',1]]) {
      const upperStart=hip.clone().add(V(side*.17,-.015,0));
      const ankle=pose[name].clone().add(V(0,.09,0));
      const k=bend(upperStart,ankle,V(side*.12,.08,1),.45,.44); maxStretch=Math.max(maxStretch,k.stretch);
      moveFrame(p[`${name}_thigh`],upperStart,k.point); moveFrame(p[`${name}_shin`],k.point,ankle);
      p[`${name}_boot`].position.copy(pose[name]); p[`${name}_boot`].quaternion.identity(); p[`${name}_boot`].scale.set(1,1,1);
      const shoulder=torsoPoint(side*.26,.50,0);
      const relaxed=torsoPoint(side*.34,.01,.09);
      const mounted=V(side*.22,d.seat_y+.24,.38);
      const sideGrip=V(-d.body[0]-.09,d.seat_y+.12,side<0?.28:-.18);
      const seated=smooth(1-Math.abs(hip.x)/(d.body[0]+.58));
      const onRein=sideGrip.lerp(mounted,seated);
      const hand=relaxed.lerp(onRein,pose.reach);
      const handRay=hand.clone().sub(shoulder);
      if(handRay.length()>.735) hand.copy(shoulder).add(handRay.setLength(.735));
      const elbow=bend(shoulder,hand,V(side,0,-.35),.372,.371);
      maxStretch=Math.max(maxStretch,elbow.stretch);
      moveFrame(p[`${name}_upper_arm`],shoulder,elbow.point); moveFrame(p[`${name}_forearm`],elbow.point,hand);
      p[`${name}_hand`].position.copy(hand); p[`${name}_hand`].quaternion.copy(q);
    }
    p.head.rotation.z+=breath*.01;
    return maxStretch;
  }
  function animate(mount,rider,motion,state) {
    const d=mount.data, L=motion.locomotion, direction=V(state.x,0,state.z);
    const speed=Math.min(1,direction.length()); if(speed>0) direction.normalize();
    const special=speed<.025?specialEnvelope(state.specialTime,motion.stationary_special):0;
    const cycle=state.time/d.gait.cycle, idle=Math.sin(state.time*1.9);
    const restPhase=wrap(state.time/9), restStep=restPhase>.72&&restPhase<.84 ? Math.sin((restPhase-.72)/.12*Math.PI) : 0;
    const bounce=Math.sin(cycle*Math.PI*4)*L.body_bob*speed + idle*L.idle_breath*(1-speed);
    const rear=['horse','stag','ram'].includes(d.family) ? 1 : .43;
    mount.torso.position.set(0,bounce+special*.06,0);
    mount.torso.rotation.set(-special*motion.stationary_special.rear_angle*rear,0,
      Math.sin(cycle*Math.PI*2)*L.body_roll*speed + direction.x*.025*speed);
    mount.head.rotation.set(idle*L.idle_head-special*motion.stationary_special.head_toss,Math.sin(state.time*.7)*.035,0);
    mount.tail.rotation.y=Math.sin(state.time*1.35)*L.tail_sway;
    mount.root.updateMatrixWorld(true);
    const contacts=[];
    for(const leg of mount.legs) {
      const side=leg.side, front=leg.front;
      const phase=L.leg_phase[`${front?'front':'rear'}_${side<0?'left':'right'}`];
      const sample=gaitSample(cycle,phase,L.stance_fraction);
      const baseX=side*d.leg_width*1.25, baseZ=(front?1:-1)*d.body[2]*.62;
      const hip=V(baseX,d.body_y-.08,baseZ).applyMatrix4(mount.torso.matrix);
      const travel=sample.travel*d.gait.stride*speed;
      const foot=V(baseX+direction.x*travel,.12+sample.lift*d.gait.lift*speed,
                   baseZ+direction.z*travel);
      if(!front&&side<0) {foot.y+=restStep*.055*(1-speed)*(1-special);foot.z-=restStep*.04*(1-speed)*(1-special);}
      if(front && special) {foot.y+=motion.stationary_special.front_lift*special*rear; foot.z-=.12*special*rear;}
      const naturalLeg=d.body_y-.20, a=naturalLeg*.52, b=naturalLeg*.53;
      const knee=bend(hip,foot,V(side*.1,0,front?.65:-.75),a,b).point;
      Workshop.positionLink(leg.upper,hip,knee); Workshop.positionLink(leg.lower,knee,foot);
      leg.knee.position.copy(knee); leg.foot.position.copy(foot);
      leg.foot.rotation.x=-sample.lift*.18*speed;
      if(leg.group.userData.cuff) leg.group.userData.cuff.position.copy(knee);
      contacts.push({key:`${front?'front':'rear'}_${side<0?'left':'right'}`,phase:sample.phase,stance:sample.stance,foot:foot.toArray()});
    }
    let key;
    if(state.clip==='mount'||state.clip==='dismount') key=clipSample(motion[state.clip],state.fraction);
    else key=motion.mount.keys[motion.mount.keys.length-1];
    const pose=localPose(d,key);
    if(state.clip!=='mount'&&state.clip!=='dismount') {
      pose.hip.y+=Math.sin(cycle*Math.PI*4+.5)*.018*speed;
      pose.lean=direction.z*.045*speed+special*.12;
    }
    const stretch=setRider(rider,pose,d,idle);
    return {contacts,stretch,speed,special,hip:pose.hip.toArray()};
  }
  return {smooth,clipSample,specialEnvelope,gaitSample,localPose,animate};
})();
