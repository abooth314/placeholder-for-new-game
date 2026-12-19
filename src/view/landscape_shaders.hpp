#pragma once

namespace curved {

inline constexpr const char *landscape_vertex_glsl = R"GLSL(
layout(location=2) in vec3 aGround;
layout(location=3) in vec4 aSurface;
layout(location=4) in vec3 aGate;
layout(location=5) in vec4 aRegional;
uniform float uWaterStart;
out vec3 vGround,vGate,vLight;
out vec4 vSurface,vRegional;
flat out float vWater;
void ground_vertex(vec4 q) {
    gl_Position=vec4(uProjection.xy*q.yz+uProjection.zw*q.w,uDepth.x*q.w-uDepth.y*q.x,q.w);
    vGround=aGround;
    vGate=aGate;
    vSurface=aSurface;
    vRegional=aRegional;
    vWater=step(uWaterStart,float(gl_VertexID));
    vLight=lit(vec3(1.),q);
    vFog=haze(q,uL,65.,200.);
}
)GLSL";

inline constexpr const char *landscape_fragment_glsl = R"GLSL(#version 330 core
in vec3 vGround,vGate,vLight;
in vec4 vSurface,vRegional;
in float vFog;
flat in float vWater;
uniform vec3 uFogColor,uGrassColor,uRoadColor,uWaterColor,uHydrology; // Rivers, water level, flood line.
uniform vec4 uLandscape; // Seed phase, keep scale, moor, closed ground.
uniform vec4 uTrailMapping; // Fermi origin and inverse spans. Zero span inverse selects vertex coverage.
uniform sampler2D uTrailMask;
uniform float uL,uSpherical,uFlat,uSceneTime,uAuthoredGround,uGrassBlades,uFeatureScale;
uniform float uSuspendedLand,uTerrainCut;
out vec4 outColor;

const uvec3 cellStride=uvec3(0x9e3779b9u,0x85ebca6bu,0xc2b2ae35u);
uint cell_key(ivec3 cell) {
    uvec3 key=uvec3(cell)*cellStride;
    return key.x+key.y+key.z;
}
vec4 hash_cells(uvec4 key) {
    key=(key^(key>>16u))*0x7feb352du;
    key=(key^(key>>15u))*0x846ca68bu;
    return vec4((key^(key>>16u))>>8u)*(1./16777216.);
}
float field(vec3 point,float pixel) {
    // Fade an octave before its lattice is too fine for the pixel footprint.
    float fade=smoothstep(.22,.60,pixel);
    if(fade>=1.) return .5;
    vec3 cell=floor(point),f=point-cell;
    f=f*f*(3.-2.*f);
    // Shared corners use identical integer keys on both sides of each cell.
    uvec4 pair=uvec4(cell_key(ivec3(cell)))+uvec4(0u,cellStride.x,cellStride.y,cellStride.x+cellStride.y);
    vec4 values=mix(hash_cells(pair),hash_cells(pair+cellStride.z),f.z);
    return mix(mix(mix(values.x,values.y,f.x),mix(values.z,values.w,f.x),f.y),.5,fade);
}
float footprint(vec3 point) {
    return max(length(dFdx(point)),length(dFdy(point)));
}
float ink(float coordinate,float start,float finish,float pixel) {
    float edge=min(pixel,.68);
    return 1.-smoothstep(start-edge,finish+edge,coordinate);
}
float moor_trails(vec3 base,float across,float ragged,float pixel) {
    float along=uL*(uFlat>.5?base.y:uSpherical>.5?atan(base.y,base.z):atanh(clamp(base.y/base.z,-.9999,.9999)));
    along/=uFeatureScale;
    across/=uFeatureScale;
    pixel/=uFeatureScale;
    float v=abs(along), u=abs(across);
    float barrow=ink(abs(across-.46*sin((v-19.)*.30))+ragged*.55,.83,1.49,pixel)*
                 smoothstep(18.35,19.35,v)*(1.-smoothstep(27.,33.,v));
    float mausoleum=ink(v+ragged*.51,1.12,1.79,pixel)*smoothstep(43.45,44.20,across)*
                    (1.-smoothstep(52.,58.,across));
    float cemetery=step(across*along,0.)*ink(abs(u-22.)+ragged*.5,.64,1.11,pixel)*
                   smoothstep(6.,9.5,v)*(1.-smoothstep(11.15,12.35,v));
    return max(barrow,max(mausoleum,cemetery));
}
float stonework(vec2 metres,vec2 pixel,float chips,float grain) {
    vec2 cell=metres/vec2(.54,.34);
    cell.y+=(chips-.5)*.12;
    cell.x+=.5*mod(floor(cell.y),2.)+(grain-.5)*.035;
    vec2 edge=.5-abs(fract(cell)-.5);
    float seam=min(edge.x,edge.y);
    float detail=max(pixel.x/.54,pixel.y/.34);
    float block=smoothstep(.035,.090+detail*.6,seam);
    float shade=hash_cells(uvec4(cell_key(ivec3(ivec2(floor(cell)),0)))).x;
    return mix(mix(.80,.91+.16*shade,block),.92,smoothstep(.23,.75,detail));
}

