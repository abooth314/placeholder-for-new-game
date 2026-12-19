/* Deterministic checks of the actual workshop evaluator, without a GPU or audio device. */
const fs=require('fs');
const path=require('path');
const vm=require('vm');
const assert=require('assert');
const root=path.resolve(__dirname,'../..');
global.THREE=require(path.join(__dirname,'vendor/three.min.js'));
const scripts=['model.js','animation.js'].map(n=>fs.readFileSync(path.join(__dirname,n),'utf8')).join('\n');
vm.runInThisContext(scripts+'\nglobalThis.mountTestApi={Workshop,MountMotion};');
const {Workshop,MountMotion}=global.mountTestApi;
const read=n=>JSON.parse(fs.readFileSync(path.join(root,n),'utf8'));
const designs=read('assets/mounts/designs.json').mounts;
const motion=read('assets/mounts/motion.json');
const art=read('assets/core/actor_art.json');
const classes=['swordsman','archer','cleric','arcanist','oathkeeper','infiltrator'];
const near=(a,b,e=1e-7)=>Math.abs(a-b)<e;
let maxStretch=0,minBackClearance=Infinity,samples=0,gaitSamples=0;

for(const clipName of ['mount','dismount']) {
  const clip=motion[clipName];
  for(const key of clip.keys) {
    const actual=MountMotion.clipSample(clip,key.t);
    for(const field of ['hip','left','right']) for(let j=0;j<3;j++) assert(near(actual[field][j],key[field][j]));
  }
  for(const key of clip.keys.slice(1,-1)) {
    const a=MountMotion.clipSample(clip,key.t-1e-6), b=MountMotion.clipSample(clip,key.t+1e-6);
    for(const field of ['hip','left','right']) for(let j=0;j<3;j++) assert(near(a[field][j],b[field][j],1e-5));
  }
}
const L=motion.locomotion;
for(const phase of Object.values(L.leg_phase)) for(let i=0;i<101;i++) {
  const t=i/100, a=MountMotion.gaitSample(t,phase,L.stance_fraction), b=MountMotion.gaitSample(t+1,phase,L.stance_fraction);
  assert(near(a.travel,b.travel));assert(near(a.lift,b.lift));assert(a.lift>=-1e-7);
  if(a.stance)assert(near(a.lift,0));
}
assert(near(MountMotion.specialEnvelope(0,motion.stationary_special),0));
assert(near(MountMotion.specialEnvelope(motion.stationary_special.seconds,motion.stationary_special),0));
assert(near(MountMotion.specialEnvelope(.7,motion.stationary_special),1));

for(const d of designs) {
  const mount=Workshop.createMount(d);
  assert.strictEqual(mount.legs.length,4);
  for(const id of classes) {
    const rider=Workshop.createRider(id,art);mount.torso.add(rider.root);
    for(const clip of ['mount','dismount']) for(let i=0;i<=100;i++) {
      const fraction=i/100, sample=MountMotion.clipSample(motion[clip],fraction), pose=MountMotion.localPose(d,sample);
      assert(pose.left.y>=.039&&pose.right.y>=.039,`${d.id}: boot below preview ground`);
      for(const foot of [pose.left,pose.right]) {
        const q=(foot.x/d.body[0])**2+(foot.z/d.body[2])**2;
        if(q<1) {
          const clearance=foot.y-(d.body_y+d.body[1]*Math.sqrt(1-q));
          minBackClearance=Math.min(minBackClearance,clearance);
          assert(clearance>.025,`${d.id}: boot penetrates the approximate body during ${clip}`);
        }
      }
      const f=MountMotion.animate(mount,rider,motion,{clip,fraction,time:0,x:0,z:0,specialTime:-1});
      assert(Number.isFinite(f.stretch));maxStretch=Math.max(maxStretch,f.stretch);samples++;
      for(const c of f.contacts) assert(c.foot.every(Number.isFinite)&&c.foot[1]>=.1199);
    }
    mount.torso.remove(rider.root);
  }
  const rider=Workshop.createRider('swordsman',art);mount.torso.add(rider.root);
  const pose=(x,z,specialTime=-1)=>MountMotion.animate(mount,rider,motion,{clip:'move',fraction:0,time:d.gait.cycle*.2,x,z,specialTime});
  const a=pose(1,1),b=pose(Math.SQRT1_2,Math.SQRT1_2);
  a.contacts.forEach((foot,i)=>foot.foot.forEach((v,j)=>assert(near(v,b.contacts[i].foot[j],1e-6))));
  for(const [x,z] of [[0,1],[0,-1],[-1,0],[1,0],[.6,.8],[-.6,.8],[.6,-.8],[-.6,-.8]]) {
    for(let i=0;i<80;i++) {
      const f=MountMotion.animate(mount,rider,motion,{clip:'move',fraction:0,time:d.gait.cycle*i/80,x,z,specialTime:-1});
      assert(near(f.speed,1));
      for(const c of f.contacts)assert(c.foot.every(Number.isFinite)&&c.foot[1]>=.1199);
      gaitSamples++;
    }
  }
  const still=pose(0,0), call=pose(0,0,.7), movingCall=pose(0,1,.7);
  assert(call.special>.99&&near(movingCall.special,0));
  assert(call.contacts.find(c=>c.key==='front_left').foot[1]>still.contacts.find(c=>c.key==='front_left').foot[1]);
}
assert(maxStretch<1.04,`Rider limb stretch ${maxStretch.toFixed(3)} exceeds preview tolerance`);
const report={status:'passed',mounts:designs.length,riders:classes.length,clip_samples:samples,gait_samples:gaitSamples,
  max_rider_limb_stretch:Number(maxStretch.toFixed(4)),min_boot_body_clearance_m:Number(minBackClearance.toFixed(4)),
  checks:['clip continuity','foot and approximate body clearance','directional normalization','gait phase continuity','stationary special']};
const reportPath=path.join(root,'out/mount-atelier/motion-test.json');fs.mkdirSync(path.dirname(reportPath),{recursive:true});
fs.writeFileSync(reportPath,JSON.stringify(report,null,2)+'\n');console.log(JSON.stringify(report));
