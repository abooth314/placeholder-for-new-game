#include "view/renderer.hpp"
#include "view/scenery.hpp"
#include "view/mesh_lod.hpp"
#include "assets/mesh.hpp"
#include "assets/indexed_mesh.hpp"
#include "assets/mount_mesh.hpp"
#include "core/path.hpp"
#include "sim/actor_pose.hpp"
#include "sim/weapon.hpp"
#include "view/actor_rig.hpp"
#include "view/combat_art.hpp"
#include "view/gl_api.hpp"
#include "view/landscape.hpp"
#include "view/landscape_shaders.hpp"
#include "view/motion.hpp"
#include "view/mount_motion.hpp"
#include "view/animal_pose.hpp"
#include "view/rune_art.hpp"
#include "view/spell_art.hpp"
#include "content/combat_content.hpp"
#include "view/scene_batch.hpp"
#include "view/scene_target.hpp"
#include "view/water_screen.hpp"
#include "view/window_light.hpp"
#include "view/terrain_atlas.hpp"
#include "view/terrain_visibility.hpp"
#include "world/landscape_data.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <future>
#include <limits>
#include <numbers>
#include <unordered_set>
#include <span>
#include <stdexcept>
#include <tuple>
#include <unordered_map>

namespace curved {
namespace {
static_assert(static_cast<int>(Finish::Flame) == 9);
static_assert(static_cast<int>(Finish::Slate) == 11 && static_cast<int>(Finish::Setts) == 12 &&
              static_cast<int>(Finish::Beacon) == 13);
static_assert(static_cast<int>(Finish::Waterfall) == 15);
constexpr const char *weather_vs = R"GLSL(#version 330 core
layout(location=0) in vec4 aClip;
layout(location=1) in vec3 aShape;
out vec3 vShape;
void main() { gl_Position=aClip; vShape=aShape; }
)GLSL";
constexpr const char *weather_fs = R"GLSL(#version 330 core
in vec3 vShape;
uniform float uRain;
out vec4 outColor;
void main() {
    float across=abs(vShape.x), along=vShape.y;
    float flake=1.-smoothstep(.25,1.,length(vec2(across,(along-.5)*2.)));
    float drop=(1.-smoothstep(.19,1.,across))*smoothstep(0.,.12,along)*(1.-smoothstep(.15,1.,along));
    vec3 color=mix(vec3(.96,.98,1.),vec3(.64,.76,.90),uRain);
    outColor=vec4(color,vShape.z*mix(flake,drop,uRain));
}
)GLSL";
constexpr const char *mesh_vs = R"GLSL(#version 330 core
layout(location=0) in vec3 aPosition;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec4 aColor;
layout(location=3) in float aMotion;
layout(location=4) in vec4 iPosition;
layout(location=5) in vec4 iEast;
layout(location=6) in vec4 iUp;
layout(location=7) in vec4 iNorth;
layout(location=8) in vec4 iTint;
layout(location=9) in vec4 iAnimation;
layout(location=10) in vec4 iPose;
layout(location=11) in vec2 aFinish;
layout(location=12) in vec2 aEffectUV;
layout(location=13) in vec2 iSurface;
uniform vec4 uProjection;
uniform vec2 uDepth;
uniform float uL,uTime;
out vec3 vColor;
out float vFog;
out vec3 vEffect;
flat out float vCloak;
void main(){
    vec3 local=aPosition,normal=aNormal;
    bool fire=aFinish.x==9.;
    bool beacon=aFinish.x==13.;
    bool ward_shell=iPose.y==13.;
    float motion=fire?0.:aMotion;
    float airborne=step(1.5,iPose.z);
    float stride=sin(iAnimation.x),move=iAnimation.y*(1.-airborne);
    float attack=sin(clamp(iAnimation.z/.3,0.,1.)*3.14159265);
    float fall=(iPose.y==14.||iPose.y==15.)?iAnimation.z:0.;
    float angle=0.,pivot=.9,pivot_z=0.;
    if(motion>.5&&motion<2.5)
        angle=stride*move*(motion<1.5?.52:-.52)+airborne*(motion<1.5?-.45:.60);
    if(motion>2.5&&motion<3.5){
        pivot=1.4;
        // Native attack composition selects presentation, never hit outcomes.
        float swing=iPose.y<.5?1.15:(iPose.y<1.5?-.36:(iPose.y<2.5?-.72:1.0));
        angle=attack*swing+stride*move*.13-airborne*.22;
    }
    if(motion>6.5&&motion<8.5){
        pivot=1.12;
        pivot_z=motion<7.5?.67:-.66;
        float leg=sin(iAnimation.x+(local.x<0.?3.14159265:0.)+(motion<7.5?0.:1.85));
        angle=leg*.31*move;
        angle+=fall*(motion<7.5?-.87:.76)*(local.x<0.?.68:1.);
        local.y+=move*.10*max(0.,leg)*(1.-smoothstep(.18,1.1,local.y));
    }
    if(motion>8.5){
        pivot=1.48;
        pivot_z=.64;
        angle=(1.-fall)*(.021*sin(uTime*1.43+iPose.x)+move*.048*sin(iAnimation.x*2.))+.58*fall;
    }
    float y=local.y-pivot,z=local.z-pivot_z;
    local.y=pivot+y*cos(angle)-z*sin(angle);
    local.z=pivot_z+y*sin(angle)+z*cos(angle);
    normal.yz=mat2(cos(angle),sin(angle),-sin(angle),cos(angle))*normal.yz;
    if(motion>3.5&&motion<4.5){
        float root=sign(local.x)*.115;
        float flap=sign(local.x)*mix(.92*sin(uTime*18.+iPose.x-abs(local.x)*1.05),.71,fall);
        mat2 wing=mat2(cos(flap),sin(flap),-sin(flap),cos(flap));
        local.xy=vec2(root,0.)+wing*(local.xy-vec2(root,0.));
        local.x=root+(local.x-root)*(1.-.68*fall);
        local.z-=fall*smoothstep(.12,.48,abs(local.x))*.17;
        normal.xy=wing*normal.xy;
    }
    if(motion>4.5&&motion<5.5){
        float reach=smoothstep(.12,.57,abs(local.x));
        float stride_phase=iAnimation.x+local.z*21.+(local.x<0.?3.14159265:0.);
        local.y+=reach*((1.-fall)*iAnimation.y*.10*max(0.,sin(stride_phase))+.18*fall);
        local.z+=reach*((1.-fall)*iAnimation.y*.052*cos(stride_phase)-fall*.22*local.z);
        local.x*=1.-.65*reach*fall;
    }
    if(iPose.y==15.) local.y*=(1.+.035*sin(iAnimation.x*2.))*(1.-.38*fall);
    float flame=0.;
    if(motion>5.5&&motion<6.5){
        flame=sin(7.7*uTime+iPose.x)*.56+sin(13.7*uTime-iPose.x)*.29+
              sin(21.1*uTime+iPose.x*3.)*.15;
        float phase=flame*.018;
        local.x+=phase;
        local.y+=phase*.65;
    }
    if(iPose.z>.5){
        float breath=sin(uTime*2.1+iPose.x);
        local.y+=move*.045*(1.-cos(iAnimation.x*2.))+(1.-move)*breath*.012;
        local.z+=attack*(iPose.y<.5?.10:-.035)*max(0.,local.y);
    }
    // Healing segments use their uniform scale for length while retaining a
    // readable, fixed physical width. iPose.x supplies the pulse envelope.
    if(iPose.y>4.5&&iPose.y<5.5&&iPose.z<.5)
        local.xy*=max(.02,iPose.x)/max(.01,iAnimation.w);
    if(iPose.y==9.) local.xy*=iPose.x;
    if(iPose.y==11.) local.xy*=iPose.x/max(.001,iAnimation.w);
    if(iPose.y==18.) local.z*=2.;
    if(iPose.y==17.) {
        // Orient the strip across the sightline in its tangent frame. The
        // longitudinal pitch below must be accounted for before extrusion.
        vec3 view=uFlat>.5?transpose(mat3(iEast.yzw,iUp.yzw,iNorth.yzw))*iPosition.yzw:
                          vec3(iEast.x,iUp.x,iNorth.x);
        vec2 across=vec2(view.y*cos(iPose.w)+view.z*sin(iPose.w),-view.x);
        local.xy=across/max(.000001,length(across))*aPosition.x*iPose.x/max(.001,iAnimation.w);
    }
    // Pitch is shared by airborne projectiles and falling bodies.
    local.yz=mat2(cos(iPose.w),sin(iPose.w),-sin(iPose.w),cos(iPose.w))*local.yz;
    normal.yz=mat2(cos(iPose.w),sin(iPose.w),-sin(iPose.w),cos(iPose.w))*normal.yz;
    local*=iAnimation.w;
    float len=length(local),r=len/uL;
    float c=uSpherical>.5?cos(r):cosh(r);
    float s=uSpherical>.5?sin(r):sinh(r);
    if(uFlat>.5){c=1.;s=r;}
    vec4 q=c*iPosition+(len>.000001?s/len:1./uL)*(iEast*local.x+iUp*local.y+iNorth*local.z);
    gl_Position=vec4(uProjection.xy*q.yz+uProjection.zw*q.w,uDepth.x*q.w-uDepth.y*q.x,q.w);
    float light=.53+.47*max(0.,dot(normalize(normal),normalize(vec3(-.45,.85,.3))));
    vec3 surface=mix(aColor.rgb,iTint.rgb,aColor.a);
    float hit=min(.6,iTint.a*2.);
    if(iPose.y==9. || iPose.y==16.) {
        // Broad portrait light shared by the articulated body and kit.
        // Keep the incident angle continuous across differently posed joints.
        vec3 n=normalize(mat3(iEast.yzw,iUp.yzw,iNorth.yzw)*
                         vec3(normal.xy,normal.z*(iPose.y==9.?iPose.x:1.)));
        float key=clamp(.38+.62*dot(n,vec3(-.48,.74,-.47)),0.,1.);
        float edge=1.-abs(dot(n,normalize(q.yzw+vec3(0.,0.,.000001))));
        light=.62+.53*key;
        surface*=mix(vec3(.78,.88,1.04),vec3(1.11,1.03,.91),key);
        surface+=vec3(.085,.106,.128)*edge*edge+vec3(.021,.017,.012);
        // Rim-weighted hit light leaves the eyes and team colors legible.
        hit*=.39+.94*edge*edge;
    }
    if(iSurface.x>.5 && (aFinish.x==3. || aFinish.x==11.)) {
        float dust=.66+.22*sin(local.x*2.1+sin(local.z*3.5))+.10*sin(local.z*5.8-local.x*.6);
        float cover=smoothstep(.30,.78,normal.y)*dust;
        surface=mix(surface,vec3(.82,.90,.97),cover);
    }
    float glow=(iPose.y>3.5&&iPose.y<5.5&&iPose.z<.5)?1.:0.;
    vColor=(fire||beacon||ward_shell||aFinish.x==14.||aFinish.x==15.||iPose.y==10.||iPose.y==11.)?surface:(motion>5.5&&motion<6.5)?surface*(1.06+.24*flame):
        lit(mix(mix(surface*light,surface,glow),vec3(1.,.91,.7),hit),q);
    vFog=haze(q,uL,55.,190.);
    vShadow=iPose.y==10.?vec2(aPosition.x,aPosition.y*1.67):
            iPose.y==11.?vec2(aPosition.x/.065,aPosition.z*2.):aPosition.xz;
    vOpacity=iPose.y==10.?-2.-(aNormal.z>.5?iPose.x:0.):
             iPose.y==11.&&aFinish.y<1.?-3.-aFinish.y:
             iPose.y==12.?-4.-(aNormal.y>.5?iPose.x:0.):
             iPose.y==6.?(aNormal.y>.5?-iPose.x:-.000001):aFinish.y;
    vec3 axis=abs(aNormal);
    vPattern=axis.y>=max(axis.x,axis.z)?aPosition.xz:
             axis.x>axis.z?aPosition.zy:aPosition.xy;
    vFinish=ward_shell?10.:aFinish.x;
    vEffect=vec3(aEffectUV,aMotion+iPose.x);
    // A returning infiltrator can cast a shadow during the dissolve.
    // Dithering its solid support quad would reveal the whole rectangle.
    vCloak=iPose.y==6.?0.:iSurface.y;
    vec3 eye=uFlat>.5&& (beacon||ward_shell) ?
        -uL*vec3(dot(iPosition.yzw,iEast.yzw),dot(iPosition.yzw,iUp.yzw),dot(iPosition.yzw,iNorth.yzw)) :
        vec3(iEast.x,iUp.x,iNorth.x)*(uSpherical>.5?uL:-uL);
    if(iPose.y==6.){
        vEffect.z=iAnimation.y;
    } else if(iPose.y==18.){
        vEffect=vec3(aPosition.x,2.*aPosition.z,iAnimation.y);
        vColor=iTint.rgb;
        vFinish=19.;
    } else if(iPose.y==17.){
        float along=aPosition.z+.5;
        // Joined arc segments interpolate the two endpoint opacities. A
        // standalone spark instead has one bright head and a fading tail.
        vEffect=vec3(aPosition.x,along,iAnimation.x<0.?iAnimation.y:-mix(iAnimation.x,iAnimation.y,along));
        vColor=iTint.rgb;
        vFinish=18.;
    } else if(aFinish.x==5. && (iPose.y==9. || iPose.y==16.)){
        // Mineral on articulated pieces is polished metal. Transport a
        // reflected sightline into the local lens for a painted sky/ground
        // response. Segments stretch only along their longitudinal axis.
        vec3 n=normalize(vec3(normal.xy,normal.z*(iPose.y==9.?iPose.x:1.)));
        mat3 basis=mat3(iEast.yzw,iUp.yzw,iNorth.yzw);
        vec3 ray=uFlat>.5?transpose(basis)*q.yzw:local-eye;
        vec3 spec=basis*reflect(ray,n);
        vEffect=spec/max(.00001,length(spec));
        vFinish=17.;
        vPattern=local.xz+vec2(.27,-.8)*local.y;
    } else if(beacon){
        vec2 view=eye.xz/iAnimation.w-aPosition.xz;
        float facing=abs(dot(normal.xz,view))/max(.001,length(view));
        vEffect=vec3(aEffectUV.x,facing,0.);
    } else if(ward_shell){
        // Camera direction in the shell's local frame, at this small physical scale.
        vEffect=vec3(dot(normalize(aPosition),normalize(eye-local)),aPosition.y,iPose.x);
    }
})GLSL";
constexpr const char *terrain_vs = R"GLSL(#version 330 core
layout(location=0) in vec4 aPosition;
uniform vec4 uProjection;
uniform vec2 uDepth;
uniform float uL;
out float vFog;
void main(){
    ground_vertex(aPosition);
}
)GLSL";
constexpr const char *fragment = R"GLSL(#version 330 core
in vec3 vColor;
in float vFog;
in float vOpacity;
in vec2 vShadow;
in vec2 vPattern;
flat in float vFinish;
in vec3 vEffect;
flat in float vCloak;
uniform float uTime;
uniform vec3 uFogColor;
uniform vec3 uEyeWindow;
out vec4 outColor;
float mineral_grain(vec2 point) {
    vec2 cell=floor(point), f=point-cell;
    f=f*f*(3.-2.*f);
    const uint x=0x9e3779b9u, y=0x85ebca6bu;
    uvec2 coordinates=uvec2(ivec2(cell));
    uvec4 key=uvec4(coordinates.x*x+coordinates.y*y)+uvec4(0u,x,y,x+y);
    key=(key^(key>>16u))*0x7feb352du;
    key=(key^(key>>15u))*0x846ca68bu;
    vec4 grain=vec4((key^(key>>16u))>>8u)*(1./16777216.);
    return mix(mix(grain.x,grain.y,f.x),mix(grain.z,grain.w,f.x),f.y);
}
vec4 finish_marks(vec2 cell) {
    uvec2 coordinate=uvec2(ivec2(cell));
    uvec4 key=uvec4(coordinate.x*0x9e3779b9u+coordinate.y*0x85ebca6bu)+uvec4(37u,193u,631u,997u);
    key=(key^(key>>16u))*0x7feb352du;
    key=(key^(key>>15u))*0x846ca68bu;
    return vec4((key^(key>>16u))>>8u)*(1./16777216.);
}
float surface_pattern(vec2 uv) {
    if(vFinish<.5) return 1.;
    if(vFinish>=11.) {
        bool slate=vFinish==11.;
        vec2 cells=uv/(slate?vec2(.65,.43):vec2(.46,.38));
        vec2 pixel=fwidth(cells);
        float aa=min(.25,max(pixel.x,pixel.y));
        vec2 original=cells;
        cells.y+=.11*mineral_grain(uv*vec2(2.1,.9))+.14*mineral_grain(uv*.42);
        cells.x+=.5*mod(floor(cells.y),2.)+.19*mineral_grain(uv*1.9);
        vec4 tint=finish_marks(floor(cells));
        vec2 p=fract(cells)-.5;
        vec2 edge=abs(p);
        float corner=(slate?.22:.33)*edge.x*edge.x;
        float bounds=max(edge.x,edge.y+corner);
        float chip=.023*(mineral_grain(uv*11.)-.5);
        float tile=1.-smoothstep(.425-aa*.32,.477+aa*.28,bounds+chip);
        float relief=smoothstep(.04,.48,-p.y)*(.65+.35*smoothstep(-.45,.44,p.x));
        float joint=slate?.70:.66;
        float grain=mineral_grain(uv*(slate?7.:10.));
        float fleck=.63+.43*tint.x+.13*relief+.105*(grain-.5);
        float stain=mineral_grain(original*.18);
        float weather=slate ? .87+.21*stain : .68+.51*smoothstep(.14,.83,stain);
        return mix(mix(joint,fleck,tile)*weather,.87,smoothstep(.26,.84,max(pixel.x,pixel.y)));
    }
    if(vFinish<1.5 || (vFinish>2.5 && vFinish<3.5)) {
        bool roof=vFinish>2.5;
        vec2 cell=uv/(roof?vec2(.42,.27):vec2(1.25,.54));
        vec2 footprint=fwidth(cell);
        cell.x+=.5*mod(floor(cell.y),2.);
        vec2 edge=.5-abs(fract(cell)-.5);
        float seam=min(edge.x,edge.y);
        float joint=smoothstep(.020,.024+fwidth(seam),seam);
        float tint=fract(sin(dot(floor(cell),vec2(18.41,42.11)))*743.73);
        float fade=smoothstep(.28,.88,max(footprint.x,footprint.y));
        return mix(mix(roof?.66:.73,.89+.15*tint,joint),.94,fade);
    }
    if(vFinish<2.5) {
        float plank=uv.x/.29;
        float edge=.5-abs(fract(plank)-.5);
        float joint=smoothstep(.018,.022+fwidth(edge),edge);
        float grain=sin(uv.x*34.+sin(uv.y*4.1)+.6*sin(uv.y*12.5));
        return mix(.68,.94+.065*grain,joint);
    }
    if(vFinish<4.5) {
        vec2 weave=sin(uv*96.);
        float detail=1.-smoothstep(.05,.26,max(fwidth(uv.x),fwidth(uv.y))*12.);
        return .98+.11*weave.x*weave.y*detail;
    }
    if(vFinish<5.5) {
        vec2 pixel=fwidth(uv);
        float footprint=max(pixel.x,pixel.y);
        float detail=1.-smoothstep(.07,.23,footprint);
        float bed=1.-smoothstep(.22,.59,footprint);
        float layers=mineral_grain(vec2(uv.x*.59,(uv.y+.27*uv.x)*1.65));
        float grain=detail>0. ? mineral_grain(uv*4.8) : .5;
        float bedding=uv.y*1.37+uv.x*.46+layers*1.16+grain*.11;
        float cleft=(1.-smoothstep(.017,.081+footprint*1.7,abs(fract(bedding)-.5)))*
                    smoothstep(.39,.80,mineral_grain(uv*vec2(1.33,.84)));
        float flake=1.-smoothstep(.025,.14+footprint*4.,abs(fract((uv.x+.32*uv.y)*5.6+layers)-.5));
        return .95+bed*(.31*(layers-.5)-.20*cleft)+detail*(.21*(grain-.5)-.063*flake);
    }
    vec2 pixel=fwidth(uv);
    if(vFinish<6.5) {
        float size=max(pixel.x,pixel.y);
        float ridges=mineral_grain(vec2(uv.x*10.,uv.y*1.31));
        float grain=uv.x*9.6+1.34*ridges+.09*sin(uv.y*8.4);
        float crack=1.-smoothstep(.03,.12+size*9.,abs(fract(grain)-.5));
        float bark=mineral_grain(vec2(uv.x*3.,uv.y*.55));
        float fiber=.5+.5*sin(uv.x*64.+3.6*ridges);
        return .89+.34*(bark-.5)+(.13*(ridges-.5)-.27*crack)*(1.-smoothstep(.04,.17,size))+
               .12*(fiber-.5)*(1.-smoothstep(.012,.052,size));
    }
    if(vFinish<7.5) {
        float line=uv.y*39.+1.18*sin(uv.y*6.4)+.54*sin(uv.x*14.);
        float cut=smoothstep(.86,.99,cos(line));
        float broken=smoothstep(.01,.66,sin(uv.x*27.+floor(line/6.283)*2.39));
        float detail=1.-smoothstep(.018,.083,max(pixel.x,pixel.y));
        return .96-detail*cut*broken*.51;
    }
    float size=max(pixel.x,pixel.y);
    float detail=1.-smoothstep(.050,.19,size);
    float cluster=mineral_grain(uv*3.4);
    if(detail<=0.) return .99+.26*(cluster-.5)*(1.-smoothstep(.18,.55,size));
    vec2 cell=uv*vec2(5.7,7.3);
    cell.x+=.5*mod(floor(cell.y),2.);
    vec4 random=finish_marks(floor(cell));
    vec2 p=fract(cell)-(.34+random.xy*.32);
    p.x+=p.y*(random.z*1.62-.81);
    float leaf=1.-smoothstep(.20,.32+size*5.,abs(p.x)+abs(p.y)*.62);
    float vein=(1.-smoothstep(.014,.041+size*3.,abs(p.x)))*leaf;
    return .90+.28*(cluster-.5)*(1.-smoothstep(.18,.55,size))+
           detail*(leaf*(.11+.26*random.w)-.095*vein);
}
vec4 fire_pixel(){
    float y=vEffect.y, x=vEffect.x*2.-1.;
    float phase=vEffect.z;
    float time=uTime*3.05+phase*1.87;
    float crown=.72+.12*sin(time*1.48)+.09*sin(time*2.57);
    float rise=y/crown;
    float curl=rise*(.18*sin(8.5*rise-time*2.1)+.14*sin(15.*rise-time*3.4+phase));
    float radius=(.70+.10*sin(time*2.6+6.*rise))*pow(max(0.,1.-rise),.66);
    float edge=abs(x-curl);
    float aa=max(.03,fwidth(edge)*.80);
    float shape=(1.-smoothstep(max(0.,radius-aa),radius+aa,edge))*(1.-smoothstep(.88,1.,rise));
    float body=shape*smoothstep(0.,.10,y);
    float turbulence=.08*sin(19.*y-time*5.+9.*x)+.065*sin(31.*y-time*7.2-11.*x);
    float heat=clamp(1.19-1.10*rise-.89*edge+turbulence,0.,1.);
    vec3 outer=mix(vec3(.96,.15,.018),vColor,.38);
    vec3 flame=mix(outer,vec3(1.,.53,.075),smoothstep(.10,.65,heat));
    flame=mix(flame,vec3(1.,.94,.59),smoothstep(.60,1.,heat));
    float age=fract(uTime*.68+phase*.271);
    vec2 spark=vec2(.20*sin(age*5.+phase*2.),.27+age*.70);
    float spark_radius=.055*(1.-.66*age);
    float ember=(1.-smoothstep(spark_radius*.28,spark_radius,length(vec2((x-spark.x)*.62,y-spark.y))))*
        smoothstep(.03,.17,age)*(1.-smoothstep(.65,1.,age));
    // Fade a nearly edge-on profile based on its projected shape.
    float pixel_width=fwidth(vEffect.x);
    float aspect=pixel_width/max(.0001,fwidth(vEffect.y));
    float profile=(1.-smoothstep(4.,12.,aspect))*(1.-smoothstep(.45,1.,pixel_width));
    float alpha=max(body*vOpacity,ember*.88)*(1.-vFog)*profile;
    if(alpha<.008) discard;
    return vec4(mix(flame,vec3(1.,.72,.27),ember),alpha);
}
void main(){
    if(vCloak>0.){
        // Screen-door coverage keeps every joint and held item on the same
        // depth pass, with the landscape visible through the silhouette.
        const int bayer[16]=int[16](0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5);
        ivec2 pixel=ivec2(gl_FragCoord.xy)%4;
        float ripple=.047*sin(12.*vPattern.y+5.*vPattern.x-uTime*8.);
        if(float(bayer[pixel.x+pixel.y*4])+.5>16.*(1.-vCloak+ripple)) discard;
        float grey=dot(vColor,vec3(.2126,.7152,.0722));
        vec3 shade=mix(vColor,grey*vec3(.57,.61,.76)+vec3(.062,.069,.101),min(1.,vCloak*1.35));
        outColor=vec4(mix(shade,uFogColor,vFog),1.);
    } else if(vFinish==10.){
        float rim=pow(1.-clamp(abs(vEffect.x),0.,1.),2.4);
        float band=vEffect.y-.83*sin(uTime*2.1);
        float light=exp(-34.*band*band);
        float alpha=vOpacity*vEffect.z*(.095+.72*rim+.12*light)*(1.-vFog);
        vec3 color=mix(vColor,vec3(1.,.97,.82),clamp(.70*rim+.26*light,0.,1.));
        outColor=vec4(mix(color,uFogColor,vFog),alpha);
    } else if(vFinish==9.){
        outColor=fire_pixel();
    } else if(vFinish==13.){
        float envelope=smoothstep(0.,.10,vEffect.x)*(1.-smoothstep(.31,1.,vEffect.x));
        float alpha=vOpacity*envelope*smoothstep(.025,.85,vEffect.y)*(1.-.78*vFog);
        outColor=vec4(mix(vColor,uFogColor,vFog*.45),alpha);
    } else if(vFinish==14.){
        float wick=.94+.07*sin(7.1*uTime+vEffect.z)+.034*sin(16.1*uTime-vEffect.z*1.7);
        outColor=vec4(mix(surface_response(vColor*wick),uFogColor,vFog),vOpacity);
    } else if(vFinish==15.){
        // Local-metre strands advect downward on vertical ribbon faces.
        // uTime observes the native animation clock, including pause.
        vec2 p=vPattern;
        float warp=.12*sin(p.y*1.7+uTime*3.1)+.07*sin(p.y*4.3+uTime*7.7);
        float flow=mineral_grain(vec2(p.x*4.8+warp,p.y*.56+uTime*3.4));
        float fine=mineral_grain(vec2(p.x*23.+warp,p.y*4.7+uTime*21.));
        float strand=pow(.5+.5*sin(p.x*27.+warp*5.),3.);
        float froth=clamp(.16+.58*flow+.24*strand+.19*fine,0.,1.);
        float alpha=vOpacity*(.26+.74*smoothstep(.15,.77,flow))*(1.-.8*vFog);
        if(alpha<.008) discard;
        vec3 color=mix(vColor*vec3(.71,.87,.91),vec3(.88,.94,.92),.30+.65*froth);
        outColor=vec4(mix(color,uFogColor,vFog),alpha);
    } else if(vFinish==19.){
        float r2=dot(vEffect.xy,vEffect.xy);
        float glow=max(0.,1.-r2);
        float hot=1.-smoothstep(.002,.048,r2);
        float alpha=(.61*hot+.39*glow*glow*glow)*vEffect.z*(1.-vFog);
        outColor=vec4(mix(vColor,vec3(1.),.73*hot),alpha);
    } else if(vFinish==18.){
        float axis=abs(vEffect.x);
        float core=1.-smoothstep(.02,.23+min(.3,fwidth(axis)),axis);
        float halo=max(0.,1.-axis);
        float envelope=smoothstep(0.,.87,vEffect.y)*(1.-smoothstep(.87,1.,vEffect.y));
        float alpha=(.73*core+.27*halo*halo)*max(-vEffect.z,vEffect.z*envelope)*(1.-vFog);
        outColor=vec4(mix(vColor,vec3(1.),.28*core),alpha);
    } else if(vFinish==17.){
        // Broad cool sky, warm low bounce and a narrower strip of reflected
        // light. Filter the brushing and key strip as the model recedes.
        vec3 r=vEffect/max(.001,length(vEffect));
        float sky=smoothstep(-.13,.32,r.y);
        vec3 bounce=mix(vec3(.86,.70,.57),vec3(1.05,1.18,1.26),sky);
        float field=dot(r,vec3(.42,.85,-.31));
        float footprint=fwidth(field);
        float strip=1.-smoothstep(.034,.13+footprint,abs(field-.57));
        float brush=vPattern.x*1850.+vPattern.y*23.;
        float polish=.98+.02*sin(brush)*(1.-smoothstep(.6,3.,fwidth(brush)));
        float rim=smoothstep(.27,.92,r.z);
        vec3 metal=vColor*(bounce*polish+.22*rim);
        metal+=sqrt(max(vec3(0.),vColor))*(.53*strip/(1.+6.*footprint)+.12*rim);
        outColor=vec4(mix(surface_response(metal),uFogColor,vFog),vOpacity);
    } else if(vFinish==16.){
        // Analytic fine hanging fibres on editable ribbon geometry. Filter
        // the striation before it falls below the pixel footprint.
        vec2 p=vPattern;
        float grain=mineral_grain(vec2(p.x*7.1,p.y*.63));
        float phase=p.x*173.+.55*sin(p.y*2.1)+.24*sin(p.y*6.7)+grain*.9;
        float pixel=max(fwidth(phase),.001);
        float strand=.5+.5*cos(phase);
        float detail=1.-smoothstep(1.1,3.8,pixel);
        if(strand<(.28+.20*grain)*detail) discard;
        float tone=mix(.43,1.38,pow(strand,.48));
        vec3 color=vColor*(.80+.22*grain)*mix(1.,tone,detail);
        outColor=vec4(mix(surface_response(color),uFogColor,vFog),vOpacity);
    } else if(vOpacity<=-4.){
        float r=length(vShadow);
        float wake=1.-smoothstep(.018,.074+min(.15,fwidth(r)),abs(r-.76));
        outColor=vec4(mix(vec3(.70,.89,.93),uFogColor,vFog),(-vOpacity-4.)*wake*(1.-vFog));
    } else if(vOpacity<-3.){
        float glow=max(0.,1.-abs(vShadow.x));
        float opacity=(-vOpacity-3.)*glow*glow*(1.-vFog);
        outColor=vec4(mix(vColor,uFogColor,vFog),opacity);
    } else if(vOpacity<-1.5){
        float band=max(0.,1.-dot(vShadow,vShadow));
        float strands=.66+.34*sin(17.*vShadow.y+6.*vShadow.x);
        outColor=vec4(mix(vColor,uFogColor,vFog),(-vOpacity-2.)*band*band*strands*(1.-vFog));
    } else if(vOpacity<0.){
        float cover=1.-smoothstep(.02,1.,dot(vShadow,vShadow));
        // A broad penumbra under the body and a narrower contact ellipse
        // per sole. Both share the same two terrain-aligned shadow draws.
        vec2 sole=vShadow*vec2(2.23,1.48);
        float contact=vEffect.z*(1.-smoothstep(.10,1.,dot(sole,sole)));
        float opacity=-vOpacity*(cover+1.65*contact)*(1.-vFog);
        outColor=vec4(.014,.016,.017,opacity);
    } else outColor=vec4(mix(surface_response(vColor*surface_pattern(vPattern)),uFogColor,vFog),vOpacity);
    if(uEyeWindow.z>0.) {
        float distancePx=length(gl_FragCoord.xy-uEyeWindow.xy);
        outColor.a*=1.-.86*(1.-smoothstep(.24,1.,distancePx*uEyeWindow.z));
    }
}
)GLSL";
constexpr const char *surface_response_glsl = R"GLSL(
// Keep snow, steel and masonry detail when several local lights overlap.
// Compress the brightest channel and scale all three together to retain hue.
vec3 surface_response(vec3 color) {
    float peak=max(color.r,max(color.g,color.b));
    if(peak<=.85) return color;
    float excess=peak-.85;
    return color*((.85+.15*excess/(.15+excess))/peak);
}
)GLSL";
constexpr const char *lighting_glsl = R"GLSL(
uniform float uFogDensity,uAmbient,uLightCount,uShelter,uSceneTime,uSpherical,uFlat;
uniform vec4 uGroundNormal,uGroundEast,uGroundNorth;
uniform vec4 uLightPoint[6],uLightColor[6],uLightNormal[6];
out float vOpacity;
out vec2 vShadow;
out vec2 vPattern;
flat out float vFinish;
vec3 lit(vec3 color,vec4 q) {
    vec3 lamps=vec3(0.);
    for(int i=0;i<int(uLightCount);++i){
        vec4 lamp=uLightPoint[i];
        float chord=max(0.,uSpherical>.5?1.-dot(q,lamp):q.x*lamp.x-dot(q.yzw,lamp.yzw)-1.);
        if(uFlat>.5){vec3 d=q.yzw-lamp.yzw;chord=.5*dot(d,d);}
        float inside=max(0.,1.-chord*abs(uLightColor[i].w));
        if(uLightColor[i].w<0.) {
            vec4 normal=uLightNormal[i];
            float side=uFlat>.5?dot(q.yzw-lamp.yzw,normal.yzw):
                uSpherical>.5?dot(q,normal):-q.x*normal.x+dot(q.yzw,normal.yzw);
            // Include the pane and its inner frame in the daylight falloff,
            // while suppressing spill beyond the exterior face.
            inside*=1.-smoothstep(-.25,.30,side*uL);
        }
        lamps+=uLightColor[i].rgb*inside*inside;
    }
    return color*(uAmbient+lamps)+lamps*.10;
}
float haze(vec4 q,float L,float nearDist,float farDist){
    float distance=L*(uFlat>.5?length(q.yzw):uSpherical>.5?acos(clamp(q.x,-1.,1.)):acosh(max(1.,q.x)));
    float farHemisphere=uSpherical>.5?smoothstep(0.,.95,-q.x):0.;
    if(uFogDensity<=0.) return smoothstep(nearDist,farDist,distance)*mix(.82,.59,farHemisphere);
    float heightDot=dot(q,uGroundNormal);
    float surfaceHeight=L*(uFlat>.5?heightDot:uSpherical>.5?asin(clamp(heightDot,-1.,1.)):asinh(heightDot));
    float lowMist=1.-smoothstep(1.4,9.5,surfaceHeight);
    float drift=.56+.22*sin(dot(q,uGroundEast)*L*.12+uSceneTime*.33)+
               .22*sin(dot(q,uGroundNorth)*L*.19-uSceneTime*.21);
    float density=uFogDensity*mix(.60,1.12+.87*drift,lowMist)*mix(1.,.47,uShelter);
    float fog=1.-exp(-max(0.,distance-2.)*density);
    return mix(fog,min(fog,.76),farHemisphere);
}
)GLSL";
constexpr const char *sky_vs = R"GLSL(#version 330 core
out vec2 vClip;
void main(){
    vClip=gl_VertexID==0?vec2(-1.,-1.):gl_VertexID==1?vec2(3.,-1.):vec2(-1.,3.);
    gl_Position=vec4(vClip,1.,1.);
})GLSL";
constexpr const char *sky_fs = R"GLSL(#version 330 core
in vec2 vClip;
uniform vec4 uSpread;
uniform vec3 uNormal,uMoon,uFog,uCloudEast,uCloudNorth;
uniform float uOvercast,uDaylight,uAurora,uSceneTime;
out vec4 outColor;
float cloud_noise(vec2 p) {
    vec2 cell=floor(p),f=fract(p);
    f=f*f*(3.-2.*f);
    uvec2 lattice=uvec2(ivec2(cell));
    const uint strideX=0x9e3779b9u, strideY=0x85ebca6bu;
    uint key=lattice.x*strideX+lattice.y*strideY;
    uvec4 keys=uvec4(key)+uvec4(0u,strideX,strideY,strideX+strideY);
    keys=(keys^(keys>>16u))*0x7feb352du;
    vec4 value=vec4((keys^(keys>>16u))>>8u)*(1./16777216.);
    return mix(mix(value.x,value.y,f.x),mix(value.z,value.w,f.x),f.y);
}
void main(){
    vec3 dir=normalize(vec3((vClip-uSpread.zw)*uSpread.xy,1.));
    float height=dot(dir,uNormal);
    if(uAurora>.5) {
        vec3 bearing=vec3(dot(dir,uCloudEast),height,dot(dir,uCloudNorth));
        float azimuth=atan(bearing.x,bearing.z);
        float horizon=1.-smoothstep(.015,.63,abs(height));
        vec3 night=mix(vec3(.041,.047,.111),uFog*1.03,horizon);
        vec2 sweep=bearing.xz*(3.2+abs(height)*4.8)+vec2(height*3.15,height*6.7);
        float vapor=.58*cloud_noise(sweep)+.28*cloud_noise(sweep*2.1+11.)+.14*cloud_noise(sweep*5.3);
        night=mix(night,vec3(.30,.145,.39),smoothstep(.38,.85,vapor)*(.45+.35*horizon));
        float ribbon=.25+.16*sin(azimuth*2.0+.22)+.054*sin(azimuth*5.0);
        float band=exp(-abs(height-ribbon)*18.)*(.27+.73*vapor);
        float fringe=smoothstep(.02,.10,height-ribbon)*exp(-max(height-ribbon,0.)*8.);
        vec3 veil=vec3(.08,.39,.36)*band+vec3(.13,.22,.43)*fringe;
        vec2 stars=vec2(bearing.x*93.+bearing.z*37.,height*128.+bearing.z*35.);
        float hash=cloud_noise(floor(stars));
        float star=1.-smoothstep(.055,.145,length(fract(stars)-vec2(.38+.21*hash,.51)));
        star*=step(.978,hash)*smoothstep(.08,.42,height);
        outColor=vec4(night+veil+vec3(.67,.78,.90)*star,1.);
        return;
    }
    if(uOvercast>.5) {
        vec3 cloud=normalize(dir+vec3(.01));
        float billow=.5+.24*sin(dot(cloud,vec3(7.1,5.3,-3.7)))+.19*sin(dot(cloud,vec3(-13.5,8.7,6.2)));
        float zenith=smoothstep(.015,.71,height);
        vec3 air=mix(uFog*1.10,uFog*mix(.66,.94,billow),zenith);
        outColor=vec4(air,1.);
        return;
    }
    if(uDaylight>.5) {
        float elevation=max(0.,height);
        vec2 bearing=vec2(dot(dir,uCloudEast),dot(dir,uCloudNorth));
        // Same local daylight direction as window_daylight and the mesh key.
        vec3 sun=normalize(vec3(-.45,.85,.30));
        float solar=max(0.,dot(vec3(bearing.x,height,bearing.y),sun));
        float warmth=max(0.,dot(bearing,normalize(sun.xz)));
        vec3 haze=mix(vec3(.69,.81,.89),vec3(.99,.84,.62),warmth);
        vec3 horizon=mix(uFog,haze,.65);
        vec3 sky=mix(horizon,vec3(.36,.66,.83),smoothstep(-.08,.36,height));
        sky=mix(sky,vec3(.14,.38,.67),smoothstep(.21,.93,elevation));
        sky=mix(uFog,sky,smoothstep(-.47,-.035,height));
        sky+=vec3(.33,.24,.12)*pow(solar,11.)+vec3(.45,.37,.29)*pow(solar,162.);
        sky=mix(sky,vec3(1.,.98,.83),smoothstep(.99937,.99956,solar));
        // Two bands of wind-sheared cloud, anchored to the tangent horizon.
        // Offset sampling picks out the silver edges facing the sun.
        vec2 wind=uSceneTime*vec2(.009,-.003);
        vec2 p=bearing*vec2(2.52,2.08)/(.23+max(-.10,height))+vec2(3.5,-1.7)+wind;
        vec2 shear=mat2(.8,.6,-.6,.8)*p;
        float broad=cloud_noise(p);
        float cloud=.55*broad+.26*cloud_noise(shear*2.16+4.)+
                    .13*cloud_noise(p*4.51-2.)+.06*cloud_noise(shear*9.1);
        float cover=smoothstep(.485,.595,cloud)*smoothstep(-.071,.17,height);
        float bright=smoothstep(-.12,.12,broad-cloud_noise(p+sun.xz*.14));
        vec3 vapor=mix(vec3(.66,.76,.84),vec3(1.,.974,.86),.7*bright+.3*smoothstep(.4,.71,cloud));
        vapor+=vec3(.13,.102,.055)*pow(solar,5.)*(1.-smoothstep(.47,.68,cloud));
        float veil=cloud_noise((p+.48*wind)*vec2(.53,3.83)+7.);
        sky=mix(sky,vec3(.94,.94,.89),.21*smoothstep(.51,.93,veil)*smoothstep(.04,.36,elevation));
        outColor=vec4(mix(sky,vapor,cover*.94),1.);
        return;
    }
    float mist=1.-smoothstep(.015,.63,height);
    vec3 dark=vec3(.027,.031,.065);
    vec3 air=mix(dark,uFog*1.17,mist);
    float lune=1.-smoothstep(.00052,.00069,1.-dot(dir,uMoon));
    vec3 side=normalize(vec3(uMoon.z,0.,-uMoon.x));
    vec3 shadow=normalize(uMoon+side*.024+vec3(0.,.017,0.));
    lune*=smoothstep(.00046,.00062,1.-dot(dir,shadow));
    float halo=(1.-smoothstep(.0008,.013,1.-dot(dir,uMoon)))*.14;
    outColor=vec4(air+vec3(.61,.67,.86)*(halo+lune*.77),1.);
})GLSL";
constexpr const char *terrain_fp64_vs = R"GLSL(#version 330 core
#extension GL_ARB_gpu_shader_fp64 : require
layout(location=0) in vec4 aHigh;
layout(location=1) in vec4 aLow;
uniform dvec4 uEye,uRight,uUp,uForward;
uniform vec4 uProjection;
uniform vec2 uDepth;
uniform float uL;
out float vFog;
double metric(dvec4 a,dvec4 b,double sign){return sign*a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w;}
void main(){
    dvec4 p=dvec4(aHigh)+dvec4(aLow);
    double sign=uSpherical>.5?1.:-1.;
    vec4 q=vec4(sign*metric(p,uEye,sign),metric(p,uRight,sign),metric(p,uUp,sign),metric(p,uForward,sign));
    if(uFlat>.5){
        dvec3 d=p.yzw-uEye.yzw;
        q=vec4(1.,dot(d,uRight.yzw),dot(d,uUp.yzw),dot(d,uForward.yzw));
    }
    ground_vertex(q);
}
)GLSL";
GLuint link_program(const char *vertex, const char *pixel) {
    auto shader = [](GLenum type, const char *text) {
        const auto s = gl::CreateShader(type);
        gl::ShaderSource(s, 1, &text, nullptr);
        gl::CompileShader(s);
        GLint ok = 0;
        gl::GetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char error[4096]{};
            gl::GetShaderInfoLog(s, 4096, nullptr, error);
            gl::DeleteShader(s);
            throw std::runtime_error(std::string("Shader compilation: ") + error);
        }
        return s;
    };
    const auto v = shader(GL_VERTEX_SHADER, vertex);
    GLuint f;
    try {
        f = shader(GL_FRAGMENT_SHADER, pixel);
    } catch (...) {
        gl::DeleteShader(v);
        throw;
    }
    const auto p = gl::CreateProgram();
    gl::AttachShader(p, v);
    gl::AttachShader(p, f);
    gl::LinkProgram(p);
    gl::DeleteShader(v);
    gl::DeleteShader(f);
    GLint ok = 0;
    gl::GetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char error[4096]{};
        gl::GetProgramInfoLog(p, 4096, nullptr, error);
        gl::DeleteProgram(p);
        throw std::runtime_error(std::string("Shader linking: ") + error);
    }
    return p;
}
GLuint surface_program(const char *vertex, const char *pixel, const char *vertex_fields = "") {
    std::string vertex_source(vertex), pixel_source(pixel);
    vertex_source.insert(vertex_source.find("void main()"), std::string(lighting_glsl) + vertex_fields);
    pixel_source.insert(pixel_source.find("void main()"), surface_response_glsl);
    return link_program(vertex_source.c_str(), pixel_source.c_str());
}
struct Instance {
    float data[28];
    float frost, cloak;
};
struct GlobalTerrainVertex {
    float high[4], low[4];
};
struct GroundBuffers {
    GLuint vao = 0, vertices = 0, materials = 0, indices = 0, atlas = 0, trail = 0;
    std::array<float, 4> trail_mapping{};
    ~GroundBuffers() {
        const GLuint buffers[]{vertices, materials, indices};
        gl::DeleteBuffers(3, buffers);
        gl::DeleteVertexArrays(1, &vao);
        const GLuint textures[]{atlas, trail};
        glDeleteTextures(2, textures);
    }
};
struct UniformLocations {
    GLint projection = -1, depth = -1, radius = -1, time = -1;
    std::array<GLint, 4> camera{-1, -1, -1, -1};
    GLint fog_color = -1, fog_density = -1, ambient = -1, light_count = -1, light_points = -1,
          light_colors = -1, light_normals = -1, ground_normal = -1, shelter = -1, ground_east = -1, ground_north = -1,
          scene_time = -1, spherical = -1, flat = -1;
};
UniformLocations uniform_locations(GLuint shader) {
    UniformLocations u{gl::GetUniformLocation(shader, "uProjection"), gl::GetUniformLocation(shader, "uDepth"),
                       gl::GetUniformLocation(shader, "uL"), gl::GetUniformLocation(shader, "uTime")};
    u.fog_color = gl::GetUniformLocation(shader, "uFogColor");
    u.fog_density = gl::GetUniformLocation(shader, "uFogDensity");
    u.ambient = gl::GetUniformLocation(shader, "uAmbient");
    u.light_count = gl::GetUniformLocation(shader, "uLightCount");
    u.light_points = gl::GetUniformLocation(shader, "uLightPoint[0]");
    u.light_colors = gl::GetUniformLocation(shader, "uLightColor[0]");
    u.light_normals = gl::GetUniformLocation(shader, "uLightNormal[0]");
    u.ground_normal = gl::GetUniformLocation(shader, "uGroundNormal");
    u.shelter = gl::GetUniformLocation(shader, "uShelter");
    u.ground_east = gl::GetUniformLocation(shader, "uGroundEast");
    u.ground_north = gl::GetUniformLocation(shader, "uGroundNorth");
    u.scene_time = gl::GetUniformLocation(shader, "uSceneTime");
    u.spherical = gl::GetUniformLocation(shader, "uSpherical");
    u.flat = gl::GetUniformLocation(shader, "uFlat");
    return u;
}
struct Model {
    GLuint vao = 0, vertices = 0, instances = 0, indices = 0;
    int count = 0, opaque = 0;
    std::size_t capacity = 1024;
    std::size_t allocated = 0;
    std::vector<Instance> pending;
    std::array<Model *, 2> lod{};
    double radius = 0, edge = 0;
};
static std::array<float, 4> local(h3::Vec p, const Camera &c) {
    if (c.space.hyperbolic()) {
        // Instance attributes already round to float. Pack the four products
        // in double, and use the native extended dot whenever the error bound
        // straddles a float rounding boundary. Camera tangent components are
        // bounded by the eye's time coordinate in an orthonormal frame.
        const double error = 16 * std::numeric_limits<double>::epsilon() * (1 + c.position.t) *
                             (std::abs(p.t) + std::abs(p.x) + std::abs(p.y) + std::abs(p.z));
        const double a = -p.t;
        const std::array axes{c.position, c.right, c.up, c.forward};
        std::array<double, 4> dots;
        for (std::size_t i = 0; i < dots.size(); ++i) {
            const auto &v = axes[i];
            dots[i] = a * v.t + p.x * v.x + p.y * v.y + p.z * v.z;
        }
        std::array<float, 4> result;
        for (std::size_t i = 0; i < dots.size(); ++i) {
            const auto low = static_cast<float>(dots[i] - error);
            const auto high = static_cast<float>(dots[i] + error);
            result[i] = low == high && low != 0 ? low : static_cast<float>(h3::dot(p, axes[i]));
        }
        result[0] = -result[0];
        return result;
    }
    const auto [t, x, y, z] = c.coordinates(p);
    return {static_cast<float>(t), static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
}
static bool same_basis(const Camera &a, const Camera &b) {
    auto same = [](h3::Vec p, h3::Vec q) { return p.t == q.t && p.x == q.x && p.y == q.y && p.z == q.z; };
    return same(a.position, b.position) && same(a.right, b.right) && same(a.up, b.up) &&
           same(a.forward, b.forward);
}
unsigned terrain_chunk_size() {
    constexpr unsigned default_size = 512;
    const auto *value = std::getenv("CURVED_TERRAIN_CHUNK_TRIANGLES");
    if (!value) return default_size;
    unsigned size = 0;
    const auto *end = value + std::strlen(value);
    const auto parsed = std::from_chars(value, end, size);
    return parsed.ec == std::errc{} && parsed.ptr == end && size >= 256 && size <= 16384 ? size : default_size;
}
static std::array<double, 2> projectile_angles(const h3::Space &space, h3::Vec position, h3::Vec direction) {
    const auto frame = space.frame(position);
    const double east = space.dot(direction, frame.east), north = space.dot(direction, frame.north);
    return {std::atan2(east, north), -std::atan2(space.dot(direction, frame.up), std::hypot(east, north))};
}
} // namespace
struct Renderer::Impl {
    static constexpr std::string_view upper_arm_model = "ragdoll/upper-arm", forearm_model = "ragdoll/forearm";
    const Catalog &catalog;
    const Terrain *terrain = nullptr;
    std::unique_ptr<GroundBuffers> ground;
    SceneTarget scene_target;
    WaterScreen water_screen;
    GLuint mesh_program = 0, terrain_program = 0, sky_program = 0;
    GLuint weather_program = 0, weather_vao = 0, weather_buffer = 0;
    GLint weather_rain = -1, eye_window = -1;
    Weather weather = Weather::Clear;
    std::vector<WeatherVertex> weather_vertices;
    std::vector<WeatherParticle> weather_particles;
    GLint ground_grass = -1, ground_road = -1, ground_water = -1, ground_settings = -1, ground_water_start = -1,
          ground_trail_mapping = -1, ground_grass_blades = -1,
          ground_hydrology = -1, ground_authored = -1, ground_scale = -1, ground_suspended = -1,
          ground_cut = -1;
    float terrain_cut = 1000000.f;
    GLsizei ground_index_count = 0;
    std::vector<TerrainChunk> ground_chunks;
    std::vector<GLsizei> ground_counts;
    std::vector<const void *> ground_offsets;
    std::optional<TerrainClip> ground_clip;
    unsigned ground_visible_triangles = 0;
    bool ground_visibility_cache = std::getenv("CURVED_DISABLE_TERRAIN_VISIBILITY_CACHE") == nullptr;
    bool ground_culling = std::getenv("CURVED_DISABLE_TERRAIN_CULL") == nullptr;
    float water_start = 0;
    std::array<GLint, 10> sky_uniforms{};
    UniformLocations mesh_uniforms, terrain_uniforms;
    struct Lamp {
        h3::Vec position;
        VisualRecipe::Light recipe;
        double phase;
        const WorldObject *source;
    };
    std::vector<Lamp> lamps;
    std::uint32_t lamp_epoch = 0;
    std::array<float, 24> light_points{}, light_colors{}, light_normals{};
    std::array<const WorldObject *, 6> light_sources{};
    unsigned light_count = 0;
    float ambient = 1;
    float sheltered = 0, scene_time = 0;
    PFNGLUNIFORM4DVPROC uniform4dv = nullptr;
    std::map<std::string, Model, std::less<>> models;
    using JointModels = std::array<std::string, static_cast<unsigned>(ArtJoint::Count)>;
    std::map<std::string, JointModels, std::less<>> joint_models;
    struct RuneDrawing {
        double expires_at = 0;
        std::vector<RuneStroke> strokes;
    };
    std::map<RefId, RuneDrawing> rune_drawings;
    std::optional<RuneSite> preview_site;
    std::uint64_t preview_geometry = 0;
    std::vector<RuneStroke> preview_strokes;
    std::map<std::string, std::array<std::string, bone_index(RagdollBone::RightUpperArm)>, std::less<>> corpse_models;
    std::vector<h3::Vec> terrain_points;
    std::vector<std::array<double, 2>> terrain_chart_points;
    std::vector<std::uint32_t> terrain_surface_indices;
    std::vector<std::array<float, 4>> terrain_relative;
    std::vector<Understory> understory;
    std::vector<GrassPatch> grass;
    struct PropCell {
        h3::Vec center;
        double reach;
        bool visible;
    };
    struct PropBound {
        std::size_t cell;
        double visual_radius, reach;
    };
    std::vector<PropCell> prop_cells;
    std::vector<PropBound> prop_bounds;
    std::uint32_t prop_epoch = 0;
    std::vector<unsigned> object_lods;
    std::uint32_t lod_epoch = 0;
    std::optional<MeshLodView> lod_view;
    bool scenery_lod = std::getenv("CURVED_DISABLE_SCENERY_LOD") == nullptr;
    bool mesh_indexing = std::getenv("CURVED_DISABLE_MESH_INDEXING") == nullptr;
    struct DistantPose {
        Handle actor;
        std::uint32_t revision;
        std::uint64_t tick;
        h3::Vec position;
        h3::Frame frame;
        ActorRigPose pose;
    };
    std::unordered_map<RefId, DistantPose> distant_poses;
    std::uint32_t pose_epoch = 0;
    std::uint64_t pose_tick = 0;
    float instance_cloak = 0;
    struct ActorDraw {
        const Actor &actor;
        const UnitDef &unit;
        MotionPose motion;
        WeaponStyle style;
        bool close, rigged, simple = false;
        h3::Frame frame{};
        const SkeletonPose *replacement = nullptr;
        const DistantPose *cached = nullptr;
        std::size_t job = 0;
    };
    std::vector<ActorDraw> actor_draws;
    struct CorpseDraw {
        const Corpse &corpse;
        const UnitDef &unit;
        std::optional<std::size_t> job;
    };
    std::vector<CorpseDraw> corpse_draws;
    std::vector<SceneRequest> scene_requests;
    SceneBatch scene_batch;
    struct SettledRig {
        RefId corpse = 0;
        std::uint64_t geometry = 0;
        SkeletonPose pose;
    };
    std::array<SettledRig, limits::corpses> settled_rigs{};
    Camera terrain_camera;
    bool terrain_rebased = false;
    std::array<GLuint, 8> gpu_queries{};
    std::size_t gpu_head = 0, gpu_pending = 0;
    bool gpu_active = false;
    RenderStats stats;
    explicit Impl(const Catalog &c) : catalog(c) {}
    ~Impl() {
        if (gpu_active)
            gl::EndQuery(GL_TIME_ELAPSED);
        if (gpu_queries.front())
            gl::DeleteQueries(static_cast<GLsizei>(gpu_queries.size()), gpu_queries.data());
        for (auto &[id, m] : models) {
            (void)id;
            gl::DeleteBuffers(1, &m.vertices);
            gl::DeleteBuffers(1, &m.instances);
            gl::DeleteBuffers(1, &m.indices);
            gl::DeleteVertexArrays(1, &m.vao);
        }
        if (mesh_program)
            gl::DeleteProgram(mesh_program);
        if (terrain_program)
            gl::DeleteProgram(terrain_program);
        if (sky_program)
            gl::DeleteProgram(sky_program);
        if (weather_program) {
            gl::DeleteProgram(weather_program);
            gl::DeleteBuffers(1, &weather_buffer);
            gl::DeleteVertexArrays(1, &weather_vao);
        }
    }
    void precipitation() {
        if (weather_vertices.empty())
            return;
        if (!weather_program) {
            weather_program = link_program(weather_vs, weather_fs);
            weather_rain = gl::GetUniformLocation(weather_program, "uRain");
            gl::GenVertexArrays(1, &weather_vao);
            gl::GenBuffers(1, &weather_buffer);
            gl::BindVertexArray(weather_vao);
            gl::BindBuffer(GL_ARRAY_BUFFER, weather_buffer);
            gl::EnableVertexAttribArray(0);
            gl::VertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(WeatherVertex), nullptr);
            gl::EnableVertexAttribArray(1);
            gl::VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(WeatherVertex),
                                    reinterpret_cast<void *>(offsetof(WeatherVertex, shape)));
            ++stats.buffers;
        }
        gl::UseProgram(weather_program);
        gl::Uniform1f(weather_rain, weather == Weather::Rain ? 1.f : 0.f);
        gl::BindVertexArray(weather_vao);
        gl::BindBuffer(GL_ARRAY_BUFFER, weather_buffer);
        gl::BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(weather_vertices.size() * sizeof(WeatherVertex)),
                       weather_vertices.data(), GL_STREAM_DRAW);
        glDepthMask(GL_FALSE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(weather_vertices.size()));
        glDisable(GL_BLEND);
        glDepthMask(GL_TRUE);
        ++stats.draw_calls;
        stats.precipitation_triangles = static_cast<unsigned>(weather_vertices.size() / 3);
        stats.triangles += stats.precipitation_triangles;
    }
    void begin_gpu() {
        // Results are read only after the driver reports completion. A busy GPU
        // can exhaust this bounded ring; that frame simply has no timing query.
        // In particular, diagnostics never wait for GL_QUERY_RESULT.
        while (gpu_pending) {
            GLint ready = GL_FALSE;
            gl::GetQueryObjectiv(gpu_queries[gpu_head], GL_QUERY_RESULT_AVAILABLE, &ready);
            if (!ready)
                break;
            GLuint64 elapsed = 0;
            gl::GetQueryObjectui64v(gpu_queries[gpu_head], GL_QUERY_RESULT, &elapsed);
            stats.gpu_ms = static_cast<double>(elapsed) / 1000000;
            ++stats.gpu_samples;
            gpu_head = (gpu_head + 1) % gpu_queries.size();
            --gpu_pending;
        }
        gpu_active = gpu_pending < gpu_queries.size();
        if (gpu_active)
            gl::BeginQuery(GL_TIME_ELAPSED, gpu_queries[(gpu_head + gpu_pending) % gpu_queries.size()]);
    }
    void end_gpu() {
        if (gpu_active) {
            gl::EndQuery(GL_TIME_ELAPSED);
            ++gpu_pending;
        }
        gpu_active = false;
    }
    void uniforms(GLuint p, const Camera &camera, Detail scenery = Detail::High) {
        gl::UseProgram(p);
        const auto &locations = p == mesh_program ? mesh_uniforms : terrain_uniforms;
        const auto &h = terrain->space();
        const auto [near_depth, far_depth] = camera.inverse_depth_bounds();
        const double f = 1 / std::tan(camera.fov * .5);
        const std::array<float, 4> projection{static_cast<float>(f / camera.aspect), static_cast<float>(f),
                                              static_cast<float>(camera.projection_offset[0]),
                                              static_cast<float>(camera.projection_offset[1])};
        gl::Uniform4fv(locations.projection, 1, projection.data());
        gl::Uniform2f(locations.depth,
                      static_cast<float>((near_depth + far_depth) / (near_depth - far_depth)),
                      static_cast<float>(2 / (near_depth - far_depth)));
        gl::Uniform1f(locations.radius, static_cast<float>(h.radius()));
        gl::Uniform1f(locations.spherical, h.spherical() ? 1.f : 0.f);
        gl::Uniform1f(locations.flat, h.flat() ? 1.f : 0.f);
        const auto &recipe = terrain->recipe();
        if (p == terrain_program) {
            gl::Uniform3f(ground_grass, recipe.grass[0], recipe.grass[1], recipe.grass[2]);
            gl::Uniform3f(ground_road, recipe.road_color[0], recipe.road_color[1], recipe.road_color[2]);
            gl::Uniform3f(ground_water, recipe.water[0], recipe.water[1], recipe.water[2]);
            const std::array settings{static_cast<float>(terrain->seed() % 1013) * .083f,
                                      static_cast<float>(recipe.keep_scale), recipe.crypt ? 1.f : 0.f,
                                      recipe.closed_ground ? 1.f : 0.f};
            gl::Uniform4fv(ground_settings, 1, settings.data());
            gl::Uniform1f(ground_scale, static_cast<float>(terrain->feature_scale()));
            gl::Uniform1f(ground_water_start, water_start);
            const auto style = !recipe.layout ? AuthoredGround::None :
                               recipe.layout->mineral_ground ? AuthoredGround::Mineral :
                               weather == Weather::Snow ? AuthoredGround::Snow :
                               recipe.layout->dry_transition ? AuthoredGround::DryTransition :
                               recipe.layout->ground_cover ? AuthoredGround::Cobblestones : AuthoredGround::Meadow;
            gl::Uniform1f(ground_authored, static_cast<float>(style));
            gl::Uniform1f(ground_suspended, recipe.layout && recipe.layout->suspended_land ? 1.f : 0.f);
            gl::Uniform1f(ground_cut, terrain_cut);
            const bool blades = scenery != Detail::Low && (!recipe.layout || recipe.layout->grass_blades);
            gl::Uniform1f(ground_grass_blades, blades ? 1.f : 0.f);
            gl::Uniform4fv(ground_trail_mapping, 1, ground->trail_mapping.data());
            gl::Uniform3f(ground_hydrology, static_cast<float>(recipe.rivers), static_cast<float>(terrain->water_level()),
                          static_cast<float>(terrain->flood_line()));
        }
        const auto fog = recipe.fog_density > 0 ? recipe.fog_color : std::array{.63f, .74f, .70f};
        gl::Uniform3f(locations.fog_color, fog[0], fog[1], fog[2]);
        // A high observer's sightline spends less of its length in ground mist.
        const double above = recipe.fog_density > 0 ? std::clamp((h.height(camera.position) - 12) / 43, 0., 1.) : 0.;
        const double density = recipe.fog_density * std::lerp(1., .38, above * above * (3 - 2 * above));
        gl::Uniform1f(locations.fog_density, static_cast<float>(density));
        gl::Uniform1f(locations.ambient, ambient);
        gl::Uniform1f(locations.shelter, sheltered);
        if (recipe.fog_density > 0) {
            const std::array<float, 4> normal{static_cast<float>(camera.position.y),
                                              static_cast<float>(camera.right.y),
                                              static_cast<float>(camera.up.y),
                                              static_cast<float>(camera.forward.y)};
            gl::Uniform4fv(locations.ground_normal, 1, normal.data());
            auto ground_east = local({0, 1, 0, 0}, camera);
            auto ground_north = local({0, 0, 0, 1}, camera);
            const float sign = h.spherical() ? 1.f : -1.f;
            ground_east[0] = h.flat() ? static_cast<float>(camera.position.x) : sign * ground_east[0];
            ground_north[0] = h.flat() ? static_cast<float>(camera.position.z) : sign * ground_north[0];
            gl::Uniform4fv(locations.ground_east, 1, ground_east.data());
            gl::Uniform4fv(locations.ground_north, 1, ground_north.data());
        }
        gl::Uniform1f(locations.scene_time, scene_time);
        gl::Uniform1f(locations.light_count, static_cast<float>(light_count));
        if (light_count) {
            gl::Uniform4fv(locations.light_points, static_cast<GLsizei>(light_count), light_points.data());
            gl::Uniform4fv(locations.light_colors, static_cast<GLsizei>(light_count), light_colors.data());
            gl::Uniform4fv(locations.light_normals, static_cast<GLsizei>(light_count), light_normals.data());
        }
    }
    void water_contacts(const World &world, const Camera &camera, const MotionHistory *motion, double alpha,
                        double time, int viewer_team) {
        const auto &layout = terrain->recipe().layout;
        if (!layout || !layout->shallow_depth)
            return;
        const auto &h = terrain->space();
        const double nearby = h.distance_limit(64.);
        unsigned shown = 0;
        for (const auto handle : world.actors()) {
            const auto *actor = world.inspect(handle);
            if (!actor || actor->airborne || h.distance_key(actor->position, camera.position) > nearby ||
                h.height(actor->position) > terrain->water_level_at(actor->position) + .02 ||
                !world.visible_to_player(*actor, viewer_team, camera.spectator))
                continue;
            const auto pose = motion ? motion->pose(world, handle, alpha) : std::nullopt;
            const auto point = pose ? pose->position : actor->position;
            const double level = terrain->water_level_at(point);
            const double height = h.height(point);
            const auto footing = world.acoustic_footing(point);
            if (footing.object || footing.material != AcousticMaterial::Water || height > level - .01 ||
                std::abs(h.height(footing.point) - height) > .13)
                continue;
            const double speed = std::clamp(actor->values.velocity / 3.4, 0., 1.);
            const double walk = pose ? pose->walk : actor->walk;
            const double phase = speed > .08 ? std::abs(walk) / std::numbers::pi + .5 : time * .86 + .127 * (handle.ref & 7);
            const double age = phase - std::floor(phase);
            const auto surface = h.lift(h.ground(point), level + .010);
            put("core:rig_shadow", surface, 0, .71, {}, camera, 0, 0, 0, 0, .23, 6);
            put("core:rig_shadow", surface, 0, std::lerp(.49, 1.60, age), {}, camera, 0, 0, 0, 0,
                (.46 + .34 * speed) * (1. - age), 12);
            if (++shown == 12)
                break;
        }
    }
    void scene_lighting(const World &world, const Camera &camera, double time) {
        const auto &h = terrain->space();
        const auto &recipe = terrain->recipe();
        scene_time = static_cast<float>(time);
        sheltered = terrain->underground(camera.position) ? 1.f : 0.f;
        ambient = static_cast<float>(std::lerp(recipe.ambient_light, recipe.underground_light, sheltered));
        const auto epoch = world.epoch();
        if (lamp_epoch != epoch) {
            lamp_epoch = epoch;
            lamps.clear();
            const auto collect = [&](const WorldObject &object) {
                for (const auto &light : catalog.visuals.at(object.base).lights) {
                    auto p = light;
                    p.radius *= static_cast<float>(std::max(.7, object.scale));
                    lamps.push_back({light_position(object, h, p),
                                     p, (object.handle.ref & 0xffffU) * .717 + lamps.size() * .24, &object});
                }
            };
            for (const auto &object : world.objects())
                collect(object);
            for (const auto &fort : world.fortresses())
                if (fort.body.handle)
                    collect(fort.body);
        }
        std::array<std::pair<double, const Lamp *>, 6> picks;
        picks.fill({45, nullptr});
        for (const auto &lamp : lamps) {
            if (!lamp.source->enabled)
                continue;
            if (lamp.recipe.daylight_normal && !recipe.daylight_sky)
                continue;
            const double key = h.distance_key(camera.position, lamp.position);
            if (key > h.distance_limit(picks.back().first + lamp.recipe.radius))
                continue;
            const double distance = h.dist(camera.position, lamp.position) - lamp.recipe.radius;
            if (distance >= picks.back().first)
                continue;
            for (auto &pick : picks)
                if (distance < pick.first) {
                    const auto old = pick;
                    pick = {distance, &lamp};
                    // Insert only the six best lamps, without allocating or sorting the whole scene.
                    const auto index = &pick - picks.data();
                    if (index + 1 < static_cast<std::ptrdiff_t>(picks.size())) {
                        std::move_backward(picks.begin() + index + 1, picks.end() - 1, picks.end());
                        picks[index + 1] = old;
                    }
                    break;
                }
        }
        light_count = 0;
        light_sources.fill(nullptr);
        for (const auto &pick : picks)
            if (const auto *lamp = pick.second)
            {
                const auto q = local(lamp->position, camera);
                const auto &s = lamp->recipe;
                double strength = s.intensity *
                    (1 + s.flicker * (.56 * std::sin(7.7 * time + lamp->phase) +
                                      .29 * std::sin(13.7 * time - lamp->phase) +
                                      .15 * std::sin(21.1 * time + lamp->phase * 3)));
                light_sources[light_count] = lamp->source;
                const auto slot = light_count++ * 4;
                std::copy(q.begin(), q.end(), light_points.begin() + slot);
                std::fill_n(light_normals.begin() + slot, 4, 0.f);
                if (s.daylight_normal) {
                    const auto normal = window_outward(h, lamp->source->position, lamp->source->yaw,
                                                       *s.daylight_normal);
                    const auto transported = h.transport(lamp->source->position, lamp->position, normal);
                    const auto local_normal = local(transported, camera);
                    std::copy(local_normal.begin(), local_normal.end(), light_normals.begin() + slot);
                    strength *= window_daylight(h, lamp->source->position, lamp->source->yaw,
                                                *s.daylight_normal, recipe.daylight_sky, weather);
                }
                for (int k = 0; k < 3; ++k)
                    light_colors[slot + k] = static_cast<float>(s.color[k] * strength);
                const double scale = h.sine(s.radius / (2 * h.radius()));
                light_colors[slot + 3] = static_cast<float>((s.daylight_normal ? -1. : 1.) / (2 * scale * scale));
            }
    }
    void draw_sky(const Camera &camera) {
        if (!sky_program) {
            sky_program = link_program(sky_vs, sky_fs);
            unsigned i = 0;
            for (const char *name : {"uSpread", "uNormal", "uMoon", "uFog", "uOvercast", "uDaylight",
                                     "uCloudEast", "uCloudNorth", "uAurora", "uSceneTime"})
                sky_uniforms[i++] = gl::GetUniformLocation(sky_program, name);
        }
        gl::UseProgram(sky_program);
        const auto &recipe = terrain->recipe();
        const auto fog = weather == Weather::Rain && !recipe.crypt ? std::array{.45f, .52f, .61f} : recipe.fog_color;
        const auto frame = terrain->space().frame(camera.position);
        const auto up = local(frame.up, camera);
        // Use a far spherical point or a hyperbolic ideal direction for the sky.
        const h3::Vec moon{camera.space.hyperbolic() ? 1. : 0., -.43, .23, -std::sqrt(1 - .43 * .43 - .23 * .23)};
        const auto q = local(moon, camera);
        const float len = std::sqrt(q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        const float spread = static_cast<float>(std::tan(camera.fov * .5));
        const std::array<float, 4> sky_projection{spread * static_cast<float>(camera.aspect), spread,
                                                  static_cast<float>(camera.projection_offset[0]),
                                                  static_cast<float>(camera.projection_offset[1])};
        gl::Uniform4fv(sky_uniforms[0], 1, sky_projection.data());
        gl::Uniform3f(sky_uniforms[1], up[1], up[2], up[3]);
        if (len > 1e-6f)
            gl::Uniform3f(sky_uniforms[2], q[1] / len, q[2] / len, q[3] / len);
        gl::Uniform3f(sky_uniforms[3], fog[0], fog[1], fog[2]);
        const bool overcast = (recipe.layout && weather == Weather::Snow) ||
                              (weather == Weather::Rain && !recipe.crypt);
        gl::Uniform1f(sky_uniforms[4], overcast ? 1.f : 0.f);
        const bool daylight = recipe.daylight_sky || (recipe.fog_density <= 0 && !recipe.crypt);
        gl::Uniform1f(sky_uniforms[5], daylight ? 1.f : 0.f);
        gl::Uniform1f(sky_uniforms[8], recipe.aurora_sky ? 1.f : 0.f);
        gl::Uniform1f(sky_uniforms[9], scene_time);
        if (daylight || recipe.aurora_sky) {
            const auto east = local(frame.east, camera), north = local(frame.north, camera);
            gl::Uniform3f(sky_uniforms[6], east[1], east[2], east[3]);
            gl::Uniform3f(sky_uniforms[7], north[1], north[2], north[3]);
        }
        glDepthMask(GL_FALSE);
        gl::BindVertexArray(ground->vao);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glDepthMask(GL_TRUE);
        ++stats.draw_calls;
        ++stats.triangles;
    }
    void moor_wisps(const Camera &camera, double time) {
        // Brief, scenery-only trails at three composed landmarks. The view-
        // facing patch is still a physical tangent mesh, tested against scene
        // depth, so it disappears naturally behind gravestones and earth.
        const auto &h = terrain->space();
        const double cutoff = h.distance_limit(32);
        for (std::size_t i = 0; i < 4; ++i) {
            const auto pose = wisp_pose(*terrain, i, time);
            if (!pose || h.distance_key(pose->point, camera.position) >= cutoff)
                continue;
            const auto [p, age] = *pose;
            const auto ray = h.log(p, camera.position);
            if (h.norm(ray) < .25)
                continue;
            const auto n = h.unit(ray);
            const auto f = h.frame(p);
            const auto side = h.transport(camera.position, p, camera.right);
            const auto x = side - n * h.dot(side, n);
            if (h.norm(x) < .1)
                continue;
            const auto east = h.unit(x);
            const auto u = f.up - n * h.dot(f.up, n) - east * h.dot(f.up, east);
            if (h.norm(u) < .1)
                continue;
            const h3::Frame facing{east, h.unit(u), n};
            const double envelope = std::sin(age * std::numbers::pi);
            put("core:moor_wisp", p, 0, .43 + age * .58, {.49f, .68f, .79f}, camera, 0, 0, 0, 0,
                .37 * envelope * envelope, 10, false, 0, false, &facing);
        }
    }
    void add_model(const std::string &id, std::vector<Vertex> data, const VisualRecipe *recipe = nullptr) {
        auto [model, inserted] = models.try_emplace(id);
        if (!inserted)
            throw std::logic_error("Duplicate renderer model: " + id);
        auto &m = model->second;
        const auto distance = [](const Vertex &a, const Vertex &b) {
            return std::hypot(double(a.x) - b.x, double(a.y) - b.y, double(a.z) - b.z);
        };
        for (std::size_t i = 0; i + 2 < data.size(); i += 3) {
            for (unsigned j = 0; j < 3; ++j) {
                const auto &v = data[i + j];
                m.radius = std::max(m.radius, std::hypot(double(v.x), double(v.y), double(v.z)));
                m.edge = std::max(m.edge, distance(v, data[i + (j + 1) % 3]));
            }
        }
        if (id == "fx/streak")
            m.capacity = 2560;
        if (id == "core:rune_stroke")
            m.capacity = 16384;
        if (id == "core:meadow_tuft" || id == "core:moor_sedge")
            m.capacity = 4096;
        const auto transparent = std::stable_partition(data.begin(), data.end(), [](const Vertex &vertex) {
            return vertex.opacity >= 1;
        });
        m.opaque = static_cast<int>(transparent - data.begin());
        const auto indexed = mesh_indexing ? index_mesh(data) : IndexedMesh{};
        const bool shared = !indexed.indices.empty() &&
            indexed.vertices.size() * sizeof(Vertex) + indexed.indices.size() * sizeof(std::uint32_t) <
                data.size() * sizeof(Vertex) * .95;
        const auto mesh = shared ? std::span<const Vertex>{indexed.vertices} : std::span<const Vertex>{data};
        gl::GenVertexArrays(1, &m.vao);
        gl::GenBuffers(1, &m.vertices);
        gl::GenBuffers(1, &m.instances);
        gl::BindVertexArray(m.vao);
        gl::BindBuffer(GL_ARRAY_BUFFER, m.vertices);
        gl::BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.size() * sizeof(Vertex)), mesh.data(),
                       GL_STATIC_DRAW);
        if (shared) {
            gl::GenBuffers(1, &m.indices);
            gl::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.indices);
            gl::BufferData(GL_ELEMENT_ARRAY_BUFFER,
                           static_cast<GLsizeiptr>(indexed.indices.size() * sizeof(std::uint32_t)),
                           indexed.indices.data(), GL_STATIC_DRAW);
        }
        m.count = static_cast<int>(data.size());
        const int sizes[] = {3, 3, 4, 1};
        const int offsets[] = {0, 12, 24, 40};
        for (int i = 0; i < 4; ++i) {
            gl::EnableVertexAttribArray(i);
            gl::VertexAttribPointer(i, sizes[i], GL_FLOAT, GL_FALSE, sizeof(Vertex),
                                    reinterpret_cast<void *>(static_cast<std::uintptr_t>(offsets[i])));
        }
        gl::EnableVertexAttribArray(11);
        gl::VertexAttribPointer(11, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                                reinterpret_cast<void *>(offsetof(Vertex, finish)));
        gl::EnableVertexAttribArray(12);
        gl::VertexAttribPointer(12, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                                reinterpret_cast<void *>(offsetof(Vertex, u)));
        gl::BindBuffer(GL_ARRAY_BUFFER, m.instances);
        // The maximum is an admission bound, not a reservation for every recipe.
        // Allocate GPU streaming storage when this model is actually submitted.
        m.pending.reserve(std::min<std::size_t>(m.capacity, 32));
        for (int i = 4; i < 11; ++i) {
            gl::EnableVertexAttribArray(i);
            gl::VertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, sizeof(Instance),
                                    reinterpret_cast<void *>(static_cast<std::uintptr_t>((i - 4) * 16)));
            gl::VertexAttribDivisor(i, 1);
        }
        gl::EnableVertexAttribArray(13);
        gl::VertexAttribPointer(13, 2, GL_FLOAT, GL_FALSE, sizeof(Instance),
                                reinterpret_cast<void *>(offsetof(Instance, frost)));
        gl::VertexAttribDivisor(13, 1);
        stats.mesh_bytes += mesh.size() * sizeof(Vertex) + (shared ? indexed.indices.size() * sizeof(std::uint32_t) : 0);
        stats.mesh_vertices += mesh.size();
        stats.mesh_indices += shared ? indexed.indices.size() : 0;
        stats.buffers += shared ? 3 : 2;
        if (recipe && data.size() >= 192) {
            std::size_t previous_size = data.size();
            for (unsigned level = 0; level < m.lod.size(); ++level) {
                auto reduced = evaluate_mesh(*recipe, level == 0 ? MeshDetail::Reduced : MeshDetail::Coarse);
                // Avoid a separate draw/resource tier without a useful reduction.
                if (reduced.empty() || reduced.size() * 10 >= previous_size * 9) continue;
                const auto key = "lod/" + std::to_string(level + 1) + '/' + id;
                add_model(key, std::move(reduced));
                m.lod[level] = &models.at(key);
                previous_size = m.lod[level]->count;
            }
        }
    }
    void add_corpse_models() {
        using B = RagdollBone;
        for (const auto &[id, unit] : catalog.units) {
            if (!unit.rigged || !unit.pose_art.empty() || weapon_style(unit, catalog.attacks.at(unit.attack)) == WeaponStyle::Siege ||
                corpse_models.contains(unit.appearance))
                continue;
            auto &names = corpse_models[unit.appearance];
            std::array<VisualRecipe, bone_index(B::RightUpperArm)> recipes;
            for (auto part : catalog.visuals.at(unit.appearance).parts) {
                const auto bone = ragdoll_mesh_bone(part.motion, part.center[1]);
                const auto pivot = ragdoll_pivot(bone);
                for (unsigned axis = 0; axis < pivot.size(); ++axis) {
                    part.center[axis] -= static_cast<float>(pivot[axis]);
                    part.end[axis] -= static_cast<float>(pivot[axis]);
                }
                part.motion = 0;
                recipes[bone_index(bone)].parts.push_back(part);
            }
            for (unsigned i = 0; i < recipes.size(); ++i)
                if (!recipes[i].parts.empty()) {
                    names[i] = "ragdoll/" + unit.appearance + "/" + std::to_string(i);
                    recipes[i].id = names[i];
                    add_model(names[i], evaluate_mesh(recipes[i]));
                }
        }
        const auto arm = catalog.visuals.find("core:rig_arm");
        if (arm == catalog.visuals.end())
            return;
        std::array<VisualRecipe, 2> halves;
        halves[0].id = upper_arm_model;
        halves[1].id = forearm_model;
        auto append = [&](PartRecipe part, unsigned side) {
            part.center[2] -= .5f * side;
            part.end[2] -= .5f * side;
            for (unsigned axis = 0; axis < 3; ++axis) {
                part.center[axis] *= 2;
                part.end[axis] *= 2;
                part.size[axis] *= 2;
            }
            halves[side].parts.push_back(part);
        };
        for (auto part : arm->second.parts) {
            if (part.primitive == Primitive::Beam && part.center[2] < .5f && part.end[2] > .5f) {
                auto upper = part;
                upper.end[2] = .5f;
                append(upper, 0);
                part.center[2] = .5f;
                append(part, 1);
            } else
                append(part, part.center[2] >= .5f ? 1 : 0);
        }
        for (const auto &recipe : halves)
            if (!recipe.parts.empty())
                add_model(recipe.id, evaluate_mesh(recipe));
    }
    bool put(std::string_view id, h3::Vec p, double yaw, double scale, std::array<float, 3> tint,
             const Camera &camera, double walk = 0, double moving = 0, double flash = 0, double attack = 0,
             double phase = 0, double role = 0, bool actor = false, double pitch = 0, bool airborne = false,
             const h3::Frame *source_frame = nullptr, bool frost = false, Model *prepared_model = nullptr,
             const std::array<double, 4> *camera_point = nullptr) {
        if (!prepared_model) {
            const auto it = models.find(id);
            if (it == models.end()) return false;
            prepared_model = &it->second;
        }
        auto &m = *prepared_model;
        if (m.pending.size() >= m.capacity)
            return false;
        Instance instance{};
        const auto f = source_frame ? *source_frame : terrain->space().frame(p, yaw);
        std::size_t at = 0;
        if (camera_point) {
            for (double coordinate : *camera_point)
                instance.data[at++] = static_cast<float>(coordinate);
        } else {
            for (float coordinate : local(p, camera))
                instance.data[at++] = coordinate;
        }
        for (auto axis : {f.east, f.up, f.north})
            for (float v : local(axis, camera))
                instance.data[at++] = v;
        for (float v : tint)
            instance.data[at++] = v;
        instance.data[at++] = static_cast<float>(flash);
        instance.data[at++] = static_cast<float>(walk);
        instance.data[at++] = static_cast<float>(moving);
        instance.data[at++] = static_cast<float>(attack);
        instance.data[at++] = static_cast<float>(scale);
        instance.data[at++] = static_cast<float>(phase);
        instance.data[at++] = static_cast<float>(role);
        instance.data[at++] = actor ? (airborne ? 2.f : 1.f) : 0.f;
        instance.data[at++] = static_cast<float>(pitch);
        instance.frost = frost ? 1.f : 0.f;
        instance.cloak = instance_cloak;
        m.pending.push_back(instance);
        return true;
    }
    void put_object(const WorldObject &object, std::array<float, 3> tint, const Camera &camera,
                    const std::array<double, 4> &center, double detail_scale = 1.,
                    unsigned *previous_lod = nullptr) {
        const auto found = models.find(object.base);
        if (found == models.end()) return;
        auto &full = found->second;
        auto *model = &full;
        unsigned level = 0;
        if (scenery_lod && lod_view && !object.kinematic && (full.lod[0] || full.lod[1]) &&
            std::ranges::find(light_sources, &object) == light_sources.end()) {
            const double scale = object.scale * detail_scale;
            std::array<double, 3> errors{0., std::numeric_limits<double>::infinity(),
                                          std::numeric_limits<double>::infinity()};
            const double error_scale = lod_view->pixel_error(center, full.radius * scale + .1, 1.);
            for (unsigned i = 0; i < full.lod.size(); ++i)
                if (const auto *tier = full.lod[i]) {
                    const double edge = tier->edge * scale;
                    errors[i + 1] = error_scale * edge * edge;
                }
            level = lod_view->select(errors, previous_lod ? *previous_lod : 0);
            if (level) model = full.lod[level - 1];
        }
        if (previous_lod) {
            stats.scenery_lod_switches += *previous_lod != level;
            *previous_lod = level;
        }
        const auto submitted = [&](bool accepted) {
            if (!accepted) return;
            ++stats.scenery_lod_instances[level];
            stats.scenery_triangles_full += full.count / 3;
            stats.scenery_triangles_submitted += model->count / 3;
        };
        const auto kind = object.ground_effect.type;
        const bool powerup = kind == GroundEffectType::Swiftness || kind == GroundEffectType::Renewal ||
                             kind == GroundEffectType::Fury;
        if (powerup && object.colliders.empty() && object.walk_surfaces.empty()) {
            // A shared observer treatment for collectible, non-solid fields.
            // Native contact, cooldown and effect positions remain unchanged.
            const double phase = (object.handle.ref & 31U) * .37;
            const auto &space = terrain->space();
            const auto p = space.offset(object.position, 0., .10 * std::sin(scene_time * 2.1 + phase), 0.);
            const auto frame = space.frame(p, object.yaw + scene_time * .80);
            submitted(put(object.base, p, object.yaw, object.scale * detail_scale, tint, camera,
                0, 0, 0, 0, 0, 0, false, 0, false, &frame, false, model));
            return;
        }
        const auto &frame = object_frame(object, terrain->space());
        submitted(put(object.base, object.position, object.yaw, object.scale * detail_scale, tint, camera, 0, 0, 0, 0,
            (object.handle.ref & 0xffffU) * .717, 0, false, 0,
            false, &frame, weather == Weather::Snow, model, &center));
    }
    void prepare_prop_bounds(const World &world) {
        if (prop_epoch == world.epoch())
            return;
        prop_epoch = world.epoch();
        prop_cells.clear();
        prop_bounds.clear();
        prop_bounds.reserve(world.objects().size());
        const auto &space = terrain->space();
        std::map<std::pair<int, int>, std::size_t> cells;
        for (const auto &prop : world.objects()) {
            const auto [east, north, height] = space.fermi(prop.position);
            const auto key = std::pair{static_cast<int>(std::floor(east / 28.)),
                                       static_cast<int>(std::floor(north / 28.))};
            const auto [cell, inserted] = cells.try_emplace(key, prop_cells.size());
            if (inserted)
                prop_cells.push_back({prop.position, 0, true});
            auto &bound = prop_cells[cell->second];
            const double visual = std::hypot(prop.radius, prop.height);
            const double radius = std::max(visual, prop.collision_bound) + 1.2;
            // Fermi cells organize the props. The enclosing sphere uses
            // ambient native distances, including relief and prop height.
            bound.reach = std::max(bound.reach, space.dist(bound.center, prop.position) + radius + .05);
            prop_bounds.push_back({cell->second, visual, std::sinh(radius / space.radius()) + 1e-7});
        }
        for (auto &cell : prop_cells)
            cell.reach = std::sinh(cell.reach / space.radius()) + 1e-7;
    }
    void prune_distant_poses(const World &world) {
        if (pose_epoch != world.epoch()) {
            distant_poses.clear();
            pose_epoch = world.epoch();
        }
        const auto tick = world.stats().ticks;
        if (pose_tick != tick) {
            std::erase_if(distant_poses, [&](const auto &entry) { return !world.inspect(entry.second.actor); });
            pose_tick = tick;
        }
    }
    const DistantPose &distant_pose(const World &world, const Actor &actor, const UnitDef &unit,
                                    const AttackDef &attack, WeaponStyle style, const MotionHistory &motion) {
        const auto [entry, inserted] = distant_poses.try_emplace(actor.handle.ref);
        auto &cached = entry->second;
        if (inserted || cached.tick != pose_tick || cached.actor != actor.handle ||
            cached.revision != actor.position_revision) {
            constexpr double sample_alpha = .5;
            const auto sample = motion.pose(world, actor.handle, sample_alpha);
            const auto &h = terrain->space();
            const auto frame = h.frame(sample->position, sample->yaw);
            const RigFrame rig{h, sample->position, frame};
            const auto art = motion.art(world, actor, style, sample->position, sample_alpha);
            cached = {actor.handle, actor.position_revision, pose_tick, sample->position, frame,
                      actor_rig_pose(rig, actor, unit, attack, art,
                                     std::max(0., world.time() - (1 - sample_alpha) * limits::step))};
        }
        return cached;
    }
    static Camera carry_pose_camera(const Camera &camera, const RigFrame &from, const DistantPose &to) {
        // Transform the observer between two native orthonormal frames so
        // the distant body's translation and heading still interpolate every
        // frame. Only the fine joint articulation is sampled at tick rate.
        const auto in_sample_frame = [&](h3::Vec v) {
            const auto &h = from.space;
            return to.position * -h.dot(from.origin, v) + to.frame.east * h.dot(from.axes.east, v) +
                   to.frame.up * h.dot(from.axes.up, v) + to.frame.north * h.dot(from.axes.north, v);
        };
        auto result = camera;
        result.position = in_sample_frame(camera.position);
        result.right = in_sample_frame(camera.right);
        result.up = in_sample_frame(camera.up);
        result.forward = in_sample_frame(camera.forward);
        return result;
    }
    void draw_batch(Model &m, bool transparent = false, bool retain = false) {
        const int first = transparent ? m.opaque : 0;
        const int count = transparent ? m.count - m.opaque : m.opaque;
        if (m.pending.empty() || count == 0)
            return;
        if (transparent) {
            const auto &space = terrain->space();
            const bool spherical = space.spherical(), flat = space.flat();
            std::stable_sort(m.pending.begin(), m.pending.end(), [spherical, flat](const Instance &a, const Instance &b) {
                if (flat)
                    return a.data[3] > b.data[3];
                return spherical ? a.data[0] < b.data[0] : a.data[0] > b.data[0];
            });
        }
        gl::BindVertexArray(m.vao);
        gl::BindBuffer(GL_ARRAY_BUFFER, m.instances);
        if (m.pending.size() > m.allocated) {
            const auto previous = m.allocated;
            m.allocated = std::min(m.capacity, std::max<std::size_t>({32, m.pending.size(), m.allocated * 2}));
            gl::BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(m.allocated * sizeof(Instance)), nullptr,
                           GL_STREAM_DRAW);
            stats.instance_bytes += (m.allocated - previous) * sizeof(Instance);
        }
        gl::BufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(m.pending.size() * sizeof(Instance)),
                          m.pending.data());
        if (m.indices)
            gl::DrawElementsInstanced(GL_TRIANGLES, count, GL_UNSIGNED_INT,
                reinterpret_cast<const void *>(static_cast<std::uintptr_t>(first) * sizeof(std::uint32_t)),
                static_cast<GLsizei>(m.pending.size()));
        else
            gl::DrawArraysInstanced(GL_TRIANGLES, first, count, static_cast<int>(m.pending.size()));
        ++stats.draw_calls;
        stats.triangles += count / 3 * static_cast<unsigned>(m.pending.size());
        if (!retain && (transparent || m.opaque == m.count))
            m.pending.clear();
    }
    void rig_piece(std::string_view mesh, h3::Vec point, const h3::Frame &frame, double scale,
                   std::array<float, 3> tint, const Camera &camera, double pitch = 0) {
        put(mesh, point, 0, scale, tint, camera, 0, 0, 0, 0, 0, 0, false, pitch, false, &frame);
    }
    void posed_piece(std::string_view id, const PartPose &pose, bool segment, std::array<float, 3> tint,
                     const Camera &camera, double flash = 0, double width = 1) {
        put(id, pose.position, 0, pose.scale, tint, camera, 0, 0, flash, 0, segment ? width / pose.scale : 0,
            segment ? 9 : 16, false, pose.pitch, false, &pose.frame);
    }
    void skeleton(const UnitDef &unit, const SkeletonPose &pose, std::array<float, 3> tint, const Camera &camera,
                  double flash, bool eye) {
        const auto &keys = joint_models.at(unit.pose_art);
        for (std::size_t i = eye ? static_cast<unsigned>(Bone::RightUpperArm) : 0; i < actor_bones.size(); ++i) {
            const auto &spec = actor_bones[i];
            const auto &key = keys[static_cast<unsigned>(spec.mesh)];
            if (!key.empty())
                posed_piece(key, pose.parts[i], spec.segment, tint, camera, flash);
        }
    }
    void riding_animal(const World &world, const Actor &actor, h3::Vec position, double yaw,
                       double time, const Camera &camera) {
        if (actor.mount.phase == MountPhase::Foot || !actor.mount.design)
            return;
        const auto &h = terrain->space();
        const auto &design = *actor.mount.design;
        const auto motion = mount_motion_pose(h, actor, time);
        if (motion.presence < .001)
            return;
        const auto root = mount_frame({h, position, h.frame(position, yaw)}, actor, time);
        const auto part = [&](MountPart slot, const PartPose &pose, bool segment = false) {
            const auto id = "mount/" + design.id + "/" + std::to_string(static_cast<unsigned>(slot));
            auto revealed = pose;
            revealed.position = h.exp(position, h.log(position, pose.position) * motion.presence);
            revealed.frame = h.transport_frame(pose.position, revealed.position, pose.frame);
            revealed.scale *= motion.presence;
            posed_piece(id, revealed, segment, {}, camera, actor.flash, segment ? motion.presence : 1.);
        };
        const auto tilt = [](h3::Frame axes, double pitch, double roll) {
            const auto up = axes.up * std::cos(pitch) + axes.north * std::sin(pitch);
            return h3::Frame{axes.east * std::cos(roll) - up * std::sin(roll),
                             up * std::cos(roll) + axes.east * std::sin(roll),
                             axes.north * std::cos(pitch) - axes.up * std::sin(pitch)};
        };
        const auto center = root.at(std::sin(motion.body_roll) * design.seat_y,
                                    motion.body_y + (1 - std::cos(motion.body_roll)) * design.seat_y, 0);
        const PartPose body{center, tilt(root.at(center), motion.body_pitch, motion.body_roll)};
        part(MountPart::Body, body);
        const auto head = body.point(h, {0, design.head[1], design.head[0]});
        part(MountPart::Head, {head, tilt(h.transport_frame(center, head, body.frame), motion.head_pitch, 0)});
        const auto tail = body.point(h, {0, design.body_y + .12, -design.body[2] * .91});
        const auto tail_frame = h.transport_frame(center, tail, body.frame);
        const auto cosine = std::cos(motion.tail_yaw), sine = std::sin(motion.tail_yaw);
        part(MountPart::Tail, {tail, {tail_frame.east * cosine - tail_frame.north * sine, tail_frame.up,
                                      tail_frame.north * cosine + tail_frame.east * sine}});
        const auto support = actor.airborne ? std::optional<AcousticFooting>{} : world.authored_footing(position);
        for (const auto &leg : motion.legs) {
            const auto hip = root.at(leg.hip[0], leg.hip[1], leg.hip[2]);
            auto foot = root.at(leg.foot[0], leg.foot[1], leg.foot[2]);
            if (!actor.airborne) {
                const auto desired = root.at(leg.foot[0], 0, leg.foot[2]);
                auto footing = world.authored_footing(desired);
                if (support)
                    for (const auto &sample : structure_support_samples(*support->object, h, desired))
                        if (sample.surface == support->surface)
                            footing = AcousticFooting{sample.point, support->material, support->object, sample.normal,
                                                        sample.surface};
                if (footing && std::abs(h.height(footing->point) - h.height(position)) < .65)
                    foot = h.offset(footing->point, 0, leg.foot[1], 0);
                else if (!terrain->ground_hole(desired) && std::abs(terrain->height(desired) - h.height(position)) < .65)
                    foot = h.lift(h.ground(desired), terrain->height(desired) + leg.foot[1]);
            }
            const auto pole = root.axes.east * leg.pole[0] + root.axes.up * leg.pole[1] + root.axes.north * leg.pole[2];
            const double natural_leg = design.body_y - .20;
            const auto knee = limb_hinge(root, hip, foot, pole, natural_leg * .52, natural_leg * .53);
            if (const auto pose = segment_pose(root, hip, knee))
                part(MountPart::UpperLeg, *pose, true);
            if (const auto pose = segment_pose(root, knee, foot))
                part(MountPart::LowerLeg, *pose, true);
            part(MountPart::Knee, {knee, root.at(knee)});
            part(MountPart::Foot, {foot, root.at(foot)});
        }
    }
    void posed_equipment(const ActorRigPose &pose, const SkeletonPose *override, std::array<float, 3> tint,
                         const Camera &camera) {
        const auto &h = terrain->space();
        for (const auto &item : pose.held()) {
            const auto p = override && item.mount != Bone::Count
                               ? joint_mount_pose(h, *override, bind_joint_mount(h, pose.skeleton, item)) : item.pose;
            if (p.scale > .001)
                posed_piece(item.visual, p, item.segment, item.tint.value_or(tint), camera, 0, item.width);
        }
    }
    void glint(h3::Vec point, double radius, double brightness, std::array<float, 3> tint, const Camera &camera) {
        const auto &h = terrain->space();
        if (brightness < .01 || radius < .004 || instance_cloak > 0 ||
            (h.spherical() && h.dot(camera.position, point) < -.999999))
            return;
        const auto face = h.transport_frame(camera.position, point, {camera.right, camera.forward, camera.up});
        put("fx/streak", point, 0, radius, tint, camera, 0, brightness, 0, 0, 0, 18, false, 0, false, &face);
    }
    void focus_charge(h3::Vec center, const h3::Frame &axes, double charge, double elapsed, double minimum,
                      const Camera &camera, Detail detail) {
        const auto &h = terrain->space();
        charge = std::clamp(charge, 0., 1.);
        const bool ready = elapsed + 1e-9 >= minimum;
        const auto color = ready ? std::array{static_cast<float>(.48 + .29 * charge),
                                              static_cast<float>(.74 - .18 * charge), 1.f} :
                                   std::array{.36f, .53f, .78f};
        const double radius = .10 + .12 * charge, phase = elapsed * (5. + 3. * charge);
        const int motes = ready ? (detail == Detail::Low ? 2 : 3) + static_cast<int>(charge * 3.) : 2;
        // Keep the native crystal and projectile silhouettes intact. Charge
        // adds small orbiting light, then a broken halo and a second orbit.
        glint(center, radius * 1.6, .68 + .22 * charge, color, camera);
        for (int i = 0; i < motes; ++i) {
            const double a = phase + i * 2 * std::numbers::pi / motes;
            const auto orbit = [&](double angle) {
                return h.exp(center, axes.east * (radius * std::cos(angle)) +
                                     axes.up * (radius * std::sin(angle)) +
                                     axes.north * (.32 * radius * std::sin(angle * 2. + phase)));
            };
            const auto spark = orbit(a);
            glint(spark, .046 + .061 * charge, .98, color, camera);
            streak(orbit(a-.43), spark, .021, .78, color, camera);
        }
        if (!ready)
            return;
        const int segments = detail == Detail::Low || charge < .26 ? 4 : 6;
        for (int i = 0; i < segments; ++i) {
            const double a = phase * .36 + i * 2 * std::numbers::pi / segments;
            const double b = a + std::numbers::pi / segments;
            const auto point = [&](double angle) {
                return h.exp(center, axes.east * (radius * 1.3 * std::cos(angle)) +
                                     axes.up * (radius * 1.3 * std::sin(angle)));
            };
            streak(point(a), point(b), .014 + .011 * charge, .86, color, camera, .21);
        }
        if (charge >= .76 && detail != Detail::Low)
            for (int i = 0; i < 3; ++i) {
                const double a = -phase * .5 + i * 2 * std::numbers::pi / 3;
                const double b = a + .6;
                const auto point = [&](double angle) {
                    return h.exp(center, axes.north * (radius * std::cos(angle)) +
                                         axes.up * (radius * std::sin(angle)));
                };
                streak(point(a), point(b), .022, .89, {.72f, .80f, 1.f}, camera, .31);
            }
    }
    void posed_focus_charge(const ActorRigPose &pose, const SkeletonPose *override, double charge, double elapsed,
                            double minimum, const Camera &camera, Detail detail) {
        const auto &h = terrain->space();
        for (const auto &item : pose.held()) {
            if (item.visual != "core:arcane_bolt")
                continue;
            const auto p = override && item.mount != Bone::Count
                ? joint_mount_pose(h, *override, bind_joint_mount(h, pose.skeleton, item)) : item.pose;
            focus_charge(p.position, p.frame, charge, elapsed, minimum, camera, detail);
            break;
        }
    }
    void posed_arrows(std::span<const ProjectileRemnant> arrows, Handle owner, const UnitDef &unit, const ActorRigPose &rig,
                      const SkeletonPose *replacement, const Camera &camera, bool eye) {
        const auto &h = terrain->space();
        for (const auto &remnant : arrows) {
            if (!remnant.attachment || remnant.attachment->owner != owner)
                continue;
            const auto &attached = *remnant.attachment;
            const double fade = std::clamp(remnant.life - remnant.age, 0., 1.);
            if (attached.part == ArrowPart::Shield) {
                const auto pieces = rig.held();
                const std::string_view id = unit.shield_visual.empty() ? std::string_view{"core:rig_shield"} : unit.shield_visual;
                const auto shield = std::find_if(pieces.begin(), pieces.end(), [id](const auto &item) {
                    return item.visual == id;
                });
                if (shield != pieces.end()) {
                    const auto p = replacement ? joint_mount_pose(h, *replacement, bind_joint_mount(h, rig.skeleton, *shield))
                                               : shield->pose;
                    draw_arrow(remnant.visual, attached_arrow_pose(h, attached, p), fade, camera);
                }
            } else if (const auto bound = bind_joint_arrow(attached.part, attached.tip, attached.tail);
                       bound && (!eye || bound->bone >= Bone::RightUpperArm))
                draw_arrow(remnant.visual, joint_arrow_pose(h, replacement ? *replacement : rig.skeleton, *bound), fade, camera);
        }
    }
    void draw_arrow(std::string_view visual, ProjectilePose tip, double scale, const Camera &camera) {
        const auto &h = terrain->space();
        const auto shaft = h.exp(tip.position, tip.direction * (-.48 * scale));
        const auto direction = h.transport(tip.position, shaft, tip.direction);
        const auto pose = projectile_angles(h, shaft, direction);
        put(visual, shaft, pose[0], scale, {.53f, .48f, .38f}, camera, 0, 0, 0, 0, 0, 0, false, pose[1]);
    }
    void rig_segment(std::string_view mesh, const RigFrame &rig, h3::Vec from, h3::Vec to,
                     std::array<float, 3> tint, const Camera &camera, double narrow = 1) {
        if (const auto piece = segment_pose(rig, from, to))
            put(mesh, from, 0, piece->scale, tint, camera, 0, 0, 0, 0, narrow, 9, false, 0, false, &piece->frame);
    }
    void equipment(const Actor &a, const UnitDef &def, const RigFrame &rig, double walk, double moving,
                   const Camera &camera, double lag, double time, bool first, bool detail, double yaw = 0,
                   std::span<const ProjectileRemnant> arrows = {}) {
        const auto &attack = catalog.attacks.at(def.attack);
        const auto style = weapon_style(def, attack);
        const auto tint = catalog.factions[a.faction].color;
        const double stride = std::sin(walk) * moving;
        const double elapsed = std::max(0., a.weapon.elapsed - lag);
        const double breath = .012 * std::sin(a.walk + a.handle.ref % 73);
        const auto draw_attached = [&](ArrowPart part, const PartPose &pose, double width = 1.) {
            for (const auto &remnant : arrows)
                if (remnant.attachment && remnant.attachment->owner == a.handle && remnant.attachment->part == part) {
                    auto attachment = *remnant.attachment;
                    attachment.tip[0] *= width;
                    attachment.tip[1] *= width;
                    attachment.tail[0] *= width;
                    attachment.tail[1] *= width;
                    const double fade = std::clamp(remnant.life - remnant.age, 0., 1.);
                    draw_arrow(remnant.visual, attached_arrow_pose(rig.space, attachment, pose), fade * .82, camera);
                }
        };
        const auto arms = !first && style != WeaponStyle::Siege
                              ? std::optional{world_arms(a, def, attack, rig, yaw, stride, elapsed, time)}
                              : std::nullopt;
        auto right = first ? rig.at(-.36, -.34 + breath, .68) : arms ? arms->right : h3::Vec{};
        auto left = first ? rig.at(.38, -.40 + breath, .58) : arms ? arms->left : h3::Vec{};
        if (style == WeaponStyle::Blade) {
            if (attack.mode == AttackMode::Melee) {
                const auto &h = rig.space;
                const auto feet = first ? h.offset(rig.origin, 0, -character_eye_height, 0) : rig.origin;
                const auto &action = a.weapon;
                const bool active = action.phase == WeaponPhase::Blade;
                const auto [grip, tip] = native_blade(h, feet, active ? action.yaw : yaw, action.pitch, elapsed,
                                                     action, attack.reach(a.values));
                const std::string_view weapon = attack.melee_visual.empty() ? std::string_view{"core:rig_sword"}
                                                                            : attack.melee_visual;
                if (first && !active) {
                    const auto ready_tip = rig.at(-.22, .16, 1.54);
                    rig_segment(weapon, rig, right, ready_tip, tint, camera);
                } else {
                    right = grip;
                    rig_segment(weapon, rig, grip, tip, tint, camera);
                }
            }
        } else if (style == WeaponStyle::Bow) {
            const bool drawing = a.weapon.phase == WeaponPhase::Draw;
            const double raw = drawing ? charge_fraction(elapsed, bow_draw_time) : 0.;
            const double snap = std::clamp(a.attack_flash / .30, 0., 1.);
            const auto bow = first ? bow_pose(rig, raw, snap, true) : *arms->bow;
            if (first)
                left = bow.grip;
            rig_piece("core:rig_bow", bow.grip, bow.limbs, bow.scale, tint, camera);
            rig_segment("core:rig_string", rig, bow.top, bow.nock, tint, camera);
            rig_segment("core:rig_string", rig, bow.bottom, bow.nock, tint, camera);
            if (drawing) {
                const auto nock_axes = rig.at(bow.nock);
                if (first)
                    right = rig.space.exp(bow.nock, nock_axes.east * -.085 + nock_axes.up * -.063);
                const auto shaft = rig.space.exp(bow.nock, nock_axes.north * .34);
                rig_piece("core:rig_arrow", shaft, rig.at(shaft), 1, tint, camera);
            } else if (first && snap > 0)
                right = rig.at(-.16 - .18 * snap, -.12 - .15 * (1 - snap), .96 - .16 * snap);
        } else if (style == WeaponStyle::Siege) {
            const bool loading = a.weapon.phase == WeaponPhase::Load;
            const bool fired = a.weapon.phase == WeaponPhase::Recover;
            const double pull = loading ? std::clamp(elapsed / siege_load_time, 0., 1.) : 0.;
            const double release = fired ? std::clamp(elapsed / siege_recovery_time, 0., 1.) : 1.;
            const double snap = fired ? std::sin(std::sqrt(release) * 3.141592654) : 0.;
            const double jolt = first && fired ? .22 * std::pow(1 - release, 3) : 0.;
            const double pitch = -.77 - pull * .82 + snap * 1.40;
            const auto pivot = first ? rig.at(-.74, -.76 + jolt * .22, 1.55 - jolt) : rig.at(0, .95, -.04);
            const auto axes = rig.at(pivot);
            const double scale = first ? 1.14 : 1.48;
            rig_piece("core:rig_siege_arm", pivot, axes, scale, tint, camera, pitch);
            if (loading) {
                const auto stone = rig.space.exp(pivot, axes.north * (std::cos(pitch) * scale * .9) +
                                                            axes.up * (.22 - std::sin(pitch) * scale * .9));
                rig_piece("core:effect", stone, rig.at(stone), .59, {.49f, .47f, .42f}, camera);
            }
            const auto winch = first ? rig.at(-.39, -.43 + jolt * .22, .94 - jolt) : rig.at(-.53, .70, -.45);
            rig_piece("core:rig_winch", winch, rig.at(winch), first ? .9 : 1., tint, camera, pull * 6.28);
            if (!first)
                return;
            right = rig.at(-.30, -.43 + .21 * std::cos(pull * 6.28) + jolt * .22,
                           .94 + .21 * std::sin(pull * 6.28) - jolt);
        } else {
            const bool heal = style == WeaponStyle::Staff;
            const bool charging = a.weapon.phase == WeaponPhase::Charge;
            const double lift = focus_lift(a, attack, elapsed);
            if (first)
                right = rig.at(-.36 + .19 * lift, -.44 + .30 * lift, .74 + .24 * lift);
            rig_piece(heal ? "core:rig_staff" : "core:rig_focus", right, rig.at(right),
                      first ? .72 : 1., tint, camera, .28 + lift * .49);
            if (charging) {
                const auto orb = first ? rig.at(-.16, -.07, 1.25) : rig.at(-.33, 1.64, .72);
                rig_piece("core:arcane_bolt", orb, rig.at(orb), .12 + .31 * magic_power(a, attack, elapsed),
                          {.58f, .65f, 1.f}, camera);
            }
        }
        if (def.has(Capability::Shield)) {
            const double raised = a.guard_raise * a.guard_raise * (3 - 2 * a.guard_raise);
            const double recoil = charge_fraction(a.shield_recoil_until - time, guard_impact_time);
            if (first) {
                const auto shield = rig.at(std::lerp(.69, .30, raised) + recoil * .06,
                                           std::lerp(-.64, -.42, raised) - recoil * .05,
                                           std::lerp(1.05, 1.16, raised) - recoil * .14);
                auto f = rig.at(shield);
                const double angle = .50 * (1 - raised);
                const h3::Frame axes{f.east * std::cos(angle) - f.north * std::sin(angle), f.up,
                                     f.east * std::sin(angle) + f.north * std::cos(angle)};
                const double pitch = .24 * (1 - raised);
                rig_piece("core:rig_shield", shield, axes, .82, tint, camera, pitch);
                draw_attached(ArrowPart::Shield, {shield, axes, .82, pitch});
                left = rig.at(std::lerp(.56, .30, raised) + recoil * .06,
                              std::lerp(-.58, -.44, raised) - recoil * .05,
                              std::lerp(.89, 1.09, raised) - recoil * .14);
            } else {
                const auto &shield = *arms->shield;
                rig_piece("core:rig_shield", shield.center, shield.frame, 1., tint, camera);
            }
        }
        if (detail) {
            const std::string_view arm = first ? "core:rig_fp_arm" : "core:rig_arm";
            const auto right_shoulder = first ? rig.at(-.48, -.74, .45) : rig.at(-.43, 1.53, -.02);
            const auto left_shoulder = first ? rig.at(.50, -.73, .45) : rig.at(.43, 1.53, -.02);
            rig_segment(arm, rig, right_shoulder, right, tint, camera, first ? .62 : 1.);
            rig_segment(arm, rig, left_shoulder, left, tint, camera, first ? .62 : 1.);
            if (!arrows.empty()) {
                if (const auto pose = segment_pose(rig, right_shoulder, right))
                    draw_attached(ArrowPart::RightArm, *pose, .62);
                if (const auto pose = segment_pose(rig, left_shoulder, left))
                    draw_attached(ArrowPart::LeftArm, *pose, .62);
            }
        }
    }
    void effect_segment(std::string_view visual, h3::Vec from, h3::Vec to, double value, double role,
                        double minimum_length, std::array<float, 3> tint, const Camera &camera, double opacity = 0.,
                        double tail = 0.) {
        const auto &h = terrain->space();
        const double length = h.dist(from, to);
        if (length < minimum_length)
            return;
        // The hyperboloid midpoint is the normalized sum. The difference
        // of its endpoints is tangent there and supplies the same bearing.
        const auto middle = !h.hyperbolic() ? h.interpolate(from, to, .5) :
            h3::normalize((from + to) * (.5 / h.cosine(length / (2 * h.radius()))));
        const auto direction = h.spherical() ? h.log(middle, to) : to - from;
        const auto basis = h.frame(middle);
        const double east = h.dot(direction, basis.east), north = h.dot(direction, basis.north);
        const double yaw = std::atan2(east, north);
        const double pitch = -std::atan2(h.dot(direction, basis.up), std::hypot(east, north));
        const double cosine = std::cos(yaw), sine = std::sin(yaw);
        const h3::Frame frame{basis.east * cosine - basis.north * sine, basis.up,
                              basis.east * sine + basis.north * cosine};
        put(visual, middle, yaw, length, tint, camera, tail, opacity, 0, 0, value, role, false, pitch,
            false, &frame);
    }
    void streak(h3::Vec from, h3::Vec to, double radius, double opacity, std::array<float, 3> tint, const Camera &camera,
                double tail = -1.) {
        effect_segment("fx/streak", from, to, radius, 17, .008, tint, camera, opacity, tail);
    }
    void healing_ray(h3::Vec from, h3::Vec to, double envelope, std::array<float, 3> tint,
                     const Camera &camera) {
        effect_segment("core:healing_wisp", from, to, envelope, 5, .01, tint, camera);
    }
    void light_stroke(h3::Vec from, h3::Vec to, double width, std::array<float, 3> tint, const Camera &camera) {
        effect_segment("core:rune_stroke", from, to, width, 11, .002, tint, camera);
    }
    void draw_runes(const World &world, const Camera &camera, double time) {
        const auto &h = terrain->space();
        const RuneGroundMesh ground{terrain_points, terrain_chart_points, terrain_surface_indices};
        const auto *glyph_recipe = catalog.visuals_content ? catalog.visuals_content->rune() : nullptr;
        if (!glyph_recipe) return;
        if (const auto &preview = world.rune_aim(); preview && preview->hit) {
            const auto site = preview->footing.value_or(RuneSite{terrain->surface(*preview->hit)});
            if (!preview_site || preview_site->support != site.support || preview_site->patch != site.patch ||
                preview_geometry != world.geometry_revision() || h.dist(preview_site->position, site.position) > .025) {
                preview_site = site;
                preview_geometry = world.geometry_revision();
                preview_strokes = rune_art(world, site, ground);
            }
            const auto rim = preview->fits ? glyph_recipe->preview_rim : glyph_recipe->invalid_rim;
            const auto glyph = preview->fits ? glyph_recipe->preview_glyph : glyph_recipe->invalid_glyph;
            for (const auto &line : preview_strokes)
                light_stroke(line.from, line.to, line.rim ? 1.25 : .64, line.rim ? rim : glyph, camera);
        } else
            preview_site.reset();
        const auto &runes = world.runes();
        std::erase_if(rune_drawings, [&](const auto &entry) {
            return std::none_of(runes.begin(), runes.end(), [&](const auto &rune) { return entry.first == rune.caster; });
        });
        for (const auto &rune : runes) {
            if (h.dist(camera.position, rune.site.position) > 52)
                continue;
            auto &drawing = rune_drawings[rune.caster];
            if (drawing.expires_at != rune.expires_at)
                drawing = {rune.expires_at, rune_art(world, rune.site, ground)};
            const double armed = std::clamp(1 - (rune.arms_at - time) / std::max(.001,combat_number(catalog,"rune.arm_time",.7)), 0., 1.);
            const double pulse = .5 + .5 * std::sin(time * 5.5 + (rune.caster & 15U));
            const double fade = std::clamp((rune.expires_at - time) / 1.5, .35, 1.);
            const auto rim = static_cast<std::size_t>(std::count_if(drawing.strokes.begin(), drawing.strokes.end(),
                                                                  [](const auto &line) { return line.rim; }));
            std::size_t index = 0;
            for (const auto &line : drawing.strokes) {
                const double traced = line.rim && armed < 1
                    ? std::clamp((armed - static_cast<double>(index++) / rim) * 10., 0., 1.) : armed;
                const double glow = std::lerp(.25, .86 + .14 * pulse, traced) * fade;
                const auto color = line.rim ? glyph_recipe->active_rim : glyph_recipe->active_glyph;
                const std::array<float, 3> tint{static_cast<float>(color[0] * glow),
                                               static_cast<float>(color[1] * glow), static_cast<float>(color[2] * glow)};
                light_stroke(line.from, line.to, std::lerp(.54, 1.0 + .10 * pulse, armed), tint, camera);
            }
            if (rim && armed >= 1) {
                for (int i = 0; i < 3; ++i) {
                    const double phase = time * .26 + i / 3.;
                    const double step = (phase - std::floor(phase)) * rim;
                    const auto &line = drawing.strokes[static_cast<std::size_t>(step) % rim];
                    const auto at = h.interpolate(line.from, line.to, step - std::floor(step));
                    const auto spark = h.offset(at, 0, .075 + .035 * std::sin(time * 9 + i * 2.1), 0);
                    put("core:effect", spark, 0, .12 * fade, {.70f, .74f, 1.f}, camera, 0, 0, 0, 0, 0, 4);
                }
            }
        }
    }
    void contact_burst(const VisualEffect &effect, double t, const Camera &camera, Detail detail) {
        const auto &h = terrain->space();
        const bool block = effect.kind == Feedback::Block;
        const bool scrape = effect.kind == Feedback::Scrape;
        const bool release = effect.kind == Feedback::Arrow;
        // A released shaft gets a quick feather of air, never the contact star.
        const double life = release ? .115 : effect.life;
        const double age = t * effect.life;
        if (age >= life)
            return;
        const double u = age / life;
        const auto &p = effect.position;
        const RigFrame hit{h, p, h.frame(p)};
        const double seed = std::sin(p.x * 19.31 + p.y * 9.17 + p.z * 13.6);
        const auto hot = block ? std::array{1.f, .83f, .38f} : scrape ? std::array{.91f, .83f, .62f} :
                         release ? std::array{.83f, .94f, 1.f} : std::array{1.f, .62f, .29f};
        const int count = (detail == Detail::Low ? 3 : detail == Detail::Medium ? 5 : 7) + (block ? 2 : 0);
        const double speed = block ? 4.1 : scrape ? 3.6 : release ? 2.6 : 2.35;
        for (int i = 0; i < count; ++i) {
            // Each fleck follows a fixed tangent-plane parabola. Sample the
            // preceding few milliseconds for a streak along its velocity.
            const double phase = i * 2.399963 + seed * 3.1;
            const double variation = .5 + .5 * std::sin(phase * 4.1);
            const double span = .56 + .44 * variation;
            if (u >= span)
                continue;
            const double fade = 1. - u / span;
            const auto at = [&](double s) {
                const double travel = speed * s * (.48 + .52 * variation);
                return hit.at(std::cos(phase) * travel,
                              travel * (.38 + .76 * std::sin(phase * 1.55)) - 4.9 * s * s,
                              std::sin(phase) * travel);
            };
            const auto head = at(age + .012);
            const auto tail = at(std::max(0., age - .024 * fade));
            streak(tail, head, (.014 + .021 * fade) * (block ? 1.28 : 1.), fade * (release ? .48 : .97), hot, camera);
            if (!release && i % 2 == 0 && detail != Detail::Low)
                put("core:effect", head, phase + age * 9, (.052 + .043 * variation) * fade,
                    hot, camera, 0, 0, 0, 0, 0, block ? 4 : 0);
        }
        if (release || age >= .093)
            return;
        const double flash = 1. - age / .093;
        const double extent = (block ? .48 : scrape ? .19 : .28) * (.58 + .42 * flash);
        // Glancing star clocked to actual contact. Transporting the camera
        // axes keeps its long axis legible looking steeply down at a shield.
        const auto axes = h.spherical() && h.dot(camera.position, p) < -.999999 ? hit.axes :
            h.transport_frame(camera.position, p, {camera.right, camera.up, camera.forward});
        for (int i = 0; i < 4; ++i) {
            const double angle = .31 + seed * .33 + i * std::numbers::pi * .5;
            const auto ray = axes.east * std::cos(angle) + axes.up * std::sin(angle);
            const auto edge = h.exp(p, ray * (extent * (i % 2 ? .53 : 1.)));
            streak(edge, p, .061 * flash, .93 * flash, hot, camera);
        }
        glint(p, (block ? .42 : .26) * flash, .98, hot, camera);
    }
    void combat_spark(const VisualEffect &effect, double t, const Camera &camera, Detail detail) {
        const auto &h = terrain->space();
        const auto base = h.frame(effect.position);
        // Tangent components of the endpoint difference give the same bearing
        // as log without asking for an undefined antipodal logarithm on S3.
        const auto toward = camera.position - effect.position;
        const double yaw = std::atan2(h.dot(toward, base.east), h.dot(toward, base.north));
        const RigFrame hit{h, effect.position, h.frame(effect.position, yaw)};
        const double fade = std::max(0., 1. - t);
        const bool magic = effect.kind == Feedback::Magic;
        const bool ward = effect.kind == Feedback::Ward;
        const bool heal = effect.kind == Feedback::Heal;
        const bool holy = effect.kind == Feedback::Radiance || effect.kind == Feedback::Aegis;
        const auto color = magic ? std::array{.57f, .72f, 1.f} :
                           ward ? std::array{1.f, .87f, .55f} :
                           heal ? std::array{.46f, 1.f, .62f} :
                           std::array{1.f, .85f, .39f};
        const double center_y = heal ? .55 + .7 * t : 0.;
        const double radius = .32 + (ward ? .5 : magic || holy ? .55 : .37) * t;
        const int count = detail == Detail::Low ? 4 : 6;
        for (int i = 0; i < count; ++i) {
            const double a = i * 2 * std::numbers::pi / count + (magic ? t : 0.);
            const double x = std::cos(a), y = std::sin(a);
            const auto inner = hit.at(x * radius * .60, center_y + y * radius * .60, 0);
            const auto outer = hit.at(x * radius, center_y + y * radius, 0);
            streak(inner, outer, (magic || ward || holy ? .067 : .045) * fade, fade, color, camera);
            if (heal || magic || holy)
                glint(outer, (.15 - .07 * t), fade, color, camera);
        }
        glint(hit.at(0, center_y, 0), (magic || holy ? .65 : .47) * fade, fade, color, camera);
    }
    // Shapes resolve through immutable pack recipes. Native event anchors,
    // visibility, supported draping and retained GPU budgets stay here.
    void spell_effect(const World &world, const VisualEffect &effect, const SpellVisualRecipe &recipe,
                      const Camera &camera, Detail detail) {
        const auto &h = terrain->space();
        const double age = std::max(0.,effect.age), life = std::max(.01,effect.life);
        const double t = std::clamp(age/life,0.,1.);
        const double fade = std::min(1.,age/.08+.35)*std::min(1.,(life-age)/.18);
        const VisualClock clock{t,age,std::clamp(effect.ability_radius,0.,12.),0,
                                effect.ability_stage == AbilityStage::Impact ? 1. : 0.,detail == Detail::Low ? 1. : 0.,
                                combat_number(catalog,"rune.blast_radius",4.),combat_number(catalog,"rune.trigger_radius",3.)};
        const RigFrame local{h,effect.position,h.frame(effect.position)};
        const auto base_frame = h.frame(effect.position);
        const auto to_camera = camera.position-effect.position;
        const double yaw = std::atan2(h.dot(to_camera,base_frame.east),h.dot(to_camera,base_frame.north));
        const RigFrame facing{h,effect.position,h.frame(effect.position,yaw)};
        const auto point = [&](const SpellDraw &draw, const std::array<double,3> &p) {
            if (draw.ground) {
                const auto base = h.ground(effect.position);
                return h.lift(h.offset(base,p[0],0,p[2]),h.height(effect.position)+p[1]);
            }
            return (draw.facing ? facing : local).at(p[0],p[1],p[2]);
        };
        for (const auto &draw : sample_spell_art(recipe,clock,fade)) {
            if (draw.kind == VisualOpKind::Stroke) {
                const auto to = point(draw,draw.b);
                const auto from = draw.tail_fraction > 0 ? h.interpolate(effect.position,to,draw.tail_fraction) : point(draw,draw.a);
                effect_segment(draw.visual.empty() ? "core:rune_stroke" : draw.visual,from,to,
                               draw.width,11,.002,draw.color,camera);
            } else if (draw.kind == VisualOpKind::Particle) {
                put(draw.visual.empty() ? "core:effect" : draw.visual,point(draw,draw.a),draw.rotation,draw.size,draw.color,camera,0,0,0,0,0,4);
            } else if (draw.kind == VisualOpKind::Link && effect.origin && draw.width > 0) {
                const auto from = h.offset(*effect.origin,0,draw.a[1],0), to = point(draw,draw.b);
                const double distance = h.dist(from,to);
                if (distance < .08 || distance > 40. ||
                    (h.spherical() && distance >= h.radius()*(std::numbers::pi-1e-5)) || !world.visible_at(from,to)) continue;
                auto last = from;
                for (int i=1;i<=draw.sides;++i) {
                    const auto next = h.interpolate(from,to,static_cast<double>(i)/draw.sides);
                    const auto mesh = draw.visual.empty() ? std::string_view{"core:rune_stroke"} : draw.visual;
                    effect_segment(mesh,last,next,draw.width,mesh == "core:healing_wisp" ? 5 : 11,.002,draw.color,camera);
                    last = next;
                }
            } else if (draw.kind == VisualOpKind::Surface) {
                RuneSite site{effect.position};
                if (const auto support = world.authored_footing(effect.position); support && support->object) {
                    site.support = support->object->handle; site.patch = support->surface;
                }
                const auto base = h.ground(effect.position); const auto frame = h.frame(base);
                const auto sample = [&](double x,double z) -> std::optional<h3::Vec> {
                    const auto ground = h.exp(base,frame.east*x+frame.north*z);
                    if (const auto footing = world.rune_footing(site,ground))
                        return h.lift(h.ground(*footing),h.height(*footing)+.10);
                    return std::nullopt;
                };
                const auto center = sample(0,0);
                auto previous = sample(draw.radius,0);
                for (int i=0;i<draw.sides;++i) {
                    constexpr double turn = 2*std::numbers::pi;
                    const double a = turn*i/draw.sides,b = turn*(i+1)/draw.sides;
                    const auto p = previous,q = sample(draw.radius*std::cos(b),draw.radius*std::sin(b)); previous = q;
                    if (p && q && h.dist(*p,*q) < draw.radius*turn/draw.sides*2.+.5)
                        light_stroke(*p,*q,draw.width,draw.color,camera);
                    if (draw.spokes && p && center && i % std::max(1,draw.sides/draw.spokes) == 0) {
                        const auto mid = sample(draw.radius*.46*std::cos(a),draw.radius*.46*std::sin(a));
                        const auto inner = sample(draw.radius*.16*std::cos(a),draw.radius*.16*std::sin(a));
                        if (mid && inner) light_stroke(*inner,*mid,draw.width*.7,draw.color,camera);
                        const auto spark = draw.spark_rim ? p : mid;
                        if (spark) {
                            // Surface sparkle phase reads the native segment index.
                            auto phase = clock; phase.index = i;
                            const double rise = draw.spark_expression ? std::clamp(evaluate_visual_scalar(*draw.spark_expression,phase),-4.,4.) : 0;
                            put("core:effect",h.offset(*spark,0,rise,0),0,.16*(recipe.envelope ? fade : 1.),draw.spark_color,camera,0,0,0,0,0,4);
                        }
                    }
                }
            }
        }
    }
    void draw_aegis(const World &world, const Camera &camera, const MotionHistory *motion,
                    double alpha, double time, Handle hidden, const OpenFrustum *frustum, int viewer_team) {
        const auto &h = terrain->space();
        const auto visible = [&](h3::Vec feet) {
            return !frustum || frustum->intersects(camera.coordinates(feet), 4.5 / h.radius());
        };
        const auto rendered = [&](const Actor &actor) {
            if (motion)
                if (const auto pose = motion->pose(world, actor.handle, alpha))
                    return *pose;
            return MotionPose{actor.position, actor.yaw, actor.walk};
        };
        const auto strokes = [&](std::string_view id,const RigFrame &frame,float strength) {
            const auto *recipe = catalog.visuals_content ? catalog.visuals_content->effect(id,AbilityKind::None,AbilityStage::Cast) : nullptr;
            if (!recipe) return;
            for (const auto &draw : sample_spell_art(*recipe,{},1)) if (draw.kind==VisualOpKind::Stroke) {
                const auto &a=draw.a,&b=draw.b;
                const std::array<float,3> tint{draw.color[0]*strength,draw.color[1]*strength,draw.color[2]*strength};
                light_stroke(frame.at(a[0],a[1],a[2]),frame.at(b[0],b[1],b[2]),draw.width,tint,camera);
            }
        };
        for (auto handle : world.actors()) {
            const auto *keeper = world.inspect(handle);
            if (!keeper || !keeper->aegis || keeper->aegis->until <= world.time() ||
                h.dist(keeper->position, camera.position) > 48 ||
                !world.visible_to_player(*keeper, viewer_team, camera.spectator))
                continue;
            const float strength = static_cast<float>(.62 + .38 * keeper->aegis->health / std::max(.001,combat_number(catalog,"aegis.health",52.)));
            if (handle != hidden && visible(keeper->position)) {
                const auto pose = rendered(*keeper);
                const auto shield = shield_pose(h, *keeper, pose.position, pose.yaw, time);
                const RigFrame frame{h, shield.center, shield.frame};
                strokes("core:aegis_shield",frame,strength);
            }
            for (auto guarded : keeper->aegis->allies) {
                const auto *ally = world.inspect(guarded);
                if (!ally || guarded == hidden || !visible(ally->position) ||
                    !world.visible_to_player(*ally, viewer_team, camera.spectator))
                    continue;
                const auto pose = rendered(*ally);
                const double yaw = h.transport_yaw(keeper->position, pose.position, keeper->yaw);
                const RigFrame frame{h, pose.position, h.frame(pose.position, yaw)};
                strokes("core:aegis_ally",frame,strength);
            }
        }
    }
};
Renderer::Renderer(const Catalog &catalog, const Terrain &terrain, bool cpu_terrain_rebase,
                   std::span<const PropPlacement> props, const std::function<void()> &loading)
    : impl_(std::make_unique<Impl>(catalog)) {
    gl::load();
    auto &r = *impl_;
    gl::GenQueries(static_cast<GLsizei>(r.gpu_queries.size()), r.gpu_queries.data());
    r.stats.gpu = reinterpret_cast<const char *>(glGetString(GL_RENDERER));
    r.stats.version = reinterpret_cast<const char *>(glGetString(GL_VERSION));
    r.mesh_program = surface_program(mesh_vs, fragment);
    r.eye_window = gl::GetUniformLocation(r.mesh_program, "uEyeWindow");
    if (!cpu_terrain_rebase && SDL_GL_ExtensionSupported("GL_ARB_gpu_shader_fp64")) {
        r.uniform4dv = reinterpret_cast<PFNGLUNIFORM4DVPROC>(SDL_GL_GetProcAddress("glUniform4dv"));
        if (r.uniform4dv)
            try {
                r.terrain_program = surface_program(terrain_fp64_vs, landscape_fragment_glsl, landscape_vertex_glsl);
                r.stats.gpu_terrain_rebase = true;
                r.stats.terrain_rebase_note = "Native split-coordinate FP64 rebase on GPU";
            } catch (const std::exception &error) {
                r.stats.terrain_rebase_note =
                    std::string("CPU fallback after FP64 shader rejection: ") + error.what();
            }
    }
    if (!r.terrain_program) {
        r.terrain_program = surface_program(terrain_vs, landscape_fragment_glsl, landscape_vertex_glsl);
        if (r.stats.terrain_rebase_note.empty())
            r.stats.terrain_rebase_note =
                cpu_terrain_rebase ? "CPU double rebase requested" : "CPU double rebase; FP64 unavailable";
    }
    r.mesh_uniforms = uniform_locations(r.mesh_program);
    r.terrain_uniforms = uniform_locations(r.terrain_program);
    r.ground_grass = gl::GetUniformLocation(r.terrain_program, "uGrassColor");
    r.ground_road = gl::GetUniformLocation(r.terrain_program, "uRoadColor");
    r.ground_water = gl::GetUniformLocation(r.terrain_program, "uWaterColor");
    r.ground_settings = gl::GetUniformLocation(r.terrain_program, "uLandscape");
    r.ground_water_start = gl::GetUniformLocation(r.terrain_program, "uWaterStart");
    r.ground_hydrology = gl::GetUniformLocation(r.terrain_program, "uHydrology");
    r.ground_scale = gl::GetUniformLocation(r.terrain_program, "uFeatureScale");
    r.ground_authored = gl::GetUniformLocation(r.terrain_program, "uAuthoredGround");
    r.ground_suspended = gl::GetUniformLocation(r.terrain_program, "uSuspendedLand");
    r.ground_cut = gl::GetUniformLocation(r.terrain_program, "uTerrainCut");
    r.ground_grass_blades = gl::GetUniformLocation(r.terrain_program, "uGrassBlades");
    r.ground_trail_mapping = gl::GetUniformLocation(r.terrain_program, "uTrailMapping");
    gl::UseProgram(r.terrain_program);
    gl::Uniform1i(gl::GetUniformLocation(r.terrain_program, "uTrailMask"), 0);
    if (r.stats.gpu_terrain_rebase) {
        int i = 0;
        for (const char *name : {"uEye", "uRight", "uUp", "uForward"})
            r.terrain_uniforms.camera[i++] = gl::GetUniformLocation(r.terrain_program, name);
    }
    for (const auto &[id, unit] : catalog.units) {
        (void)id;
        if (!unit.pose_art.empty())
            r.joint_models.try_emplace(unit.pose_art);
    }
    r.add_model("fx/streak", combat_art::streak_mesh());
    std::unordered_set<std::string_view> scenery_models;
    for (const auto &placement : props) scenery_models.insert(placement.visual);
    for (const auto &[id, recipe] : catalog.visuals) {
        const auto entry = r.joint_models.find(id);
        if (entry == r.joint_models.end()) {
            const bool staged = std::any_of(recipe.parts.begin(), recipe.parts.end(), [](const auto &part) {
                return part.joint != ArtJoint::Root;
            });
            if (!staged)
                r.add_model(id, evaluate_mesh(recipe),
                    !terrain.space().spherical() && (props.empty() || scenery_models.contains(id)) ? &recipe : nullptr);
            continue;
        }
        std::array<VisualRecipe, static_cast<unsigned>(ArtJoint::Count)> groups{};
        for (const auto &part : recipe.parts)
            groups[static_cast<unsigned>(part.joint)].parts.push_back(part);
        std::size_t vertices = 0;
        for (std::size_t i = 0; i < groups.size(); ++i) {
            if (groups[i].parts.empty())
                continue;
            groups[i].id = id + '/' + std::to_string(i);
            auto mesh = evaluate_mesh(groups[i]);
            vertices += mesh.size();
            if (vertices > 120000)
                throw std::runtime_error(id + ": posed mesh vertex budget exceeded");
            entry->second[i] = groups[i].id;
            r.add_model(groups[i].id, std::move(mesh));
        }
    }
    r.add_corpse_models();
    for (const auto &[id, mount] : catalog.mounts) {
        (void)id;
        for (const auto &recipe : mount_recipes(mount))
            r.add_model(recipe.id, evaluate_mesh(recipe));
    }
    r.stats.models = static_cast<unsigned>(r.models.size());
    r.stats.buffers += 3;
    r.stats.mesh_indexing_enabled = r.mesh_indexing;
    r.stats.textures = 1;
    set_terrain(terrain, props, loading);
}
Renderer::~Renderer() = default;
void Renderer::set_weather(Weather weather) {
    impl_->weather = weather;
}
void Renderer::set_terrain_cut(std::optional<double> normal_height) {
    impl_->terrain_cut = normal_height ? static_cast<float>(*normal_height) : 1000000.f;
}
void Renderer::set_terrain(const Terrain &terrain, std::span<const PropPlacement> props,
                           const std::function<void()> &loading) {
    auto &r = *impl_;
    const int atlas_size = terrain.recipe().layout && terrain.recipe().layout->strip ? 1024 : 256;
    GLint max_texture_size = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture_size);
    // Pure CPU preparation can run separately while the application keeps its
    // loading screen alive. OpenGL creation and publication stay on this thread.
    auto preparation = std::async(loading ? std::launch::async : std::launch::deferred, [&] {
        LandscapeEvaluation scope(terrain.recipe().layout ? terrain.recipe().layout->landscape_content
                                                          : r.catalog.landscape_content);
        auto pixels = make_terrain_atlas(terrain, atlas_size);
        auto mask = make_terrain_mask(terrain, max_texture_size, r.catalog, props);
        auto mesh = make_landscape(terrain, &mask);
        return std::tuple{std::move(pixels), std::move(mask), std::move(mesh)};
    });
    while (preparation.wait_for(std::chrono::milliseconds(50)) == std::future_status::timeout) {
        loading();
        ++r.stats.loading_frames;
    }
    auto [pixels, mask, mesh] = preparation.get();
    // Keep index and vertex order intact. Only large H3 meshes are split into
    // consecutive observer ranges; simulation and rune surfaces stay whole.
    r.stats.terrain_chunk_triangles = terrain_chunk_size();
    auto ground_chunks = r.ground_culling && terrain.space().hyperbolic() && mesh.indices.size() >= 4096 * 3 * 8
                             ? terrain_chunks(mesh.points, mesh.indices, r.stats.terrain_chunk_triangles)
                             : std::vector<TerrainChunk>{};
    std::vector<std::array<double, 2>> terrain_chart_points;
    terrain_chart_points.reserve(mesh.water_start);
    for (const auto point : std::span(mesh.points).first(mesh.water_start))
        terrain_chart_points.push_back(terrain.space().chart(point));
    const bool fp64 = r.stats.gpu_terrain_rebase;
    std::vector<GlobalTerrainVertex> data(fp64 ? mesh.points.size() : 0);
    std::vector<std::array<float, 4>> relative(fp64 ? 0 : mesh.points.size());
    for (std::size_t i = 0; i < data.size(); ++i) {
        const auto p = mesh.points[i];
        const std::array coordinates{p.t, p.x, p.y, p.z};
        for (int axis = 0; axis < 4; ++axis) {
            data[i].high[axis] = static_cast<float>(coordinates[axis]);
            data[i].low[axis] = static_cast<float>(coordinates[axis] - static_cast<double>(data[i].high[axis]));
        }
    }

    // A rejected replacement leaves the previous terrain, GPU buffers and
    // atlas available to the current world.
    auto next = std::make_unique<GroundBuffers>();
    gl::GenVertexArrays(1, &next->vao);
    gl::GenBuffers(1, &next->vertices);
    gl::GenBuffers(1, &next->materials);
    gl::GenBuffers(1, &next->indices);
    gl::BindVertexArray(next->vao);
    gl::BindBuffer(GL_ARRAY_BUFFER, next->vertices);
    if (fp64)
        gl::BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.size() * sizeof(GlobalTerrainVertex)),
                       data.data(), GL_STATIC_DRAW);
    else
        gl::BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(relative.size() * sizeof(relative.front())),
                       nullptr, GL_STREAM_DRAW);
    gl::EnableVertexAttribArray(0);
    gl::VertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE,
                            fp64 ? sizeof(GlobalTerrainVertex) : sizeof(relative.front()), nullptr);
    if (fp64) {
        gl::EnableVertexAttribArray(1);
        gl::VertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(GlobalTerrainVertex),
                                reinterpret_cast<void *>(offsetof(GlobalTerrainVertex, low)));
    }
    gl::BindBuffer(GL_ARRAY_BUFFER, next->materials);
    gl::BufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.materials.size() * sizeof(GroundMaterial)),
                   mesh.materials.data(), GL_STATIC_DRAW);
    gl::EnableVertexAttribArray(2);
    gl::VertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(GroundMaterial), nullptr);
    gl::EnableVertexAttribArray(3);
    gl::VertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(GroundMaterial),
                            reinterpret_cast<void *>(offsetof(GroundMaterial, surface)));
    gl::EnableVertexAttribArray(4);
    gl::VertexAttribPointer(4, 3, GL_FLOAT, GL_FALSE, sizeof(GroundMaterial),
                            reinterpret_cast<void *>(offsetof(GroundMaterial, gate)));
    gl::EnableVertexAttribArray(5);
    gl::VertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(GroundMaterial),
                            reinterpret_cast<void *>(offsetof(GroundMaterial, regional)));
    gl::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, next->indices);
    gl::BufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(mesh.indices.size() * sizeof(std::uint32_t)),
                   mesh.indices.data(), GL_STATIC_DRAW);
    gl::BindVertexArray(0);
    gl::ActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &next->atlas);
    glBindTexture(GL_TEXTURE_2D, next->atlas);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, atlas_size, atlas_size, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    if (!mask.texels.empty()) {
        next->trail_mapping = mask.mapping;
        glGenTextures(1, &next->trail);
        glBindTexture(GL_TEXTURE_2D, next->trail);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        GLint unpack_alignment = 4;
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpack_alignment);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, mask.width, mask.height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     mask.texels.data());
        glPixelStorei(GL_UNPACK_ALIGNMENT, unpack_alignment);
        gl::GenerateMipmap(GL_TEXTURE_2D);
    }
    glBindTexture(GL_TEXTURE_2D, 0);
    if (const auto error = glGetError(); error != GL_NO_ERROR)
        throw std::runtime_error("OpenGL terrain upload error " + std::to_string(error));

    r.ground = std::move(next);
    r.terrain = &terrain;
    r.terrain_points = std::move(mesh.points);
    r.terrain_chart_points = std::move(terrain_chart_points);
    r.terrain_relative = std::move(relative);
    r.understory = std::move(mesh.plants);
    r.grass = std::move(mesh.grass);
    r.stats.grass_tufts = 0;
    for (const auto &patch : r.grass)
        r.stats.grass_tufts += static_cast<unsigned>(patch.tufts.size());
    r.water_start = static_cast<float>(mesh.water_start);
    r.ground_index_count = static_cast<GLsizei>(mesh.indices.size());
    r.ground_chunks = std::move(ground_chunks);
    r.ground_clip.reset();
    r.ground_counts.clear();
    r.ground_offsets.clear();
    r.ground_counts.reserve(r.ground_chunks.size());
    r.ground_offsets.reserve(r.ground_chunks.size());
    mesh.indices.resize(mesh.surface_index_count);
    r.terrain_surface_indices = std::move(mesh.indices);
    r.terrain_rebased = false;
    r.rune_drawings.clear();
    r.preview_site.reset();
    r.lamps.clear();
    r.lamp_epoch = 0;
    r.prop_epoch = 0;
    r.distant_poses.clear();
    r.pose_epoch = 0;
    for (auto &rig : r.settled_rigs)
        rig.corpse = 0;
    if (fp64)
        ++r.stats.terrain_uploads;
}
void Renderer::draw(const World &world, const Camera &camera, int width, int height, const SceneQuality &quality,
                    Handle hidden, const MotionHistory *motion, double alpha, bool first_person_equipment,
                    std::span<const ActorPoseOverride> poses, int viewer_team,
                    std::span<const SceneVisual> scene_visuals) {
    alpha = std::isfinite(alpha) ? std::clamp(alpha, 0.0, 1.0) : 1;
    const double lag = motion ? (1 - alpha) * limits::step : 0;
    auto &r = *impl_;
    if (const auto *spectator = world.inspect(camera.spectator))
        viewer_team = spectator->faction;
    else if (viewer_team < 0)
        viewer_team = world.player_view_faction();
    const auto actor_visible = [&](const Actor &actor) {
        return world.visible_to_player(actor, viewer_team, camera.spectator);
    };
    const auto visible_handle = [&](Handle handle) {
        const auto *actor = world.inspect(handle);
        return !actor || actor_visible(*actor);
    };
    const auto cloak = [&](const Actor &actor) {
        if (actor.sneak_changed_at < 0)
            return 0.f;
        const float amount = viewer_team >= 0 && world.relation(viewer_team, actor.faction) == -1 ? .73f : .55f;
        const float fraction = static_cast<float>(charge_fraction(world.time() - actor.sneak_changed_at, .23));
        return amount * (actor.sneaking ? .45f + .55f * fraction : 1.f - fraction);
    };
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    auto phase = start;
    const auto measure = [&](double &result) {
        const auto now = Clock::now();
        result = std::chrono::duration<double, std::milli>(now - phase).count();
        phase = now;
    };
    r.stats.draw_calls = 0;
    r.stats.triangles = 0;
    r.stats.visible_actors = 0;
    r.stats.visible_grass_tufts = 0;
    r.stats.simplified_actors = 0;
    r.stats.scenery_lod_instances = {};
    r.stats.scenery_triangles_full = r.stats.scenery_triangles_submitted = r.stats.scenery_lod_switches = 0;
    r.stats.scenery_lod_enabled = r.scenery_lod;
    r.stats.precipitation_triangles = 0;
    const int percent = std::clamp(quality.resolution_percent, 50, 100);
    const int scene_width = std::max(1, static_cast<int>(std::lround(width * (percent / 100.))));
    const int scene_height = std::max(1, static_cast<int>(std::lround(height * (percent / 100.))));
    // Clear full attachments and resolve the entire drawable before the UI.
    glDisable(GL_SCISSOR_TEST);
    const bool water_effect = r.water_screen.observe(world, camera, quality);
    if (percent == 100 && !water_effect)
        r.scene_target.reset();
    const bool scaled = (percent < 100 || water_effect) && r.scene_target.bind(scene_width, scene_height);
    r.stats.scene_width = scaled ? scene_width : width;
    r.stats.scene_height = scaled ? scene_height : height;
    r.lod_view.emplace(camera, r.stats.scene_height, quality.scenery);
    if (r.lod_epoch != world.epoch() || r.object_lods.size() != world.objects().size()) {
        r.lod_epoch = world.epoch();
        r.object_lods.assign(world.objects().size(), 0);
    }
    r.begin_gpu();
    glViewport(0, 0, r.stats.scene_width, r.stats.scene_height);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    const auto &recipe = r.terrain->recipe();
    const auto sky = recipe.fog_density > 0 ? recipe.fog_color : std::array{.62f, .75f, .80f};
    glClearColor(sky[0], sky[1], sky[2], 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const double time = std::max(0., world.time() - lag);
    r.scene_lighting(world, camera, time);
    if (!r.stats.gpu_terrain_rebase && (!r.terrain_rebased || !same_basis(r.terrain_camera, camera))) {
        // Preserve double-precision native rebasing, once per unique point.
        // Fixed-step follow cameras and stationary views can retain the exact
        // uploaded terrain between updates; projection uniforms remain live.
        for (std::size_t i = 0; i < r.terrain_points.size(); ++i)
            r.terrain_relative[i] = local(r.terrain_points[i], camera);
        gl::BindBuffer(GL_ARRAY_BUFFER, r.ground->vertices);
        gl::BufferSubData(GL_ARRAY_BUFFER, 0,
                          static_cast<GLsizeiptr>(r.terrain_relative.size() * sizeof(std::array<float, 4>)),
                          r.terrain_relative.data());
        r.terrain_camera = camera;
        r.terrain_rebased = true;
        ++r.stats.terrain_rebases;
        ++r.stats.terrain_uploads;
        ++r.stats.terrain_camera_updates;
    }
    r.uniforms(r.terrain_program, camera, quality.scenery);
    if (r.stats.gpu_terrain_rebase && (!r.terrain_rebased || !same_basis(r.terrain_camera, camera))) {
        int i = 0;
        for (const auto vector : {camera.position, camera.right, camera.up, camera.forward}) {
            const std::array<double, 4> value{vector.t, vector.x, vector.y, vector.z};
            r.uniform4dv(r.terrain_uniforms.camera[i++], 1, value.data());
        }
        r.terrain_camera = camera;
        r.terrain_rebased = true;
        ++r.stats.terrain_camera_updates;
    }
    if (r.ground->trail) {
        gl::ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, r.ground->trail);
    }
    gl::BindVertexArray(r.ground->vao);
    r.stats.terrain_triangles_total = static_cast<unsigned>(r.ground_index_count / 3);
    r.stats.terrain_triangles_submitted = r.stats.terrain_triangles_total;
    r.stats.terrain_draw_ranges = r.ground_index_count ? 1 : 0;
    if (r.ground_chunks.empty()) {
        glDrawElements(GL_TRIANGLES, r.ground_index_count, GL_UNSIGNED_INT, nullptr);
    } else {
        const TerrainClip clip(camera);
        auto &counts = r.ground_counts;
        auto &offsets = r.ground_offsets;
        if (!r.ground_visibility_cache || !r.ground_clip || *r.ground_clip != clip) {
            counts.clear();
            offsets.clear();
            std::size_t submitted = 0, previous_end = 0;
            for (const auto &chunk : r.ground_chunks) {
                if (!clip.visible(chunk)) continue;
                if (!counts.empty() && previous_end == chunk.first)
                    counts.back() += static_cast<GLsizei>(chunk.count);
                else {
                    counts.push_back(static_cast<GLsizei>(chunk.count));
                    offsets.push_back(reinterpret_cast<const void *>(chunk.first * sizeof(std::uint32_t)));
                }
                previous_end = chunk.first + chunk.count;
                submitted += chunk.count;
            }
            r.ground_visible_triangles = static_cast<unsigned>(submitted / 3);
            r.ground_clip = clip;
            ++r.stats.terrain_visibility_updates;
        }
        r.stats.terrain_triangles_submitted = r.ground_visible_triangles;
        r.stats.terrain_draw_ranges = static_cast<unsigned>(counts.size());
        if (counts.size() == 1)
            glDrawElements(GL_TRIANGLES, counts.front(), GL_UNSIGNED_INT, offsets.front());
        else if (!counts.empty())
            gl::MultiDrawElements(GL_TRIANGLES, counts.data(), GL_UNSIGNED_INT, offsets.data(),
                                  static_cast<GLsizei>(counts.size()));
    }
    if (r.ground->trail)
        glBindTexture(GL_TEXTURE_2D, 0);
    if (r.stats.terrain_draw_ranges) ++r.stats.draw_calls;
    r.stats.triangles += r.stats.terrain_triangles_submitted;
    measure(r.stats.terrain_ms);
    for (auto &[id, m] : r.models) {
        (void)id;
        m.pending.clear();
    }
    const auto &h = r.terrain->space();
    const auto spherical_view = h.spherical() ? std::optional{SphericalFrustum(camera)} : std::nullopt;
    const auto open_view = h.spherical() ? std::nullopt : std::optional{OpenFrustum(camera)};
    const bool authored_strip = recipe.layout && recipe.layout->strip && h.hyperbolic();
    if (authored_strip)
        r.prune_distant_poses(world);
    const auto visible = [&](const std::array<double, 4> &center, double radius) {
        return spherical_view ? spherical_view->intersects(center, radius) :
                                open_view->intersects(center, radius / h.radius());
    };
    const double projected_scale = height / (h.radius() * std::tan(camera.fov * .5));
    const auto scenery = [&] {
        const auto before = Clock::now();
        r.water_contacts(world, camera, motion, alpha, time, viewer_team);
        if (authored_strip) {
            r.prepare_prop_bounds(world);
            for (auto &cell : r.prop_cells)
                cell.visible = open_view->intersects_reach(camera.coordinates(cell.center), cell.reach);
        }
        const auto neutral = recipe.layout ? std::array{.64f, .71f, .78f} : std::array{.32f, .45f, .23f};
        const auto &objects = world.objects();
        for (std::size_t i = 0; i < objects.size(); ++i) {
            const auto &p = objects[i];
            const auto *bound = authored_strip && !p.kinematic ? &r.prop_bounds[i] : nullptr;
            if (bound && !r.prop_cells[bound->cell].visible)
                continue;
            if (!p.enabled)
                continue;
            const double visual_radius = bound ? bound->visual_radius : std::hypot(p.radius, p.height);
            const auto center = camera.coordinates(p.position);
            if (bound ? !open_view->intersects_reach(center, bound->reach) :
                        !visible(center, std::max(visual_radius, p.collision_bound) + 1.2))
                continue;
            double detail_scale = 1.;
            if (recipe.layout && !spherical_view && p.faction < 0 && visual_radius < 3.6 && center[3] > 0. &&
                p.colliders.empty() && p.walk_surfaces.empty()) {
                // Fade decorative ground cover before its geometry and texture
                // become too small to read in the long authored vistas.
                const double pixels = projected_scale * visual_radius / center[3];
                const double t = std::clamp((pixels - 4.5) / 5.5, 0., 1.);
                if (t == 0.)
                    continue;
                detail_scale = t * t * (3 - 2 * t);
            }
            const auto tint = p.faction < 0 ? neutral : r.catalog.factions[p.faction].color;
            r.put_object(p, tint, camera, center, detail_scale, &r.object_lods[i]);
        }
        const double cover_pixels = quality.scenery == Detail::Low ? 4. : quality.scenery == Detail::Medium ? 2. : 1.;
        for (const auto &plant : r.understory) {
            const auto center = camera.coordinates(plant.point);
            const double radius = plant.scale * .87;
            if (!visible(center, radius))
                continue;
            const double pixels = spherical_view ? spherical_view->projected_diameter(center, radius, height) :
                                                   projected_scale * radius / std::max(.001, center[3]);
            const double t = std::clamp((pixels - cover_pixels) / 8., 0., 1.);
            if (t > 0)
                r.put(plant.model, plant.point, 0, plant.scale * t * t * (3 - 2 * t), {0, 0, 0}, camera,
                      0, 0, 0, 0, 0, 0, false, 0, false, &plant.frame, false, nullptr, &center);
        }
        const double grass_range = quality.scenery == Detail::High ? 47. : quality.scenery == Detail::Medium ? 36. : 26.;
        const double grass_limit = h.distance_limit(grass_range);
        const double grass_fade = h.distance_limit(grass_range - 8.);
        for (const auto &patch : r.grass) {
            if (h.distance_key(patch.center, camera.position) > h.distance_limit(grass_range + patch.radius) ||
                !visible(camera.coordinates(patch.center), patch.radius))
                continue;
            for (const auto &tuft : patch.tufts) {
                const double range_key = h.distance_key(tuft.point, camera.position);
                if (range_key >= grass_limit)
                    continue;
                const auto center = camera.coordinates(tuft.point);
                if (!visible(center, tuft.scale))
                    continue;
                const double radius = .48 * tuft.scale;
                const double pixels = spherical_view ? spherical_view->projected_diameter(center, radius, height) :
                                                       projected_scale * radius / std::max(.001, center[3]);
                const double detail = pose_ease((pixels - 2.) / 5.) *
                                      pose_ease((grass_limit - range_key) / (grass_limit - grass_fade));
                if (detail > 0.) {
                    r.put(tuft.model, tuft.point, 0, tuft.scale * detail, {.64f, .67f, .36f}, camera,
                          0, 0, 0, 0, 0, 0, false, 0, false, &tuft.frame, false, nullptr, &center);
                    ++r.stats.visible_grass_tufts;
                }
            }
        }
        for (auto &fort : world.fortresses()) {
            if (!fort.body.handle)
                continue;
            if (fort.body.enabled)
                r.put_object(fort.body, r.catalog.factions[fort.faction].color, camera,
                             camera.coordinates(fort.body.position));
            else if (!fort.ruin_prop) {
                for (int i = 0; i < 4; ++i)
                    r.put("core:effect", h.offset(fort.position, (i % 2 * 2 - 1) * 2, 1, (i / 2 * 2 - 1) * 2), 0,
                          4, {.48f, .46f, .38f}, camera);
            }
        }
        if (recipe.crypt)
            r.moor_wisps(camera, time);
        r.stats.props_ms = std::chrono::duration<double, std::milli>(Clock::now() - before).count();
    };
    const double close_limit = h.distance_limit(32);
    const double rig_limit = h.distance_limit(quality.actors == Detail::High ? 58. : quality.actors == Detail::Medium ? 45. : 35.);
    const double rig_pixels = quality.actors == Detail::High ? 32. : quality.actors == Detail::Medium ? 43. : 54.;
    r.actor_draws.clear();
    r.scene_requests.clear();
    r.stats.weather_ms = 0;
    if (r.weather == Weather::Clear)
        r.weather_particles.clear();
    else
        r.scene_requests.emplace_back(WeatherRequest{*r.terrain, camera, time, r.weather, width, height, quality.effects,
                                                     r.weather_particles, r.stats.weather_ms});
    unsigned trails = 0;
    const unsigned trail_budget = quality.effects == Detail::High ? 14 : quality.effects == Detail::Medium ? 8 : 3;
    const auto trail = [&](const Actor &actor, h3::Vec feet, const AttackDef &attack, const ActorMotion &sample) {
        const auto &w = sample.action.weapon;
        if (w.phase != WeaponPhase::Blade || w.thrust || w.elapsed <= blade_windup(w) ||
            w.elapsed > blade_follow(w) + .064 || cloak(actor) > 0 || trails >= trail_budget)
            return;
        ++trails;
        const int segments = quality.effects == Detail::High ? 6 : quality.effects == Detail::Medium ? 4 : 3;
        const auto color = w.overhead ? std::array{1.f, .74f, .34f} : std::array{.66f, .87f, 1.f};
        double tail = 0.;
        combat_art::blade_trail(h, feet, w, attack.reach(actor.values), sample.crouch, segments,
            [&](h3::Vec a, h3::Vec b, double fade) {
                const double opacity = .60 * fade;
                r.streak(a, b, (.027 + .059 * fade) * (w.overhead ? 1.28 : 1.), opacity, color, camera, tail);
                tail = opacity;
            });
    };
    if (const auto *owner = first_person_equipment ? world.inspect(hidden) : nullptr;
        owner && owner->weapon.phase == WeaponPhase::Blade && actor_visible(*owner)) {
        const auto pose = motion ? motion->pose(world, hidden, alpha) : std::optional<MotionPose>{};
        const auto feet = pose ? pose->position : owner->position;
        const auto &attack = r.catalog.attacks.at(r.catalog.units.at(owner->base).attack);
        trail(*owner, feet, attack, motion ? motion->art(world, *owner, WeaponStyle::Blade, feet, alpha)
                                           : actor_motion_now(world, *owner, WeaponStyle::Blade));
    }
    for (auto handle : world.actors())
        if (const auto *a = world.inspect(handle); a && handle != hidden && actor_visible(*a)) {
            const auto pose = motion ? motion->pose(world, handle, alpha) : std::optional<MotionPose>{};
            const auto position = pose ? pose->position : a->position;
            const auto &def = r.catalog.units.at(a->base);
            const auto center = def.animal ? animal_body_center(h, *def.animal, position, pose ? pose->yaw : a->yaw)
                                           : h.offset(position, 0, 1, 0);
            const auto coordinates = camera.coordinates(center);
            const double bound = std::max(def.rigged ? 4.3 : 2.5, def.radius + 2.1);
            if (!visible(coordinates, bound))
                continue;
            const double projected_size = spherical_view ?
                spherical_view->projected_diameter(coordinates, std::max(1., def.radius), height) : 0.;
            const auto &attack = r.catalog.attacks.at(def.attack);
            const auto style = weapon_style(def, attack);
            const double yaw = pose ? pose->yaw : a->yaw, walk = pose ? pose->walk : a->walk;
            const double distance_key = h.distance_key(camera.position, position);
            const bool close = spherical_view ? projected_size >= 60. : distance_key < close_limit;
            const bool rigged = spherical_view ? projected_size >= rig_pixels : distance_key < rig_limit;
            auto &item = r.actor_draws.emplace_back(Impl::ActorDraw{*a, def, {position, yaw, walk}, style, close, rigged});
            if (!def.pose_art.empty()) {
                const auto requested = std::find_if(poses.begin(), poses.end(), [handle](const auto &item) {
                    return item.actor == handle;
                });
                item.replacement = requested != poses.end() ? requested->pose : nullptr;
                if (quality.actors != Detail::High && !rigged && handle != world.possessed() &&
                    !a->activity && a->mount.phase == MountPhase::Foot && !item.replacement && r.models.contains(def.appearance)) {
                    item.simple = true;
                    ++r.stats.simplified_actors;
                    continue;
                }
                item.frame = h.frame(position, yaw);
                const double forward = coordinates[3];
                const double pixels = projected_scale * std::max(1.25, 1.5 * def.radius) / std::max(.001, forward);
                const bool use_cached = authored_strip && motion && alpha < 1. && pixels < 42. && !close &&
                                        !a->activity && a->mount.phase == MountPhase::Foot && !item.replacement && handle != world.possessed();
                if (use_cached)
                    item.cached = &r.distant_pose(world, *a, def, attack, style, *motion);
                else {
                    const auto sample = motion ? motion->art(world, *a, style, position, alpha)
                                               : actor_motion_now(world, *a, style);
                    if (close && style == WeaponStyle::Blade && !item.replacement)
                        trail(*a, position, attack, sample);
                    item.job = r.scene_requests.size();
                    r.scene_requests.emplace_back(ActorRigRequest{{h, position, item.frame}, *a, def, attack, sample, time});
                }
            }
        }
    r.corpse_draws.clear();
    for (const auto &corpse : world.corpses()) {
        const auto unit = r.catalog.units.find(corpse.base);
        if (unit == r.catalog.units.end())
            continue;
        std::optional<std::size_t> job;
        if (corpse.ragdoll) {
            const auto pelvis = corpse.ragdoll->joints[Ragdoll::Pelvis].position;
            if (!visible(camera.coordinates(pelvis), 3))
                continue;
            const double age = std::max(0., corpse.age - lag);
            const auto *departure = motion && age < 1.05 ? motion->departure(world, corpse.ref) : nullptr;
            if (!unit->second.pose_art.empty() && (!corpse.ragdoll->asleep || departure || age < 1.05)) {
                job = r.scene_requests.size();
                r.scene_requests.emplace_back(RagdollRigRequest{world, h, corpse, unit->second,
                    r.catalog.attacks.at(unit->second.attack), departure, alpha, time, age});
            }
        }
        r.corpse_draws.push_back({corpse, unit->second, job});
    }
    const auto rigs = r.scene_batch.solve(r.scene_requests, authored_strip, scenery);
    for (const auto &visual : scene_visuals)
        if (visible(camera.coordinates(visual.point), 4.5))
            r.put(visual.recipe, visual.point, visual.yaw, 1., visual.tint, camera);
    const auto before_shelter = Clock::now();
    shelter_weather(world, r.weather_particles, r.weather_vertices);
    const double shelter_ms = std::chrono::duration<double, std::milli>(Clock::now() - before_shelter).count();
    r.stats.weather_ms += shelter_ms;
    unsigned charging_actors = 0;
    const unsigned charge_budget = quality.effects == Detail::High ? 20 : quality.effects == Detail::Medium ? 12 : 6;
    for (const auto &item : r.actor_draws) {
        const auto *a = &item.actor;
        const auto handle = a->handle;
        const auto &def = item.unit;
        const auto [position, yaw, walk] = item.motion;
        const auto style = item.style;
        const bool close = item.close, rigged = item.rigged;
        r.riding_animal(world, *a, position, yaw, time, camera);
        if (const auto &animal = def.animal) {
            const double phase = (a->handle.ref % 113) * .43;
            const double moving = std::clamp(a->values.velocity / std::max(.1, def.speed), 0., 1.);
            const bool flying = animal->motion == AnimalMotion::Fly;
            const double pitch = flying ? .17 * std::sin(time * 3.1 + phase) : 0.;
            r.put(def.appearance, position, yaw, 1, {}, camera, walk, moving, a->flash, 0, phase,
                  animal->motion == AnimalMotion::Crawl ? 15 : 0, animal->motion == AnimalMotion::Graze, pitch);
            if (!flying && close)
                r.put("core:rig_shadow", h.offset(position, 0, .025, 0), yaw, def.radius * 1.75,
                      {.02f, .02f, .025f}, camera, 0, 0, 0, 0, .24, 6);
            ++r.stats.visible_actors;
            continue;
        }
        const auto mesh = actor_mesh_pose(h, *a, style, position, yaw, walk, lag, time);
        const auto body = mesh.position;
        const auto tint = r.catalog.factions[a->faction].color;
        r.instance_cloak = cloak(*a);
        if (def.pose_art.empty() || item.simple)
            r.put(def.appearance, body, yaw, mesh.scale, tint, camera, walk, mesh.moving, a->flash, mesh.flash,
                  mesh.phase, mesh.role, mesh.animated, mesh.pitch, mesh.airborne);
        else {
            const auto *replacement = item.replacement;
            const auto &posed = item.cached ? item.cached->pose : rigs[item.job];
            const RigFrame frame{h, position, item.frame};
            const auto pose_camera = item.cached ? Impl::carry_pose_camera(camera, frame, *item.cached) : camera;
            if (style == WeaponStyle::Siege) {
                const auto &keys = r.joint_models.at(def.pose_art);
                r.posed_piece(keys[static_cast<unsigned>(ArtJoint::Root)], {frame.origin, frame.axes}, false,
                              tint, camera, a->flash);
                for (const auto &wheel : posed.wheels)
                    r.posed_piece(keys[static_cast<unsigned>(ArtJoint::Wheel)], wheel, false, tint, pose_camera);
            } else {
                r.skeleton(def, replacement ? *replacement : posed.skeleton, tint, pose_camera, a->flash, false);
                r.posed_arrows(world.remnants(), handle, def, posed, replacement, pose_camera, false);
                if (close && !a->airborne && !replacement && !a->sneaking && a->mount.phase == MountPhase::Foot) {
                    for (const auto foot : {Bone::RightBoot, Bone::LeftBoot}) {
                        const auto &boot = posed.skeleton[foot];
                        const double lift = -h.dot(h.log(boot.position, position), boot.frame.up);
                        const double weight = (1. - pose_ease((lift - .045) / .105)) * (1. - r.instance_cloak);
                        if (weight < .01)
                            continue;
                        const auto heel = boot.point(h, {0, .011, .042});
                        const auto sole = h.transport_frame(boot.position, heel, boot.frame);
                        r.put("core:rig_shadow", heel, 0, .53, {}, camera, 0, 1, 0, 0, .222 * weight, 6,
                              false, 0, false, &sole);
                    }
                }
            }
            r.posed_equipment(posed, replacement, tint, pose_camera);
            if (style == WeaponStyle::Focus && a->weapon.phase == WeaponPhase::Charge &&
                (charging_actors < charge_budget || handle == world.possessed())) {
                ++charging_actors;
                const auto &attack = r.catalog.attacks.at(def.attack);
                const double elapsed = std::max(0., a->weapon.elapsed - lag);
                r.posed_focus_charge(posed, replacement, magic_power(*a, attack, elapsed), elapsed, attack.minimum_charge,
                                     pose_camera, quality.effects);
            }
        }
        if (def.pose_art.empty() && def.rigged && rigged) {
            const double weapon_yaw = a->weapon.phase == WeaponPhase::Blade ? a->weapon.yaw : yaw;
            const RigFrame rig{h, body, h.frame(body, weapon_yaw)};
            const bool attached_arm = close && quality.actors != Detail::High &&
                std::any_of(world.remnants().begin(), world.remnants().end(), [&](const auto &remnant) {
                    return remnant.attachment && remnant.attachment->owner == handle &&
                           (remnant.attachment->part == ArrowPart::RightArm ||
                            remnant.attachment->part == ArrowPart::LeftArm);
                });
            r.equipment(*a, def, rig, walk, mesh.moving, camera, lag, time, false,
                        close && (quality.actors == Detail::High || attached_arm), yaw);
        }
        r.instance_cloak = 0;
        if (!a->sneaking && a->ward_active(world.time()) && world.relation(a->ward_faction, a->faction) == 1) {
            const double scale = std::max(1., def.radius / .82);
            const auto center = h.offset(body, 0, 1.15 * scale, 0);
            const double fade = charge_fraction(a->ward_until - world.time(), .45);
            r.put("core:ward_shell", center, 0, scale, {}, camera, 0, 0, 0, 0, fade, 13);
        }
        if (close && !a->sneaking)
            for (const auto &modifier : a->values.modifiers())
                if (modifier.source == judgment_modifier && modifier.value == Value::MoveSpeed &&
                    modifier.expires > world.stats().ticks) {
                    const double fade = std::min(1., (modifier.expires - world.stats().ticks) / 12.);
                    for (int i = 0; i < 4; ++i) {
                        const double angle = i * (std::numbers::pi / 2) + time * 2.6;
                        const double radius = def.radius * .83;
                        const auto low = h.offset(position, std::cos(angle) * radius, .20, std::sin(angle) * radius);
                        const auto high = h.offset(position, std::cos(angle + .23) * radius, .48, std::sin(angle + .23) * radius);
                        r.light_stroke(low, high, .48 * fade, {1.f, .73f, .30f}, camera);
                    }
                    break;
                }
        if (!a->sneaking && !a->airborne && close && (def.pose_art.empty() || style == WeaponStyle::Siege)) {
            const double size = std::max(.75, def.radius * 1.68);
            r.put("core:rig_shadow", h.offset(position, 0, .035, 0), yaw, size,
                  {.02f, .02f, .025f}, camera, 0, 0, 0, 0, .23, 6);
        }
        ++r.stats.visible_actors;
    }
    measure(r.stats.actors_ms);
    r.stats.actors_ms -= r.stats.props_ms + shelter_ms;
    const auto remnants = std::span(world.remnants()).first(std::min<std::size_t>(128, world.remnants().size()));
    for (const auto &[c, unit, job] : r.corpse_draws) {
        if (const auto &animal = unit.animal) {
            const auto pose = animal_death_pose(h, c, animal->motion, std::max(0., c.age - lag));
            if (visible(camera.coordinates(pose.point), 3)) {
                r.put(unit.appearance, pose.point, c.yaw, pose.scale, {}, camera, 0, 0, 0, pose.fold,
                      0, animal->motion == AnimalMotion::Crawl ? 15 : 14, false, pose.pitch, false, &pose.frame);
                if (c.animal_ground && h.distance_key(camera.position, pose.point) < close_limit) {
                    const auto shade = h.offset(*c.animal_ground, 0, .034, 0);
                    r.put("core:rig_shadow", shade, c.yaw, unit.radius * 1.75 * pose.scale,
                          {.02f, .02f, .025f}, camera, 0, 0, 0, 0, .23, 6);
                }
            }
            continue;
        }
        const auto tint = r.catalog.factions[c.faction].color;
        if (c.ragdoll) {
            if (!unit.pose_art.empty()) {
                const SkeletonPose *skeleton;
                if (job)
                    skeleton = &rigs[*job].skeleton;
                else {
                    auto &cached = r.settled_rigs[c.ref % r.settled_rigs.size()];
                    if (cached.corpse != c.ref || cached.geometry != c.ragdoll->geometry_revision)
                        cached = {c.ref, c.ragdoll->geometry_revision, ragdoll_rig(h, c, alpha)};
                    skeleton = &cached.pose;
                }
                r.skeleton(unit, *skeleton, tint, camera, 0, false);
                for (const auto &remnant : remnants) {
                    const auto &attachment = remnant.attachment;
                    if (!attachment || attachment->part != ArrowPart::Corpse ||
                        attachment->owner.ref != c.ref || !attachment->living_anchor)
                        continue;
                    const auto &anchor = *attachment->living_anchor;
                    if (const auto bound = bind_joint_arrow(anchor.part, anchor.tip, anchor.tail))
                        r.draw_arrow(remnant.visual, joint_arrow_pose(h, *skeleton, *bound),
                                     std::clamp(remnant.life - remnant.age, 0., 1.), camera);
                }
                continue;
            }
            const auto poses = ragdoll_pose(h, c, alpha);
            const auto &models = r.corpse_models.at(unit.appearance);
            for (unsigned i = 0; i < models.size(); ++i)
                if (!models[i].empty()) {
                    const auto &part = poses[i];
                    r.rig_piece(models[i], part.position, part.frame, part.scale, tint, camera);
                }
            constexpr std::array arms{Impl::upper_arm_model, Impl::forearm_model, Impl::upper_arm_model,
                                      Impl::forearm_model};
            for (unsigned i = 0; i < arms.size(); ++i) {
                const auto &part = poses[bone_index(RagdollBone::RightUpperArm) + i];
                r.rig_piece(arms[i], part.position, part.frame, part.scale, tint, camera);
            }
            continue;
        }
        const auto mesh = corpse_mesh_pose(h, c.position, c.yaw, std::max(0., c.age - lag), c.life, c.ref);
        if (!unit.pose_art.empty() && !unit.has(Capability::Siege)) {
            double rise = 0;
            const auto pose = fallen_rig(world, mesh, &rise);
            r.skeleton(unit, pose, tint, camera, 0, false);
            for (const auto &remnant : world.remnants()) {
                if (!remnant.attachment || remnant.attachment->part != ArrowPart::Corpse || remnant.attachment->owner.ref != c.ref)
                    continue;
                const auto frame = mesh_part_pose(mesh, h.frame(mesh.position, mesh.yaw), ArrowPart::Body);
                auto tip = attached_arrow_pose(h, *remnant.attachment, frame);
                const auto lifted = h.exp(tip.position, h.up(tip.position) * rise);
                tip = {lifted, h.transport(tip.position, lifted, tip.direction)};
                r.draw_arrow(remnant.visual, tip, std::clamp(remnant.life - remnant.age, 0., 1.), camera);
            }
        } else
            r.put(unit.appearance, mesh.position, mesh.yaw, mesh.scale, tint, camera, 0, 0, 0, 0, 0, 0, false, mesh.pitch);
    }
    unsigned luminous_projectiles = 0, arrow_trails = 0;
    const unsigned projectile_glow_budget = quality.effects == Detail::High ? 32 :
                                            quality.effects == Detail::Medium ? 20 : 10;
    for (const auto &p : world.projectiles()) {
        const auto observed = projectile_pose(h, p, motion ? alpha : 1.);
        if (first_person_equipment && p.arrow() && p.source == hidden.ref && h.dist(p.launch, observed.position) < .86)
            continue; // Keep the shaft inside the eye-layer bow clear of the world near plane.
        if (p.arrow()) {
            r.draw_arrow(p.visual, observed, 1., camera);
            // Short fletching exposure behind the shaft. No forward line
            // through an obstacle or extension past the launched distance.
            if (arrow_trails < projectile_glow_budget && visible(camera.coordinates(observed.position), 2.)) {
                const double back = std::min(1.65, h.dist(p.launch, observed.position));
                if (back > .9) {
                    ++arrow_trails;
                    r.streak(h.exp(observed.position, observed.direction * -back),
                             h.exp(observed.position, observed.direction * -.79),
                             .034, .56, {1.f, .83f, .53f}, camera);
                }
            }
            continue;
        }
        const auto pose = projectile_angles(h, observed.position, observed.direction);
        r.put(p.visual, observed.position, pose[0], p.siege ? 1.4 : 1,
              p.magical ? std::array<float, 3>{.51f, .66f, 1.f} : std::array<float, 3>{.53f, .48f, .38f},
              camera, 0, 0, 0, 0, 0, p.magical ? 4 : 0, false, pose[1] + observed.spin);
        if (p.magical && luminous_projectiles < projectile_glow_budget &&
            visible(camera.coordinates(observed.position), 2.5)) {
            ++luminous_projectiles;
            const bool arcane = p.visual == "core:arcane_bolt";
            // The native bolt mesh remains at its actual collision center and
            // fixed scale. Only the surrounding light describes delivered power.
            const double charge = arcane ? std::clamp(p.charge_fraction, 0., 1.) : 0.;
            const auto tint = p.visual == "core:radiance_bolt" ? std::array{1.f, .86f, .42f} :
                std::array{static_cast<float>(.55 + .20 * charge), static_cast<float>(.72 - .14 * charge), 1.f};
            const int motes = (quality.effects == Detail::Low ? 2 : 3) + static_cast<int>(charge * 3.);
            for (int i = 0; i < motes; ++i) {
                const auto tail = h.exp(observed.position, observed.direction * (-.18 - (.23 + .10 * charge) * i));
                const auto frame = h.frame(tail);
                const double a = time * 6. + i * 2.3999632297;
                const double spread = .045 + .09 * charge;
                const auto spark = h.exp(tail, frame.east * (spread * std::cos(a)) +
                                               frame.up * (spread * std::sin(a)));
                r.glint(spark, std::max(.07, .19 + .10 * charge - .025 * i), .93, tint, camera);
            }
            if (arcane && p.age < .16) {
                const auto basis = h.frame(p.launch);
                const auto toward = camera.position - p.launch;
                const double yaw = std::atan2(h.dot(toward, basis.east), h.dot(toward, basis.north));
                const RigFrame flash{h, p.launch, h.frame(p.launch, yaw)};
                const double age = std::clamp(p.age / .16, 0., 1.);
                const double inner = .10 + .04 * charge, outer = .25 + .28 * charge + .2 * age;
                const int rays = 4 + static_cast<int>(charge * (quality.effects == Detail::Low ? 2 : 4));
                for (int i = 0; i < rays; ++i) {
                    const double a = i * 2 * std::numbers::pi / rays;
                    r.streak(flash.at(inner * std::cos(a), inner * std::sin(a), 0),
                             flash.at(outer * std::cos(a), outer * std::sin(a), 0),
                             (.035 + .025 * charge) * (1. - age), .85 * (1. - age), tint, camera);
                }
            }
        }
    }
    for (const auto &remnant : remnants) {
        const double fade = std::clamp(remnant.life - remnant.age, 0., 1.);
        if (fade <= 0)
            continue;
        if (remnant.magical) {
            const double progress = std::clamp(remnant.age / std::max(.01, remnant.life), 0., 1.);
            const double envelope = 1 - progress;
            const auto pose = projectile_angles(h, remnant.position, remnant.direction);
            r.put(remnant.visual, remnant.position, pose[0], .9 * envelope, {.64f, .62f, 1.f}, camera, 0, 0,
                  0, 0, 0, 4, false, pose[1]);
            for (int mote = 0; mote < 4; ++mote) {
                const double angle = mote * std::numbers::pi * .5 + progress;
                const auto position = h.offset(remnant.position, std::cos(angle) * progress * .85,
                                               progress * .35, std::sin(angle) * progress * .85);
                r.put("core:effect", position, angle, (.24 + .2 * progress) * envelope, {.55f, .74f, 1.f},
                      camera, 0, 0, 0, 0, 0, 4);
            }
        } else if (!remnant.siege) {
            ProjectilePose tip{remnant.position, remnant.direction};
            if (const auto &attachment = remnant.attachment) {
                if (attachment->owner == hidden || !visible_handle(attachment->owner))
                    continue;
                if (const auto *a = world.inspect(attachment->owner)) {
                    const auto &def = r.catalog.units.at(a->base);
                    if (!def.pose_art.empty() && !def.has(Capability::Siege))
                        continue; // Submitted with the observed skeleton or shield.
                    const auto pose = motion ? motion->pose(world, a->handle, alpha) : std::optional<MotionPose>{};
                    const auto &attack = r.catalog.attacks.at(def.attack);
                    const auto mesh = actor_mesh_pose(h, *a, weapon_style(def, attack),
                                                      pose ? pose->position : a->position, pose ? pose->yaw : a->yaw,
                                                      pose ? pose->walk : a->walk, lag, time);
                    if (const auto part = actor_part_pose(h, *a, def, attack, mesh, attachment->part, lag))
                        tip = attached_arrow_pose(h, *attachment, *part);
                } else if (attachment->part == ArrowPart::Corpse) {
                    const auto corpse = std::find_if(world.corpses().begin(), world.corpses().end(),
                                                     [&](const auto &item) { return item.ref == attachment->owner.ref; });
                    if (corpse != world.corpses().end()) {
                        const auto &unit = r.catalog.units.at(corpse->base);
                        if (attachment->living_anchor ||
                            (!corpse->ragdoll && !unit.pose_art.empty() && !unit.has(Capability::Siege)))
                            continue;
                        tip = attached_arrow_pose(h, *attachment,
                                                  corpse_part_pose(h, *corpse, attachment->corpse_bone, alpha));
                    }
                }
            } else if (motion && alpha < 1 && remnant.age > 0) {
                tip.position = h.interpolate(remnant.previous, remnant.position, alpha);
                tip.direction = h.transport(remnant.position, tip.position, remnant.direction);
            }
            r.draw_arrow(remnant.visual, tip, fade, camera);
        } else {
            // Broken stone is presentation feedback: three bounded pieces use
            // intrinsic tangent offsets and never consume simulation randomness.
            const auto frame = h.frame(remnant.position);
            const double spread = 1 - std::exp(-4 * std::min(remnant.age, .8));
            const double phase = remnant.position.x * 17 + remnant.position.z * 23;
            for (int fragment = 0; fragment < 3; ++fragment) {
                const double angle = phase + fragment * 2.3999632297;
                const double distance = .13 + spread * (.35 + fragment * .15);
                const double rise =
                    .16 + (1.1 + fragment * .25) * remnant.age - 4.9 * remnant.age * remnant.age;
                auto position = h.exp(remnant.position, frame.east * (std::cos(angle) * distance) +
                                                            frame.north * (std::sin(angle) * distance) +
                                                            frame.up * rise - remnant.direction * .22);
                const auto ground = r.terrain->surface(position);
                const double scale = (.45 + fragment * .14) * fade;
                const double ground_height = h.height(ground) + .3 * scale;
                if (h.height(position) < ground_height)
                    position = h.lift(h.ground(position), ground_height);
                r.put("core:effect", position, angle, scale, {.48f, .46f, .40f}, camera, 0, 0, 0, 0, 0, 0,
                      false, std::sin(angle) * .7);
            }
        }
    }
    unsigned links = 0;
    for (const auto &link : world.healing_links()) {
        if (!visible_handle(link.caster) || !visible_handle(link.recipient))
            continue;
        if (links++ >= 64)
            break;
        const double progress = std::clamp(link.age / std::max(.01, link.life), 0., 1.);
        const double envelope = std::sin(std::numbers::pi * progress);
        if (progress >= 1)
            continue;
        constexpr int segments = 6;
        const auto direction = h.log(link.from, link.to);
        auto from = h.exp(link.from, {});
        for (int segment = 1; segment <= segments; ++segment) {
            const auto to = h.exp(link.from, direction * (static_cast<double>(segment) / segments));
            r.healing_ray(from, to, envelope, {.34f, .95f, .61f}, camera);
            from = to;
        }
        const auto pulse = h.exp(link.from, direction * progress);
        r.put("core:effect", pulse, 0, .55 * (.5 + envelope * .5), {.79f, 1.f, .80f}, camera, 0, 0, 0, 0, 0,
              4);
        r.put("core:effect", link.to, 0, .7 * envelope, {.47f, 1.f, .63f}, camera, 0, 0, 0, 0, 0, 4);
        const double radius = .45 + progress * .65;
        const RigFrame ring{h, link.to, h.frame(link.to)};
        const auto at = [&](int segment) {
            const double angle = (segment + progress) * 2 * std::numbers::pi / segments;
            return ring.at(std::cos(angle) * radius, progress * .35, std::sin(angle) * radius);
        };
        from = at(0);
        for (int segment = 1; segment <= segments; ++segment) {
            const auto to = at(segment);
            r.healing_ray(from, to, envelope, {.51f, 1.f, .67f}, camera);
            from = to;
        }
    }
    r.draw_runes(world, camera, time);
    r.draw_aegis(world, camera, motion, alpha, time, hidden, authored_strip ? &*open_view : nullptr, viewer_team);
    unsigned shown = 0, shown_abilities = 0, shown_fields = 0;
    const unsigned ambient_budget = quality.effects == Detail::High ? 181 : quality.effects == Detail::Medium ? 120 : 61;
    const unsigned ability_budget = quality.effects == Detail::High ? 24 : quality.effects == Detail::Medium ? 16 : 8;
    const unsigned field_budget = quality.effects == Detail::High ? 8 : quality.effects == Detail::Medium ? 5 : 3;
    // Submit abilities first so a crowded fight's ordinary hit particles do
    // not consume their model instances. Persistent fields have their own
    // smaller share, leaving room for short cast and impact feedback.
    for (const auto &e : world.effects()) {
        if (e.kind != Feedback::Ability || (e.ability == AbilityKind::None && e.presentation_id.empty()) || !visible_handle(e.recipient))
            continue;
        // Never expose a concealed (or no longer identifiable) caster
        // through a globally published cast, link or movement trail.
        const auto *source = world.inspect(e.source);
        if (!source || !actor_visible(*source))
            continue;
        const auto *recipe = r.catalog.visuals_content ? r.catalog.visuals_content->effect(e.presentation_id,e.ability,e.ability_stage) : nullptr;
        if (!recipe) continue;
        const double radius = std::max(26.,std::clamp(e.ability_radius,0.,12.)+2.);
        const bool field = recipe->field;
        if (!visible(camera.coordinates(e.position), radius) || shown_abilities >= ability_budget ||
            (field && shown_fields >= field_budget))
            continue;
        ++shown_abilities;
        shown_fields += field ? 1 : 0;
        r.spell_effect(world, e, *recipe, camera, quality.effects);
    }
    for (const auto &e : world.effects()) {
        if (e.kind == Feedback::Ability || !visible_handle(e.recipient))
            continue;
        if ((e.kind == Feedback::Arrow || e.kind == Feedback::Impact || e.kind == Feedback::Scrape || e.kind == Feedback::Block ||
             e.kind == Feedback::Magic || e.kind == Feedback::Ward || e.kind == Feedback::Heal ||
             e.kind == Feedback::Radiance || e.kind == Feedback::Aegis) &&
            shown++ >= ambient_budget)
            continue;
        const double t = std::clamp(e.age / std::max(.01, e.life), 0., 1.);
        if (e.kind == Feedback::RuneBurst || e.kind == Feedback::Judgment || e.kind == Feedback::WardBreak) {
            const auto fallback = e.kind == Feedback::RuneBurst ? "core:rune_burst" :
                                  e.kind == Feedback::Judgment ? "core:judgment_burst" : "core:ward_break";
            const auto id = e.presentation_id.empty() ? std::string_view{fallback} : e.presentation_id;
            if (const auto *recipe = r.catalog.visuals_content ? r.catalog.visuals_content->effect(id,AbilityKind::None,e.ability_stage) : nullptr)
                r.spell_effect(world,e,*recipe,camera,quality.effects);
            continue;
        }
        if (first_person_equipment && e.kind == Feedback::Magic && h.dist(camera.position, e.position) < 1.35) {
            const double spark = pose_ease(e.age / .14);
            if (spark < 1.) {
                for (int i = 0; i < 5; ++i) {
                    const double angle = i * (2 * std::numbers::pi / 5);
                    const double spread = .042 + spark * .19;
                    const auto point = h.offset(e.position, std::cos(angle) * spread, .13 * spark,
                                                std::sin(angle) * spread);
                    r.put("core:effect", point, angle, .082 * (1 - spark) + .018, {.61f, .72f, 1.f},
                          camera, 0, 0, 0, 0, 0, 4);
                }
            }
            continue;
        }
        if (e.kind == Feedback::Impact || e.kind == Feedback::Arrow || e.kind == Feedback::Block || e.kind == Feedback::Scrape) {
            if (visible(camera.coordinates(e.position), 1.8))
                r.contact_burst(e, t, camera, quality.effects);
            continue;
        }
        if (e.kind == Feedback::Magic ||
            e.kind == Feedback::Ward || e.kind == Feedback::Heal || e.kind == Feedback::Radiance ||
            e.kind == Feedback::Aegis) {
            r.combat_spark(e, t, camera, quality.effects);
            continue;
        }
        if (e.kind == Feedback::Stone || e.kind == Feedback::Pulse) {
            const bool pulse = e.kind == Feedback::Pulse;
            const auto tint = pulse ? std::array{.59f, .68f, 1.f} : std::array{.68f, .63f, .51f};
            const int count = pulse ? 16 : (quality.effects == Detail::Low ? 4 : 9);
            const RigFrame burst{h, e.position, h.frame(e.position)};
            for (int i = 0; i < count; ++i) {
                const double angle = i * (2 * std::numbers::pi / count) + e.position.x * 11;
                const double spread = pulse ? pulse_radius * t : (.20 + 2.1 * t) * (1. - (i % 3) * .15);
                const double rise = pulse ? .06 : 1.6 * t * (1 - t) * (1 + (i % 3) * .48);
                const auto chip = burst.at(spread * std::sin(angle), rise, spread * std::cos(angle));
                const double scale = (pulse ? .13 : .31) * (1 - t) + .035;
                r.put("core:effect", chip, angle + t * 8, scale, tint, camera, 0, 0, 0, 0, 0, pulse ? 4 : 0);
            }
            continue;
        }
        const double scale = (e.kind == Feedback::Siege ? 1.25 : e.kind == Feedback::Collapse ? 5 :
                              e.kind == Feedback::Impact ? .38 : .8) * (1 - t);
        const auto color = e.kind == Feedback::Heal    ? std::array<float, 3>{.46f, .97f, .57f}
                           : e.kind == Feedback::Magic || e.kind == Feedback::Ward ? std::array<float, 3>{.56f, .70f, 1.f}
                           : e.kind == Feedback::Aegis || e.kind == Feedback::Radiance ? std::array<float, 3>{1.f, .82f, .35f}
                           : e.kind == Feedback::Arrow ? std::array<float, 3>{.84f, .77f, .51f}
                                                       : std::array<float, 3>{1, .68f, .24f};
        const double rise = (e.kind == Feedback::Heal || e.kind == Feedback::Collapse) ? t * 2 : t * .25;
        r.put("core:effect", h.offset(e.position, 0, rise, 0), 0, std::max(.03, scale), color, camera, 0, 0,
              0, 0, 0, e.kind == Feedback::Magic || e.kind == Feedback::Heal || e.kind == Feedback::Ward ||
                       e.kind == Feedback::Aegis || e.kind == Feedback::Radiance ? 4 : 0);
    }
    measure(r.stats.effects_ms);
    r.uniforms(r.mesh_program, camera);
    gl::Uniform1f(r.mesh_uniforms.time, static_cast<float>(time));
    for (auto &[id, m] : r.models) {
        if (id != "core:rig_shadow" && id != "core:moor_wisp")
            r.draw_batch(m);
    }
    if (!recipe.crypt || recipe.daylight_sky || recipe.fog_density > 0 || r.weather == Weather::Rain) {
        r.draw_sky(camera);
        gl::UseProgram(r.mesh_program);
    }
    for (const char *translucent : {"core:rig_shadow", "core:moor_wisp"})
        if (auto batch = r.models.find(translucent); batch != r.models.end() && !batch->second.pending.empty()) {
            glDepthMask(GL_FALSE);
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            r.draw_batch(batch->second);
            glDisable(GL_BLEND);
            glDepthMask(GL_TRUE);
        }
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    // A reflected chart reverses projected triangle winding. Keep the same
    // physical faces of translucent models visible as in the ordinary view.
    glFrontFace(camera.reflected_chart ? GL_CW : GL_CCW);
    glEnable(GL_CULL_FACE);
    for (auto &[id, model] : r.models) {
        (void)id;
        r.draw_batch(model, true);
    }
    glDisable(GL_CULL_FACE);
    glFrontFace(GL_CCW);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    measure(r.stats.batches_ms);
    r.precipitation();
    double weather_draw_ms = 0.;
    measure(weather_draw_ms);
    r.stats.weather_ms += weather_draw_ms;
    if (const auto *actor = first_person_equipment ? world.inspect(hidden) : nullptr) {
        const auto &def = r.catalog.units.at(actor->base);
        if (actor->mount.phase != MountPhase::Foot) {
            const auto pose = motion ? motion->pose(world, hidden, alpha) : std::optional<MotionPose>{};
            const auto feet = pose ? pose->position : actor->position;
            r.uniforms(r.mesh_program, camera);
            r.riding_animal(world, *actor, feet, pose ? pose->yaw : actor->yaw, time, camera);
            if (const auto mounted = actor_mount_rig({h, feet, h.frame(feet, pose ? pose->yaw : actor->yaw)}, *actor, time))
                r.skeleton(def, mounted->skeleton, r.catalog.factions[actor->faction].color, camera, 0, true);
            for (auto &[id, model] : r.models) {
                (void)id;
                r.draw_batch(model);
            }
        } else
        if (def.rigged) {
            // The first-person model is its own depth layer and keeps a
            // readable field of view while the world zooms during a bow draw.
            glClear(GL_DEPTH_BUFFER_BIT);
            auto overlay = camera;
            const auto &attack = r.catalog.attacks.at(def.attack);
            const auto style = weapon_style(def, attack);
            if (!def.staff_cast && style != WeaponStyle::Blade)
                overlay.fov = 1.08;
            r.uniforms(r.mesh_program, overlay);
            const RigFrame eye{h, camera.position, {camera.right * -1, camera.up, camera.forward}};
            r.instance_cloak = cloak(*actor);
            const auto pose = motion ? motion->pose(world, hidden, alpha) : std::optional<MotionPose>{};
            const auto feet = pose ? pose->position : actor->position;
            const auto activity = actor_activity_rig({h, feet, h.frame(feet, actor->yaw)}, *actor, time);
            double openness = 0.;
            if (activity && !def.pose_art.empty()) {
                r.uniforms(r.mesh_program, camera);
                const auto tint = r.catalog.factions[actor->faction].color;
                r.skeleton(def, activity->skeleton, tint, camera, 0, true);
                r.posed_equipment(*activity, nullptr, tint, camera);
            } else if (def.pose_art.empty()) {
                openness = combat_art::strike_window(actor->weapon, actor->weapon.elapsed - lag);
                const double moving = std::clamp(actor->values.velocity /
                                                    std::max(.1, actor->values.effective(Value::MoveSpeed)), 0., 1.);
                r.equipment(*actor, def, eye, pose ? pose->walk : actor->walk, moving, overlay, lag, time, true, true, 0,
                            world.remnants());
            } else {
                const auto sample = motion ? motion->art(world, *actor, style, pose ? pose->position : actor->position, alpha)
                                           : actor_motion_now(world, *actor, style);
                openness = combat_art::strike_window(sample.action.weapon, sample.action.weapon.elapsed);
                const auto mount = def.staff_cast
                    ? std::optional{observed_staff(h, pose ? pose->position : actor->position, pose ? pose->yaw : actor->yaw,
                                                   *actor, sample.action, style == WeaponStyle::Staff)}
                    : std::nullopt;
                const auto posed = actor_rig_pose(eye, *actor, def, attack, sample, time, true,
                                                  mount ? &*mount : nullptr, pose ? pose->position : actor->position);
                const auto tint = r.catalog.factions[actor->faction].color;
                r.skeleton(def, posed.skeleton, tint, overlay, 0, true);
                r.posed_equipment(posed, nullptr, tint, overlay);
                if (style == WeaponStyle::Focus && sample.action.orb)
                    r.posed_focus_charge(posed, nullptr, sample.action.charge, sample.action.weapon.elapsed,
                                         attack.minimum_charge,
                                         overlay, quality.effects);
                if (style != WeaponStyle::Siege)
                    r.posed_arrows(world.remnants(), hidden, def, posed, nullptr, overlay, true);
            }
            r.instance_cloak = 0;
            // A native center-line strike can put the entire gauntlet over
            // the hit. Keep the real grip and depth, but fade the nearest
            // layer across a small central window while the blade passes.
            // A depth prepass avoids stacking multiple translucent sleeves.
            if (openness > .01) {
                glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                for (auto &[id, model] : r.models) {
                    (void)id;
                    r.draw_batch(model, false, true);
                }
                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                glDepthFunc(GL_EQUAL);
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                gl::Uniform3f(r.eye_window, r.stats.scene_width * .5f, r.stats.scene_height * .5f,
                              static_cast<float>(1. / (.17 * r.stats.scene_height * openness)));
            }
            for (auto &[id, model] : r.models) {
                (void)id;
                r.draw_batch(model);
            }
            if (openness > .01) {
                gl::Uniform3f(r.eye_window, 0, 0, 0);
                glDisable(GL_BLEND);
                glDepthFunc(GL_LEQUAL);
            }
            auto &light = r.models.at("fx/streak");
            if (!light.pending.empty()) {
                glDepthMask(GL_FALSE);
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                glEnable(GL_CULL_FACE);
                r.draw_batch(light, true);
                glDisable(GL_CULL_FACE);
                glDisable(GL_BLEND);
                glDepthMask(GL_TRUE);
            }
        }
    }
    gl::BindVertexArray(0);
    if (scaled) {
        if (water_effect) {
            r.water_screen.draw(r.scene_target, camera, width, height, time);
            ++r.stats.draw_calls;
            ++r.stats.triangles;
        } else
            r.scene_target.resolve(width, height);
    }
    r.end_gpu();
    r.stats.submit_ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    const auto error = glGetError();
    if (error != GL_NO_ERROR)
        throw std::runtime_error("OpenGL draw error " + std::to_string(error));
}
void Renderer::screenshot(const std::filesystem::path &path, int width, int height) {
    std::filesystem::create_directories(path.parent_path());
    std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * height * 4),
        row(static_cast<std::size_t>(width) * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    for (int y = 0; y < height / 2; ++y) {
        auto *a = pixels.data() + static_cast<std::size_t>(y) * width * 4;
        auto *b = pixels.data() + static_cast<std::size_t>(height - 1 - y) * width * 4;
        std::memcpy(row.data(), a, row.size());
        std::memcpy(a, b, row.size());
        std::memcpy(b, row.data(), row.size());
    }
    SDL_Surface *surface =
        SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, pixels.data(), width * 4);
    if (!surface || !SDL_SaveBMP(surface, utf8_path(path).c_str())) {
        if (surface)
            SDL_DestroySurface(surface);
        throw std::runtime_error(std::string("Screenshot failed: ") + SDL_GetError());
    }
    SDL_DestroySurface(surface);
}
unsigned Renderer::atlas_texture() const {
    return impl_->ground->atlas;
}
const RenderStats &Renderer::stats() const {
    return impl_->stats;
}
} // namespace curved