vec4 ground_stamp(vec2 cell) {
    uint key=cell_key(ivec3(ivec2(cell),0));
    return hash_cells(uvec4(key)+uvec4(13u,101u,421u,977u));
}

vec2 ground_detail(vec2 metres,float pixel,float frequency) {
    // Filter albedo and the analytical slope of a small surface relief together.
    float fade=1.-smoothstep(.18,.60,pixel*frequency);
    if(fade<=0.) return vec2(0.);
    vec2 p=mat2(.79,.613,-.613,.79)*metres*frequency;
    vec2 f=fract(p), weight=f*f*(3.-2.*f);
    uint key=cell_key(ivec3(ivec2(floor(p)),0));
    vec4 v=hash_cells(uvec4(key)+uvec4(0u,cellStride.x,cellStride.y,cellStride.x+cellStride.y));
    vec2 row=mix(v.xz,v.yw,weight.x);
    vec2 slope=6.*f*(1.-f)*vec2(mix(v.y-v.x,v.w-v.z,weight.y),row.y-row.x);
    return vec2(mix(row.x,row.y,weight.y)-.5,dot(slope,vec2(-.36,.48)))*fade;
}

float grass_blade(vec2 p,float bend,float spread,float aa) {
    float y=clamp(p.y,0.,1.);
    float taper=(1.-y)*spread;
    float edge=max(abs(p.x-bend*y*y)-taper,max(-p.y,p.y-1.)*.28);
    return 1.-smoothstep(-aa,aa,edge);
}

float tuft_marks(vec2 metres,float pixel,float density) {
    vec2 cells=mat2(.953,.303,-.303,.953)*metres*density;
    float detail=1.-smoothstep(.095,.29,pixel);
    if(detail<=0.) return 0.;
    vec4 random=ground_stamp(floor(cells));
    vec2 p=fract(cells)-(.24+random.xy*.52);
    vec2 direction=normalize(vec2(random.z-.5,random.w-.48)+vec2(.001,.0));
    p=vec2(dot(p,direction),dot(p,vec2(-direction.y,direction.x)));
    float aa=max(.012,pixel*density);
    float left=grass_blade(vec2(p.x+.015,p.y*4.6),-.15,.024,aa);
    float blade=grass_blade(vec2(p.x,p.y*3.5),.035,.036,aa);
    float right=grass_blade(vec2(p.x-.037,p.y*5.1),.13,.033,aa);
    float base=1.-smoothstep(.018,.115+aa,length(p*vec2(.75,1.35)));
    return ((left*.72+blade+right*.89)*(.50+.50*random.w)-base*.43)*detail*smoothstep(.10,.60,random.x);
}

float gravel_marks(vec2 metres,float pixel,float density) {
    float detail=1.-smoothstep(.075,.24,pixel);
    if(detail<=0.) return 0.;
    vec2 cells=mat2(.908,-.419,.419,.908)*metres*3.1;
    vec4 random=ground_stamp(floor(cells)+vec2(3.,7.));
    vec2 q=(fract(cells)-(.20+random.xy*.60))*vec2(.82,1.22);
    q.x+=q.y*(random.w-.5);
    vec2 edge=abs(q);
    float radius=mix(.052,.23,random.z*random.z)*density;
    float hex=max(edge.y,edge.x*.866+edge.y*.5);
    float stone=1.-smoothstep(radius-.012,radius+.018+pixel*3.,hex);
    float light=smoothstep(-.11,.13,-q.x+q.y)*.58-.31;
    return stone*light*detail*smoothstep(.06,.58,random.w);
}

