/* Procedural mount and native-actor-art workshop models. No game runtime imports. */
const Workshop = (() => {
  const V = (x=0,y=0,z=0) => new THREE.Vector3(x,y,z);
  const sphereGeometry = new THREE.SphereGeometry(1, 20, 14);
  const boxGeometry = new THREE.BoxGeometry(1, 1, 1);
  const materials = new Map();
  function material(color, options={}) {
    const k = color + JSON.stringify(options);
    if (!materials.has(k)) materials.set(k, new THREE.MeshStandardMaterial({
      color, roughness: options.metal ? .46 : .84, metalness: options.metal ? .56 : .02,
      side: options.double ? THREE.DoubleSide : THREE.FrontSide,
      transparent: !!options.opacity, opacity: options.opacity || 1
    }));
    return materials.get(k);
  }
  function mesh(parent, geometry, mat) {
    const result = new THREE.Mesh(geometry, mat);
    result.castShadow = true; result.receiveShadow = true; parent.add(result); return result;
  }
  function ellipsoid(parent, pos, scale, mat, rotation) {
    const m = mesh(parent, sphereGeometry, mat); m.position.set(...pos); m.scale.set(...scale);
    if (rotation) m.rotation.set(...rotation); return m;
  }
  function box(parent, pos, size, mat, rotation) {
    const m = mesh(parent, boxGeometry, mat); m.position.set(...pos); m.scale.set(...size);
    if (rotation) m.rotation.set(...rotation); return m;
  }
  function cylinder(parent, a, b, r0, r1, mat, sides=10) {
    const geometry = new THREE.CylinderGeometry(r1, r0, 1, sides, 1);
    const m = mesh(parent, geometry, mat); positionLink(m, V(...a), V(...b)); return m;
  }
  function positionLink(m, a, b) {
    const d = b.clone().sub(a), length = Math.max(.00001, d.length());
    m.position.copy(a).add(b).multiplyScalar(.5);
    m.quaternion.setFromUnitVectors(V(0,1,0), d.multiplyScalar(1/length));
    m.scale.y = length;
  }
  function tube(parent, coords, radius, mat, segments=24, radial=7) {
    const path = new THREE.CatmullRomCurve3(coords.map(p => V(...p)));
    return mesh(parent, new THREE.TubeGeometry(path, segments, radius, radial, false), mat);
  }
  function tapered(parent, coords, radius, mat, segments=24, radial=8) {
    const path=new THREE.CatmullRomCurve3(coords.map(p=>V(...p)));
    const frames=path.computeFrenetFrames(segments,false), verts=[], indices=[];
    for(let i=0;i<=segments;i++) {
      const p=path.getPointAt(i/segments), r=radius*(1-.97*i/segments);
      for(let j=0;j<=radial;j++) {
        const angle=j/radial*Math.PI*2;
        const n=frames.normals[i].clone().multiplyScalar(Math.cos(angle)).addScaledVector(frames.binormals[i],Math.sin(angle));
        const v=p.clone().addScaledVector(n,r);verts.push(v.x,v.y,v.z);
      }
    }
    for(let i=0;i<segments;i++) for(let j=0;j<radial;j++) {
      const a=i*(radial+1)+j,b=a+radial+1;indices.push(a,b,a+1,b,b+1,a+1);
    }
    const geo=new THREE.BufferGeometry();geo.setAttribute('position',new THREE.Float32BufferAttribute(verts,3));geo.setIndex(indices);geo.computeVertexNormals();
    return mesh(parent,geo,mat);
  }
  function triangle(parent, points, mat) {
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute('position', new THREE.Float32BufferAttribute(points.flat(), 3));
    geometry.computeVertexNormals(); return mesh(parent, geometry, mat);
  }
  function saddle(parent, d, m) {
    const w=d.body[0], y=d.seat_y, cloth=m.cloth, trim=m.trim, leather=m.leather;
    // Conforming blanket, with shaped, hanging skirts on both sides.
    ellipsoid(parent,[0,y-.18,-.03],[w*.97,.12,.64],cloth);
    for (const s of [-1,1]) {
      const x=s*(w*.92);
      const front=.48, rear=-.55, bottom=y-(d.details.includes('long-cloth')?.63:.45);
      const points=[[s*.12,y-.13,rear],[x,y-.23,rear-.03],[x*1.02,bottom,rear+.05],
                    [s*.12,y-.13,front],[x,y-.23,front],[x*1.02,bottom,front-.10]];
      triangle(parent,[points[0],points[1],points[3],points[3],points[1],points[4],points[1],points[2],points[4],points[4],points[2],points[5]],cloth);
      tube(parent,[[x*1.025,bottom,rear+.05],[x*1.03,bottom-.015,-.05],[x*1.025,bottom,front-.10]],.016,trim,16,6);
      for (let j=0;j<5;j++) ellipsoid(parent,[s*(w*.94+.012),y-.28,-.42+j*.20],[.025,.025,.025],trim);
      // Girth, stirrup leather and solid stirrup loop.
      tube(parent,[[s*.20,y-.08,-.05],[s*(w+.03),y-.31,-.05],[s*(w*.80),d.body_y-.46,-.05]],.035,leather,18,7);
      const sx=s*(w+.13), sy=y-.78;
      cylinder(parent,[s*(w*.64),y-.14,.16],[sx,sy+.10,.16],.027,.027,leather,7);
      tube(parent,[[sx,sy+.10,.03],[sx,sy-.06,.03],[sx,sy-.08,.27],[sx,sy+.10,.27]],.025,m.metal,20,6);
      if (d.details.includes('bedroll')) {
        cylinder(parent,[s*.08,y+.04,-.52],[s*(w*.72),y-.08,-.52],.115,.115,m.light);
        cylinder(parent,[s*.08,y+.04,-.48],[s*(w*.72),y-.08,-.48],.012,.012,leather,7);
      }
    }
    ellipsoid(parent,[0,y-.045,.02],[.31,.105,.36],leather);
    ellipsoid(parent,[0,y+.015,-.30],[.30,.12,.11],leather,[-.20,0,0]);
    ellipsoid(parent,[0,y+.025,.33],[.24,.13,.10],leather,[.20,0,0]);
    cylinder(parent,[0,y+.04,.31],[0,y+.17,.34],.065,.045,m.trim,8);
    ellipsoid(parent,[0,y+.17,.34],[.075,.035,.065],m.trim);
  }
  function bridle(parent, d, m, x, y, z, width) {
    for (const s of [-1,1]) {
      tube(parent,[[s*width*.74,.17,.02],[s*(width+.015),.06,.12],[s*(width*.74),-.18,.31]],.021,m.leather,16,6);
      ellipsoid(parent,[s*(width+.02),-.09,.24],[.038,.038,.038],m.trim);
      // Long rein line to the front of the saddle. It remains a preview prop.
      const root=[s*width,-.09,.23], mid=[s*(width+.10),-.22,-.18];
      const end=[s*.22,d.seat_y-y+.18,-z+.30];
      tube(parent,[root,mid,end],.012,m.leather,24,5);
    }
    tube(parent,[[-width*.76,-.17,.32],[0,-.22,.36],[width*.76,-.17,.32]],.026,m.leather,16,6);
  }
  function face(parent, d, m) {
    const family=d.family, horse=family==='horse', stag=family==='stag', ram=family==='ram';
    const cat=family==='lynx'||family==='panther', boar=family==='boar', drake=family==='drake';
    const width=cat?.34:boar?.34:drake?.31:ram?.31:.25;
    ellipsoid(parent,[0,0,0],[width,cat?.29:.32,cat?.34:(horse||stag)?.24:.29],m.coat);
    if (horse || stag) {
      cylinder(parent,[0,-.05,.13],[0,-.31,.43],width*.78,width*.56,m.coat,12);
      ellipsoid(parent,[0,-.31,.43],[width*.60,.12,.14],m.light);
      for (const s of [-1,1]) {
        ellipsoid(parent,[s*.08,-.30,.55],[.026,.019,.014],m.dark);
        cylinder(parent,[s*.13,.23,-.05],[s*.20,.51,-.10],.075,.018,m.coat,7);
        cylinder(parent,[s*.14,.28,-.03],[s*.19,.46,-.07],.035,.008,m.light,7);
      }
      if (horse) {
        // Short individual locks break up the mane silhouette.
        for(let i=0;i<9;i++) tapered(parent,[[0,.30-i*.055,-.16-i*.075],[.03,.22-i*.06,-.27-i*.075],[.04,.10-i*.055,-.32-i*.075]],.065,m.mane,12,6);
      }
    } else if (cat) {
      ellipsoid(parent,[0,-.15,.25],[.29,.16,.20],m.light);
      ellipsoid(parent,[0,-.12,.42],[.085,.06,.05],m.dark);
      for (const s of [-1,1]) {
        cylinder(parent,[s*.23,.16,-.08],[s*.35,.45,-.12],.115,.012,m.coat,7);
        cylinder(parent,[s*.25,.24,-.04],[s*.31,.39,-.08],.055,.008,m.light,6);
        if(family==='lynx') cylinder(parent,[s*.34,.40,-.12],[s*.39,.64,-.14],.025,.002,m.dark,6);
        if(family==='panther') cylinder(parent,[s*.16,-.17,.37],[s*.16,-.34,.38],.038,.005,m.light,8);
        for(let k=0;k<3;k++) cylinder(parent,[s*.19,-.16,.36],[s*(.45+.025*k),-.13+.065*k,.43],.006,.002,m.light,5);
      }
    } else if (ram) {
      ellipsoid(parent,[0,-.16,.24],[.23,.27,.29],m.dark,[-.22,0,0]);
      ellipsoid(parent,[0,-.30,.45],[.20,.13,.13],m.light);
      for (const s of [-1,1]) {
        tapered(parent,[[s*.22,.10,-.07],[s*.43,.22,-.04],[s*.57,.08,.07],[s*.55,-.16,.17],[s*.40,-.24,.27],[s*.29,-.12,.30]],.13,m.trim,36,10);
        for(let i=0;i<6;i++) ellipsoid(parent,[s*.27,.17-i*.08,-.03],[.065,.034,.075],m.light,[0,0,s*.2]);
      }
      cylinder(parent,[0,-.33,.30],[0,-.57,.27],.075,.01,m.mane,8);
    } else if (boar) {
      ellipsoid(parent,[0,-.13,.25],[.31,.25,.34],m.coat,[-.26,0,0]);
      ellipsoid(parent,[0,-.26,.51],[.25,.15,.16],m.dark);
      for(const s of [-1,1]) {
        ellipsoid(parent,[s*.10,-.25,.65],[.048,.034,.018],m.light);
        tapered(parent,[[s*.22,-.22,.32],[s*.37,-.16,.42],[s*.40,.02,.40],[s*.34,.15,.32]],.075,m.light,22,8);
        cylinder(parent,[s*.20,.15,-.05],[s*.33,.36,-.17],.10,.008,m.coat,7);
      }
      for(let i=0;i<7;i++) cylinder(parent,[0,.20-i*.05,-.15-i*.08],[0,.47-i*.045,-.20-i*.08],.055,.003,m.mane,6);
    } else if (drake) {
      ellipsoid(parent,[0,-.10,.28],[.28,.19,.39],m.coat);
      ellipsoid(parent,[0,-.19,.52],[.23,.11,.20],m.light);
      for(const s of [-1,1]) {
        tapered(parent,[[s*.20,.20,-.06],[s*.32,.40,-.16],[s*.34,.50,-.45]],.095,m.trim,20,8);
        ellipsoid(parent,[s*.18,-.04,.54],[.028,.020,.028],m.dark);
        for(let i=0;i<3;i++) cylinder(parent,[s*.20,-.15,.28+i*.10],[s*.24,-.23,.30+i*.10],.025,.002,m.light,6);
      }
    }
    for (const s of [-1,1]) {
      const ex=s*(width*.96), ez=cat?.18:.12;
      ellipsoid(parent,[ex,.055,ez],[.055,.050,.040],m.dark);
      ellipsoid(parent,[ex+s*.011,.060,ez+.016],[.032,.031,.023],m.eye);
      ellipsoid(parent,[ex+s*.025,.061,ez+.021],[.012,.022,.012],m.dark);
      ellipsoid(parent,[ex+s*.029,.073,ez+.028],[.006,.006,.006],m.white);
      ellipsoid(parent,[s*(width*.95),.13,.12],[.075,.030,.075],m.coat,[0,0,-s*.16]);
    }
    if (stag) for (const s of [-1,1]) {
      const paths=[[[s*.14,.28,-.08],[s*.24,.55,-.08],[s*.44,.80,-.13],[s*.62,1.02,-.10]],
        [[s*.27,.57,-.08],[s*.53,.63,.09],[s*.65,.76,.16]],
        [[s*.41,.76,-.12],[s*.42,.98,.10]],[[s*.51,.88,-.11],[s*.50,1.12,-.08]],
        [[s*.57,.95,-.10],[s*.76,1.10,-.17]]];
      paths.forEach((p,i)=>tapered(parent,p,i===0?.065:.036,m.trim,18,7));
    }
    if(d.details.includes('crystals')) for(const s of [-1,1]) {
      cylinder(parent,[s*.12,.18,-.04],[s*.25,.58,-.13],.075,.002,m.trim,5);
      cylinder(parent,[s*.25,.58,-.13],[s*.31,.70,-.18],.026,.001,m.light,5);
    }
    bridle(parent,d,m,0,d.head[1],d.head[0],width);
    if (d.details.includes('barding')) {
      ellipsoid(parent,[0,.13,.08],[width*.85,.22,.19],m.metal);
      cylinder(parent,[0,.29,.08],[0,-.14,.32],.035,.025,m.trim,7);
      if(d.details.includes('sunburst')) for(let i=-2;i<=2;i++)
        cylinder(parent,[0,.28,-.03],[i*.085,.53-Math.abs(i)*.035,-.05],.028,.004,m.trim,6);
      else cylinder(parent,[0,.28,-.10],[0,.54,-.25],.055,.005,m.trim,7);
    }
  }
  function createLeg(parent,d,m,side,front) {
    const group=new THREE.Group(); parent.add(group);
    const slender=d.family==='horse'||d.family==='stag';
    const upper=mesh(group,new THREE.CylinderGeometry(slender?.09:.12,slender?.14:.16,1,12),m.coat);
    const lower=mesh(group,new THREE.CylinderGeometry(slender?.06:.085,slender?.085:.11,1,10),m.coat);
    const knee=ellipsoid(group,[0,0,0],slender?[.092,.105,.09]:[.12,.12,.12],m.coat);
    const foot=new THREE.Group(); group.add(foot);
    const cat=d.family==='lynx'||d.family==='panther', drake=d.family==='drake';
    ellipsoid(foot,[0,0,.045],[cat?.18:slender?.105:.135,cat?.105:.10,cat?.21:.14],m.dark);
    if(cat||drake) for(let i=-1;i<=1;i++) {
      ellipsoid(foot,[i*.095,-.018,.15],[.060,.065,.09],m.coat);
      if(drake) cylinder(foot,[i*.095,.01,.20],[i*.095,-.025,.29],.028,.002,m.light,6);
    } else {
      box(foot,[0,-.085,.09],[slender?.19:.24,.055,.20],m.dark);
      if(d.family!=='horse') box(foot,[0,-.075,.19],[.018,.06,.06],m.light);
    }
    if(d.details.includes('barding') || d.details.includes('field-plate')) {
      const cuff=ellipsoid(group,[0,0,0],slender?[.11,.045,.11]:[.14,.055,.14],m.metal); group.userData.cuff=cuff;
    }
    return {group,upper,lower,knee,foot,side,front};
  }
  function decorations(parent,d,m) {
    const b=d.body, y=d.body_y;
    if(d.details.includes('fleece')) {
      for(let row=0;row<5;row++) for(let col=0;col<11;col++) for(const s of [-1,1]) {
        const z=-.76+col*.16+(row%2)*.06, yy=y-.29+row*.14;
        const x=s*(b[0]*Math.sqrt(Math.max(.1,1-Math.pow((yy-y)/b[1],2)))*.91);
        ellipsoid(parent,[x,yy,z],[.078,.085,.085],row%2?m.light:m.mane);
      }
    }
    if(d.details.includes('dapples')||d.details.includes('rosettes')) {
      for(const s of [-1,1]) for(let i=0;i<24;i++) {
        const z=-.69+(i%8)*.18, yy=y-.20+Math.floor(i/8)*.16;
        const x=s*(b[0]*Math.sqrt(Math.max(.12,1-Math.pow((yy-y)/b[1],2)))*.99);
        ellipsoid(parent,[x,yy,z],[.012,.022+(i%3)*.005,.035],d.details.includes('dapples')?m.light:m.dark);
      }
    }
    if(d.details.includes('scales')) {
      for(const s of [-1,1]) for(let row=0;row<4;row++) for(let i=0;i<9;i++) {
        const z=-.72+i*.18+(row%2)*.08, yy=y-.27+row*.15;
        const x=s*(b[0]*Math.sqrt(Math.max(.12,1-Math.pow((yy-y)/b[1],2)))*.98);
        const scale=mesh(parent,new THREE.OctahedronGeometry(1), (i+row)%3===0?m.light:m.coat);
        scale.position.set(x,yy,z);scale.scale.set(.023,.060,.085);scale.rotation.x=.35;scale.rotation.z=s*.15;
      }
    }
    if(d.details.includes('stars')) for(const s of [-1,1]) for(let i=0;i<5;i++) {
      const z=-.62+i*.27, yy=y+.06+(i%2)*.15, x=s*(b[0]+.016);
      cylinder(parent,[x,yy-.045,z],[x,yy+.045,z],.009,.009,m.trim,5);
      cylinder(parent,[x,yy,z-.045],[x,yy,z+.045],.009,.009,m.trim,5);
    }
    if(d.details.includes('barding')||d.details.includes('field-plate')) for(const s of [-1,1]) {
      for(let i=0;i<3;i++) {
        const z=.63-i*.18;
        ellipsoid(parent,[s*(b[0]*.88),y+.03,z],[.055,.29,.18],m.metal,[s*.12,0,0]);
        ellipsoid(parent,[s*(b[0]*.96),y+.08,z+.03],[.014,.025,.025],m.trim);
      }
    }
    if(d.details.includes('bells')) for(const s of [-1,1]) {
      cylinder(parent,[s*.30,d.seat_y-.20,.51],[s*.39,d.seat_y-.42,.64],.025,.025,m.leather,7);
      ellipsoid(parent,[s*.39,d.seat_y-.43,.64],[.07,.09,.07],m.trim);
    }
  }
  function wings(parent,d,m) {
    if(!d.details.includes('folded-wings')) return;
    const b=d.body,y=d.body_y;
    for(const s of [-1,1]) {
      const a=[s*(b[0]*.65),y+.30,.55], b1=[s*(b[0]+.42),y+.52,-.20],
            c=[s*(b[0]+.33),y+.20,-1.03], e=[s*(b[0]*.82),y+.13,-.68];
      triangle(parent,[a,b1,c,a,c,e],m.wing);
      for(const pair of [[a,b1],[b1,c],[a,c],[a,e]]) cylinder(parent,pair[0],pair[1],.035,.022,m.dark,7);
      for(let i=0;i<4;i++) {
        const f=i/4; cylinder(parent,[a[0]*(1-f)+e[0]*f,a[1]*(1-f)+e[1]*f,a[2]*(1-f)+e[2]*f],
          [b1[0]*(1-f)+c[0]*f,b1[1]*(1-f)+c[1]*f,b1[2]*(1-f)+c[2]*f],.015,.009,m.light,6);
      }
    }
  }
  function createMount(d) {
    const root=new THREE.Group(), torso=new THREE.Group(); root.add(torso);
    const C=d.colors;
    const m={}; for(const key of ['coat','light','dark','mane','leather','eye']) m[key]=material(C[key]);
    m.cloth=material(C.cloth,{double:true});
    m.metal=material(C.metal,{metal:true}); m.trim=material(C.trim,{metal:true});
    m.white=material('#f3ede0'); m.wing=material(C.light,{double:true});
    const b=d.body, y=d.body_y;
    ellipsoid(torso,[0,y,0],b,m.coat);
    ellipsoid(torso,[0,y+.04,.57],[b[0]*.92,b[1]*1.05,b[2]*.43],m.coat);
    ellipsoid(torso,[0,y-.01,-.59],[b[0]*.98,b[1]*.93,b[2]*.43],m.coat);
    ellipsoid(torso,[0,y-.34,.07],[b[0]*.72,.18,b[2]*.68],m.light);
    const isHorse=d.family==='horse'||d.family==='stag';
    const neckStart=[0,y+.02,.54], neckEnd=[0,d.head[1]-.13,d.head[0]-.20];
    cylinder(torso,neckStart,neckEnd,isHorse?.37:.34,isHorse?.24:.30,m.coat,14);
    if(isHorse) ellipsoid(torso,[0,(y+d.head[1])*.5,.70],[.31,.51,.27],m.coat,[-.43,0,0]);
    const head=new THREE.Group(); head.position.set(0,d.head[1],d.head[0]); torso.add(head); face(head,d,m);
    decorations(torso,d,m); wings(torso,d,m); saddle(torso,d,m);
    const tail=new THREE.Group(); tail.position.set(0,y+.12,-b[2]*.91); torso.add(tail);
    if(d.family==='lynx') {
      tube(tail,[[0,0,0],[.03,-.12,-.22],[.08,-.14,-.43]],.12,m.mane,16,8);
    } else if(d.family==='panther'||d.family==='drake') {
      tube(tail,[[0,0,0],[0,-.13,-.38],[.09,-.22,-.77],[.20,-.12,-1.08],[.15,.08,-1.24]],d.family==='drake'?.085:.065,m.coat,32,8);
      if(d.family==='drake') cylinder(tail,[.15,.05,-1.20],[.17,.11,-1.43],.10,.003,m.trim,6);
    } else if(d.family==='boar') {
      tube(tail,[[0,0,0],[.04,-.10,-.23],[.14,-.06,-.28],[.17,.04,-.22],[.11,.08,-.16]],.035,m.mane,24,7);
    } else {
      for(let i=-2;i<=2;i++) tube(tail,[[i*.025,0,0],[i*.045,-.18,-.22],[i*.06,-.55,-.40],[i*.08,-.67,-.47]],.055,m.mane,20,7);
    }
    const legs=[]; for(const front of [true,false]) for(const side of [-1,1]) legs.push(createLeg(root,d,m,side,front));
    return {root,torso,head,tail,legs,data:d};
  }
  function actorPart(parent,p) {
    const color='#'+p.color.map(c=>Math.round(c*255).toString(16).padStart(2,'0')).join('');
    const mat=material(color, {metal:false});
    if(p.primitive==='ellipsoid') return ellipsoid(parent,p.center,p.size,mat);
    if(p.primitive==='box') return box(parent,p.center,p.size,mat);
    if(p.primitive==='beam') return cylinder(parent,p.center,p.end,p.size[0],p.size[0],mat,p.sides||8);
    if(p.primitive==='cone') {
      return cylinder(parent,p.center,[p.center[0],p.center[1]+p.size[1],p.center[2]],p.size[0],p.size[2],mat,p.sides||8);
    }
    return null;
  }
  function createRider(id, art) {
    const recipe=art.visuals.find(v=>v.id===`core:${id}_pose`);
    if(!recipe) throw new Error('Missing actor recipe: '+id);
    const root=new THREE.Group(), parts={};
    for(const name of ['pelvis','torso','head','left_thigh','left_shin','left_boot','right_thigh','right_shin','right_boot','left_upper_arm','left_forearm','left_hand','right_upper_arm','right_forearm','right_hand']) {
      parts[name]=new THREE.Group(); root.add(parts[name]);
    }
    for(const p of recipe.parts) {
      if(['pelvis','torso','head'].includes(p.joint)) actorPart(parts[p.joint],p);
      else for(const side of ['left','right']) {
        const g=parts[`${side}_${p.joint}`]; if(g) actorPart(g,p);
      }
    }
    return {root,parts,id};
  }
  return {V, material, createMount, createRider, positionLink, ellipsoid, cylinder};
})();