vec3 weathered_cobbles(vec2 metres,float pixel,vec3 earth,float wear) {
    float detail=1.-smoothstep(.11,.39,pixel);
    vec3 aggregate=mix(earth,vec3(.388,.399,.333),.57);
    if(detail<=0.) return aggregate;
    vec2 cells=mat2(.961,.277,-.277,.961)*metres*2.6;
    cells.x+=.47*mod(floor(cells.y),2.);
    vec4 stone=ground_stamp(floor(cells)+vec2(26.,71.));
    vec2 local=fract(cells)-(.31+.38*stone.xy);
    local.x+=local.y*(stone.w-.5)*.64;
    vec2 extent=abs(local)*vec2(.90,1.04);
    float chipped=max(extent.y,extent.x*.90+extent.y*.54);
    float edge=mix(length(extent),chipped,stone.y*.85);
    float radius=mix(.22,.37,stone.z);
    float aa=clamp(pixel*2.6,.012,.15);
    float occlusion=(1.-smoothstep(radius-aa,radius+.042+aa,edge))*smoothstep(.13,.31,stone.w);
    float shape=1.-smoothstep(radius-aa,radius+aa,edge);
    float top=smoothstep(-.27,.28,local.y-local.x*.46);
    float bevel=smoothstep(radius-.07-aa,radius,edge)*mix(-.23,.21,top);
    vec2 mineral=ground_detail(metres+vec2(9.23,-16.1),pixel,8.8);
    vec3 slate=mix(vec3(.278,.306,.292),vec3(.53,.523,.458),.77*stone.w+.23*wear);
    slate*=.84+.21*top+bevel+.42*mineral.x+.13*mineral.y;
    vec3 near=mix(earth*(1.-.26*occlusion),slate,shape*(.70+.25*stone.z));
    return mix(aggregate,near,detail);
}

vec3 authored_ground(vec2 metres,float bed,float lean,vec3 offset,float pixel,vec2 dx,vec2 dy) {
    // Sample rock through the face. Ground-plane noise stretches on cliffs.
    vec3 slope=vec3(metres,bed);
    vec3 bedding=vec3(metres*.104,(bed+.13*metres.x-.071*metres.y)*.33);
    vec3 joints=(slope+vec3(.19*metres.y,-.32*bed,.22*metres.x))*vec3(.43,.36,.56);
    float strata=field(bedding+offset,pixel*.34);
    float patches=field(joints+offset.yzx,pixel*.61);
    float weathered=smoothstep(.19,.83,strata*.58+patches*.42);
    float flakes=field(joints*4.18+offset,pixel*2.27);
    float sheet=bed*.74+metres.x*.13-metres.y*.081+1.31*strata+.36*flakes;
    float cut=fract(sheet)-.5;
    float ledge=(1.-smoothstep(.012,.097+pixel*.28,abs(cut)))*smoothstep(.29,.70,patches*.52+flakes*.48);
    float lip=(1.-smoothstep(.029,.138+pixel*.28,abs(cut-.12)))*ledge;
    float seam=ledge*(1.-smoothstep(.20,.92,pixel));
    float cracks=seam*smoothstep(.37,.66,patches+.45*(flakes-.5));
    vec3 rock=mix(vec3(.223,.259,.291),vec3(.46,.463,.443),weathered)*(.92+.16*patches);
    rock*=1.+.28*(flakes-.5)-.22*cracks+.24*lip;
    float exposed=smoothstep(.071,.33,lean+(strata-.55)*.18+(patches-.5)*.087);
    float macro=field(vec3(metres*.047,0.)+offset.zxy,pixel*.047);
    float grain=field(vec3(metres*1.14,bed*.38)+offset.yzx,pixel*1.14);
    if(uAuthoredGround>4.5) {
        vec3 floor=uGrassColor*(.84+.13*macro+.12*grain+.07*patches);
        vec3 face=mix(uGrassColor*.64,uGrassColor*vec3(.92,.82,1.05),weathered);
        face*=.85+.18*flakes-.16*cracks+.13*lip;
        vec3 gravel=uRoadColor*(.86+.15*patches+.11*grain);
        float route=clamp(vSurface.w,0.,1.)*(1.-smoothstep(.16,.48,lean));
        return mix(mix(floor,face,exposed),gravel,route*.48)*vSurface.y;
    }
    if(uSuspendedLand>.5) {
        vec2 plate=metres*.39+vec2(1.6*patches,1.2*strata);
        float joints=abs(sin(plate.x+sin(plate.y*.72))*sin(plate.y-.33*plate.x));
        float gaps=1.-smoothstep(.017,.12+pixel*.24,joints);
        float seamLight=gaps*smoothstep(.52,.78,patches);
        vec3 shale=uGrassColor*(.73+.23*macro+.22*strata+.15*grain);
        shale=mix(shale,vec3(.14,.10,.24),smoothstep(.3,.84,macro)*.68);
        shale=shale*(1.-.29*gaps)+vec3(.30,.12,.34)*seamLight*.13;
        vec3 face=mix(vec3(.14,.102,.22),vec3(.39,.285,.45),weathered)*(.70+.32*patches);
        face*=1.+.41*lip-.40*cracks+.16*(flakes-.5);
        float path=clamp(vSurface.w,0.,1.)*(1.-smoothstep(.13,.46,lean));
        vec3 gravel=uRoadColor*(.80+.25*patches+.15*grain-.13*gaps);
        return mix(mix(shale,face,exposed),gravel,path*.82)*vSurface.y;
    }
    vec2 crumbs=ground_detail(metres+offset.xy,pixel,3.3);
    vec2 fine=ground_detail(metres+offset.yz,pixel,11.4);
    float gravel=gravel_marks(metres,pixel,.86)*smoothstep(.21,.75,grain+.21*crumbs.x);
    vec3 cover;
    vec3 trail=uRoadColor*(.70+.19*patches+.24*grain+.13*strata+.25*crumbs.x+.16*crumbs.y+.16*fine.y)+
               vec3(.39,.35,.29)*gravel;
    if(uAuthoredGround>1.5) {
        vec3 meadow=mix(uGrassColor*vec3(.77,.86,.80),vec3(.43,.455,.26),smoothstep(.17,.84,macro));
        float dry=smoothstep(.47,.80,patches*.32+grain*.44+.24*(.5+crumbs.x));
        cover=mix(meadow,vec3(.427,.377,.237),dry*.55)*(.84+.23*grain+.11*strata);
        cover*=1.+.25*crumbs.x+.14*crumbs.y+.18*fine.x+.16*fine.y;
        if(uAuthoredGround<2.5 && uGrassBlades>.5)
            cover+=vec3(.22,.31,.11)*tuft_marks(metres,pixel,2.15)*(.33+.65*grain);
        rock=mix(rock,rock*vec3(1.18,1.00,.77),.33+.42*strata);
    } else {
        vec2 drifts=vec2(metres.x*.29+metres.y*.18,metres.y*.58-metres.x*.49);
        float drift=field(vec3(drifts,bed*.042)+offset,pixel*.73);
        float crust=field(vec3(metres*4.9,bed*.27)+offset.zxy,pixel*4.9);
        cover=mix(uGrassColor*vec3(.75,.86,.94),uGrassColor*vec3(1.05,1.04,1.02),
                  smoothstep(.17,.87,drift*.65+macro*.35));
        cover+=vec3(.15,.17,.18)*(.66*(crust-.5)+.64*gravel+.69*crumbs.y+.51*fine.y);
        trail=mix(trail,cover,.23*smoothstep(.53,.85,drift));
    }
    float coverage=smoothstep(.14,.95,vSurface.w)*(1.-exposed*.65);
    float shade=0.;
    if(uTrailMapping.z>0.) {
        vec2 uv=(metres-uTrailMapping.xy)*uTrailMapping.zw;
        vec4 mask=textureGrad(uTrailMask,uv,dx*uTrailMapping.zw,dy*uTrailMapping.zw);
        coverage=smoothstep(.16,.86,mask.r+(patches-.5)*.24+(grain-.5)*.31);
        shade=mask.g;
        if(uAuthoredGround>2.5) {
            float mottled=field(vec3(metres*.46,bed*.17)+offset.xzy,pixel*.46);
            float stone=clamp(mask.b*(.38+.84*mottled)+.25*(mottled-.5),0.,1.);
            float turf=smoothstep(.28,.78,patches*.42+macro*.36+mottled*.22);
            cover=mix(cover*vec3(.86,.90,.82),cover*vec3(1.12,1.07,.92),turf);
            cover*=.93+.14*grain+.10*mottled;
            if(uGrassBlades>.5)
                cover+=vec3(.25,.28,.14)*tuft_marks(metres,pixel,3.65)*
                       (.39+.65*grain)*(.33+.67*turf)*(1.-.75*coverage);
            // Vertically stretched stone faces with a little lean in each bed.
            vec2 rock_axis=vec2(metres.x-.68*metres.y,metres.y+.54*metres.x);
            float cliffs=field(vec3(rock_axis*vec2(.235,.188)+bed*vec2(.045,-.033),
                                    bed*.037)+offset,pixel*.24);
            float fractures=field(vec3(rock_axis*.69+bed*vec2(.078,-.051),bed*.10)+offset,pixel*.76);
            float green=smoothstep(.56,.83,.68*cliffs+.32*strata)*(1.-smoothstep(.24,.61,lean));
            float stone_face=smoothstep(.24,.78,.61*cliffs+.17*patches+.22*fractures);
            vec3 basin_rock=mix(vec3(.225,.257,.26),vec3(.61,.59,.497),stone_face);
            float ledges=field(vec3((metres.x+.27*metres.y)*.17,
                                   (metres.y-.32*metres.x)*.20,bed*.093)+offset.yxz,pixel*.21);
            float moss=smoothstep(.48,.77,.59*ledges+.24*patches+.17*strata)*(1.-smoothstep(.43,.94,lean));
            basin_rock=mix(basin_rock,mix(vec3(.224,.262,.11),cover*.82,.52),.75*moss);
            rock=mix(basin_rock*(.84+.24*fractures+.15*flakes-.11*cracks+.13*lip+.12*crumbs.y),cover*.89,green*.59);
            float wet=1.-smoothstep(.14,1.28,abs(bed-uHydrology.y));
            cover*=1.-.19*wet;
            rock*=1.-.15*wet;
            float bare=smoothstep(.062,.32,lean+(cliffs-.52)*.19+(patches-.5)*.08);
            vec3 base=mix(cover,rock,bare);
            float worn=coverage*(.48+.37*mottled)*(1.-exposed*.81);
            bool dryTransition=uAuthoredGround>3.5;
            vec3 dryCover=mix(vec3(.34,.24,.105),vec3(.59,.46,.22),macro*.63+grain*.37);
            vec3 dryCliff=mix(vec3(.39,.24,.111),vec3(.70,.51,.28),stone_face);
            dryCliff*=.85+.25*fractures+.13*flakes-.19*cracks+.18*lip;
            vec3 dryGround=mix(dryCover*(.91+.27*crumbs.x+.19*fine.y),dryCliff,bare);
            if(dryTransition) {
                base=mix(base,dryGround,mask.a);
                trail=mix(trail,vec3(.58,.42,.232)*(.79+.29*grain+.14*patches+.22*crumbs.x),mask.a);
            }
            vec3 earth=mix(base,trail,worn);
            earth=mix(earth,uRoadColor*(.72+.23*patches+.10*grain),
                      smoothstep(.42,.94,mask.b)*(.26+.22*mottled)*(1.-bare));
            if(stone>.012)
                earth=mix(earth,weathered_cobbles(metres,pixel,earth,patches),stone*(1.-.7*exposed));
            vec3 soil=mix(vec3(.247,.171,.104),vec3(.43,.327,.186),mottled*.69+grain*.31);
            soil*=.82+.22*grain+.13*smoothstep(.05,.23,lean)+.32*crumbs.x+.31*crumbs.y+.21*fine.y;
            return mix(earth,soil,dryTransition?0.:mask.a)*vSurface.y*(1.-.43*shade);
        }
    }
    return mix(mix(cover,rock,exposed),trail,coverage)*vSurface.y*(1.-.36*shade);
}
vec3 authored_water(vec2 metres,float depth,float pixel) {
    float calm=1.-smoothstep(.08,.38,pixel);
    float bend=sin(metres.x*1.09+metres.y*.44)+.62*sin(metres.y*1.87-metres.x*.71);
    float wave=sin(metres.y*4.8+metres.x*1.63+1.40*bend-uSceneTime*2.45);
    float eddy=sin(metres.x*7.1-metres.y*2.15+.83*bend+uSceneTime*1.44);
    float gust=sin(metres.x*.55+metres.y*.97-uSceneTime*.59);
    float current=field(vec3(metres*.17,uSceneTime*.12),pixel*.17);
    float crest=smoothstep(.60,.98,wave)*smoothstep(-.46,.81,eddy+gust*.37)*
                smoothstep(.24,.78,current)*calm;
    float shore=1.-smoothstep(.035,.25,depth);
    float ice=shore*smoothstep(-.1,.88,sin(metres.x*1.37-metres.y*.91+.87*bend));
    if(uAuthoredGround>4.5) {
        vec3 shallow=uWaterColor*vec3(1.13,1.12,1.06);
        vec3 deep=uWaterColor*vec3(.58,.72,.91);
        vec3 water=mix(shallow,deep,smoothstep(.05,4.,depth))*(.91+.16*current);
        return water+vec3(.30,.51,.65)*((.012*wave+.009*eddy)*calm+.055*crest);
    }
    if(uAuthoredGround>2.5) {
        vec2 drift=vec2(sin(metres.y*.15-uSceneTime*.27),cos(metres.x*.13+uSceneTime*.19));
        float clouds=field(vec3(metres*.092+drift*.27,uSceneTime*.052),pixel*.092);
        float ripple=sin(metres.y*2.71+metres.x*1.11+2.1*bend+clouds*5.-uSceneTime*1.42);
        float broken=smoothstep(.27,.86,current*.67+clouds*.33);
        float light=smoothstep(.55,1.,ripple)*broken*calm;
        vec3 shallows=mix(uWaterColor,vec3(.43,.45,.29),.66);
        vec3 lake=mix(uWaterColor,vec3(.075,.18,.195),.62);
        vec3 base=mix(shallows,lake,smoothstep(.025,1.26,depth))*(.85+.25*clouds+.13*current);
        float wash=1.-smoothstep(.022,.15+pixel*.29,abs(depth-(.077+.039*ripple)));
        base=mix(base,vec3(.57,.59,.39),wash*(.20+.17*current));
        float ripples=.051*light+.018*eddy*calm*broken;
        return base+vec3(.50,.72,.75)*(ripples+.037*clouds);
    }
    vec3 shallow=mix(uWaterColor,vec3(.43,.50,.38),.61);
    vec3 deep=mix(uWaterColor,vec3(.16,.31,.32),.58)*.89;
    vec3 water=mix(shallow,deep,smoothstep(.02,1.24,depth))*(.88+.23*current);
    if(uAuthoredGround<1.5)
        water=mix(water,vec3(.57,.72,.77),.42*ice);
    else {
        float wash=1.-smoothstep(.011,.095+pixel*.42,abs(depth-(.073+.028*wave)));
        water=mix(water,vec3(.63,.65,.47),wash*(.14+.20*current));
    }
    return water+vec3(.58,.80,.86)*((.011*wave+.010*eddy)*calm+.125*crest+.016*gust*current);
}
float surface_cells(vec2 p,float pixel,out float facet) {
    vec2 cell=floor(p),f=fract(p);float first=100.,second=100.;facet=.5;
    for(int y=-1;y<=1;++y) for(int x=-1;x<=1;++x) {
        vec2 at=cell+vec2(x,y);uint key=cell_key(ivec3(ivec2(at),31));
        vec4 h=hash_cells(uvec4(key)+uvec4(0u,127u,451u,911u));
        vec2 d=vec2(x,y)+.15+.7*h.xy-f;float q=dot(d,d);
        if(q<first){second=first;first=q;facet=h.z;}else second=min(second,q);
    }
    return max(0.,sqrt(second)-sqrt(first));
}
vec3 procedural_surface(vec2 metres,float pixel) {
    float code=floor(-vRegional.a-.5),axis=mod(code,3.),finish=floor(code/3.);
    vec2 plane=axis<.5?metres:axis<1.5?vec2(metres.y,vSurface.x):vec2(metres.x,vSurface.x);
    vec2 scale=max(vGate.xy,vec2(.2));
    vec3 spacePoint=vec3(metres.x,vSurface.x,metres.y);
    vec3 broadPoint=spacePoint*vec3(.073,.11,.061);
    float broad=field(broadPoint, pixel*.11);
    float fold=field(broadPoint*2.7+vec3(9.,3.,-4.),pixel*.29);
    vec2 p=mat2(.92,.39,-.39,.92)*plane/scale;
    p+=vec2((broad-.5)*2.6,(fold-.5)*1.8);
    float pp=pixel/min(scale.x,scale.y),facet;
    float edge=surface_cells(p,pp,facet);
    float grain=field(vec3(plane*.86,vSurface.x*.13),pixel*.88);
    float fine=field(vec3(plane*5.2,vSurface.x*.31),pixel*5.3);
    float seam=(1.-smoothstep(.010-pp*.2,.029+pp*.4,edge))*smoothstep(.31,.65,fold);
    float bevel=smoothstep(.02,.08+pp,edge)*(1.-smoothstep(.10,.24+pp,edge));
    vec3 base=vRegional.rgb;
    if(finish<.5) return base*(.90+.11*grain+.10*fine)*vSurface.y;
    if(finish>2.5) {
        float fleck=smoothstep(.84,.96,fine)*smoothstep(.46,.75,grain);
        return (base*(.83+.22*grain)+vec3(.52,.54,.58)*fleck*.55)*vSurface.y;
    }
    float bedding=plane.y*.28+plane.x*.16+(broad-.5)*4.5+(fold-.5)*1.1;
    float strata=abs(fract(bedding)-.5);
    float ledge=(1.-smoothstep(.018,.09+pixel*.1,strata))*smoothstep(.34,.72,fold);
    float lip=(1.-smoothstep(.025,.15+pixel*.1,abs(strata-.10)))*ledge;
    vec3 warm=vec3(1.18,.99,.91),cool=vec3(.69,.75,.91);
    vec3 rock=base*mix(cool,warm,smoothstep(.22,.78,broad*.56+facet*.44));
    rock*=.76+.35*fold+.26*grain+.12*fine-.28*seam-.21*ledge;
    rock+=vec3(.11,.065,.04)*(bevel*.34+lip*.72);
    if(finish>1.5) {
        float hot=1.-smoothstep(.012-pp*.25,.028+pp*.5,edge);
        rock+=vec3(1.,.20,.025)*seam*.57+vec3(1.,.39,.055)*hot*.67;
    }
    return rock*vSurface.y;
}
void main() {
    if(vSurface.x>uTerrainCut) discard;
    if(uAuthoredGround>.5) {
        vec2 metres=uL*(uFlat>.5?vGround.xy:vec2(asinh(vGround.x),atanh(clamp(vGround.y/vGround.z,-.999999,.999999))));
        // Evaluate derivatives before choosing the land or water branch.
        vec2 dx=dFdx(metres), dy=dFdy(metres);
        float surface_pixel=max(length(vec3(dx,dFdx(vSurface.x))),length(vec3(dy,dFdy(vSurface.x))));
        float water_pixel=max(length(dx),length(dy));
        float phase=uLandscape.x;
        vec3 offset=vec3(phase,-phase*.44,phase*.83);
        vec3 color=vWater>.5 ? authored_water(metres,vSurface.w,water_pixel) :
                                authored_ground(metres,vSurface.x,vSurface.z,offset,surface_pixel,dx,dy);
        if(vWater<.5 && vRegional.a<-.5)
            color=procedural_surface(metres,surface_pixel);
        if(vWater<.5 && vRegional.a>0.) {
            // The terrain owner supplies the regional palette. Preserve the
            // procedural shader's fine relief and lighting rather than baking
            // a texture or encoding a map identity in the renderer.
            const vec3 luminance=vec3(.2126,.7152,.0722);
            float regional_detail=clamp(dot(color,luminance)/max(.05,dot(uGrassColor,luminance)),.55,1.35);
            color=mix(color,vRegional.rgb*regional_detail,clamp(vRegional.a,0.,1.));
        }
        outColor=vec4(mix(surface_response(color*vLight),uFogColor,vFog),1.);
        return;
    }
    // Ambient ground directions stay continuous across the spherical seam and
    // poles. Hyperbolic axes use their signed native distances for texturing.
    vec3 point=uFlat>.5 ? uL*vec3(vGround.xy,0.) : uSpherical>.5 ? vGround*uL :
        vec3(asinh(vGround.x),asinh(vGround.y),log(max(1.,vGround.z))*.73)*uL;
    float pixel=footprint(point);
    float bed=vSurface.x;
    float lean=vSurface.z;
    float water=uHydrology.y;
    float aboveWater=bed-water;
    float moor=uLandscape.z;
    float phase=uLandscape.x;
    vec3 offset=vec3(phase,-phase*.44,phase*.83);
    float broad=field(point*.064+offset,pixel*.064);
    float patches=field(point*.43+offset.yzx,pixel*.43);
    // The Poincare disk keeps fine grain locally isotropic on hyperbolic
    // ground. Rotate the noise lattice away from the ground axes.
    const mat3 grainAxes=mat3(.8,.6,0., -.48,.64,.6, .36,-.48,.8);
    vec3 grainPoint=uSpherical>.5||uFlat>.5 ? point : uL*vec3(2.*vGround.xy/(1.+vGround.z),0.);
    float grit=field(grainAxes*grainPoint*6.6+offset,footprint(grainPoint)*6.6);
    vec3 color;
    if(vWater>.5) {
        float depth=smoothstep(.02,mix(1.24,.56,step(.5,water)),vSurface.w);
        float ripples=sin(point.x*4.4+point.y*1.2+.67*sin(point.y*2.9-uSceneTime*.83)+
                          broad*4.2-uSceneTime*1.24);
        float eddy=sin(point.x*6.8-point.y*1.7+patches*3.1+uSceneTime*.74);
        float calm=1.-smoothstep(.065,.29,pixel);
        vec3 shallow=mix(uWaterColor,vec3(.43,.50,.38),.61);
        vec3 deep=mix(uWaterColor,vec3(.16,.31,.32),.58)*.89;
        float reflection=((.025*ripples+.009*eddy)*calm+(patches-.5)*.051)*(1.-moor*.57);
        color=mix(shallow,deep,depth)+vec3(.63,.89,.83)*reflection;
        color*=.93+.07*smoothstep(.02,.18,-aboveWater);
    } else {
        vec3 damp=uGrassColor*vec3(.71,.83,.75);
        vec3 dry=mix(uGrassColor,vec3(.51,.46,.28),.48-moor*.20);
        vec3 turf=mix(damp,dry,smoothstep(.14,.84,broad*.78+patches*.22));
        const mat3 reliefAxes=mat3(.6,.8,0., -.64,.48,.6, .48,-.36,.8);
        vec2 relief=(reliefAxes*grainPoint).xy;
        float reliefPixel=footprint(grainPoint);
        vec2 detail=ground_detail(relief,reliefPixel,4.3);
        vec2 flecks=ground_detail(relief,reliefPixel,23.);
        turf*=1.+.24*detail.x+.15*detail.y;
        // Warm tips over cooler roots. Use the same filtered marks on
        // sandbox ground as the landscape packs, in intrinsic grain units.
        if(uGrassBlades>.5)
            turf+=vec3(.17,.18,.041)*tuft_marks(relief,reliefPixel,3.6);
        turf*=1.+.25*flecks.x+.095*flecks.y;
        vec3 stone=mix(vec3(.43,.40,.33),vec3(.29,.29,.29),moor);
        float ledge=smoothstep(.11,.37,lean+(patches-.5)*.105);
        float mud=(1.-smoothstep(.035,.54,aboveWater))*.76;
        color=mix(turf,stone*(.91+.22*patches),max(ledge,mud));
        color*=1.+(patches-.5)*mix(.14,.10,moor)+(grit-.5)*mix(.17,.14,moor);

        float normal=min(abs(vGround.x-vGround.y),abs(vGround.x+vGround.y))*.70710678;
        float diagonal=uL*(uFlat>.5?normal:uSpherical>.5?asin(clamp(normal,0.,1.)):asinh(normal));
        float ragged=(patches-.5)*.56+(broad-.5)*.41;
        float track=ink(diagonal/uFeatureScale+ragged,1.12,1.63,pixel*.45/uFeatureScale);
        float local=mix(1.,smoothstep(.30,.52,vGround.z),uLandscape.w);
        float crossing=local*ink(abs(vSurface.w)+ragged,1.68,2.53,pixel*.45);
        float path=max(track,crossing);
        float across=uSpherical>.5 ? uL*asin(clamp(vGround.x,-1.,1.)) : point.x;
        if(moor>.5 && local>.002)
            path=max(path,local*moor_trails(vGround,across,ragged,pixel*.42));
        float core=ink(min(diagonal,abs(vSurface.w)*.69),.50,1.40,pixel*.4);

        float keepScale=uLandscape.y;
        vec3 gate=vGate/keepScale;
        float nearGate=(1.-smoothstep(27.,32.,gate.z))*smoothstep(8.3,9.0,gate.y);
        float lane=nearGate*ink(abs(gate.x)+ragged*.68,1.47,2.04,pixel*.33)*
                   (1.-smoothstep(19.,24.,gate.y));
        float paved=lane*(1.-smoothstep(14.0,18.0,gate.y+(patches-.5)*1.6));
        float suitable=(1.-smoothstep(.23,.43,lean))*smoothstep(.025,.28,bed-uHydrology.z);
        vec3 dirt=uRoadColor*(.80+.22*patches+.18*grit+.068*core+.35*detail.x+.25*detail.y);
        float aggregate=gravel_marks(relief,reliefPixel,1.15);
        dirt*=1.+.24*flecks.x+.12*flecks.y+.96*aggregate;
        dirt+=vec3(.083,.092,.089)*max(0.,aggregate);
        color=mix(color,dirt,max(path,lane)*suitable);
        vec2 gatePixel=fwidth(vGate.xy);
        float riverBase=(uHydrology.x-1.)*.5;
        float channel=max(9.,20.*uFeatureScale);
        float bank=across-(clamp(floor(across/channel+riverBase+.5),0.,max(0.,uHydrology.x-1.))-riverBase)*channel;
        float stretch=uFlat>.5?1.:uSpherical>.5?cos(across/uL):cosh(across/uL);
        vec2 bridgeMetres=vec2(vSurface.w*stretch,bank);
        vec2 bridgePixel=fwidth(bridgeMetres);
        float bridge=step(.5,uHydrology.x)*local*ink(abs(bridgeMetres.x)+ragged*.35,2.73,3.22,pixel*.3)*
                     ink(abs(bank)/uFeatureScale,3.1,6.35,pixel*.38/uFeatureScale)*suitable;
        if(paved>.002) {
            vec3 setts=mix(vec3(.49,.46,.39),vec3(.36,.37,.37),moor);
            float bond=stonework(vGate.xy,gatePixel,patches,grit);
            color=mix(color,setts*bond*(.91+.16*patches+.11*grit),paved*suitable);
        }
        if(bridge>.002) {
            float bond=stonework(bridgeMetres,bridgePixel,patches,grit);
            color=mix(color,vec3(.51,.48,.40)*bond*(.93+.16*patches+.085*grit),bridge);
        }
        color*=vSurface.y;
    }
    outColor=vec4(mix(surface_response(color*vLight),uFogColor,vFog),1.);
}
)GLSL";

} // namespace curved
