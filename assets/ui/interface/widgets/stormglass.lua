return function(view,event,manifest)
  local ui=gui(view,manifest);local d=view.viewport;local s=d.font/17;local fmt=string.format;local ended=view.phase==3
  local ink=rgba(238,238,242);local mute=rgba(191,185,213);local amber=rgba(252,205,128);local panel=rgba(24,20,37,238)
  if event.type=="activate" then local commands={map="stormglass.map",restart="stormglass.restart",title="stormglass.title"};if commands[event.action] then ui.request(commands[event.action]) end end
  local function color(team)if team<0 then return mute end;local c=view.teams[team+1].color;return {c[1],c[2],c[3],1}end
  local function draw(kind,node)node.kind=kind;node.relative="cursor";ui.add("draw",node)end
  local function mark(x,y,r,index,c)
    local function rect(a,b,e,f,col)draw("rect",{pos={x+a*r,y+b*r},p2={x+e*r,y+f*r},color=col or c,filled=true})end
    local function tri(a,b,e,f,g,h)draw("polygon",{points={{x+a*r,y+b*r},{x+e*r,y+f*r},{x+g*r,y+h*r}},color=c,filled=true})end
    local function line(a,b,e,f,t)draw("line",{pos={x+a*r,y+b*r},p2={x+e*r,y+f*r},color=c,thickness=t})end
    if index==0 then tri(0,-1.05,-1,-.1,1,-.1);rect(-.6,-.13,.6,.88);rect(-.83,.62,.83,1);rect(-.14,.4,.14,1,rgba(30,26,39))
    elseif index==1 then tri(.35,-1.2,-.45,.8,.2,.7);tri(-.7,-.24,-1,1,-.12,.5);tri(.9,.15,.15,.84,1,1)
    elseif index==2 then rect(-.6,-.45,.6,.35);rect(-.61,.22,-.16,1);rect(.16,.22,.61,1);line(-.45,-.3,-.82,-1,1.8);line(.45,-.3,.82,-1,1.8);draw("circle",{pos={x,y-r*.1},radius=r*.22,color=rgba(30,26,39),segments=6,filled=true})
    else tri(.45,-1.3,-.33,.72,.33,.72);rect(-.64,.61,.64,1);line(-.28,-.11,.47,-.11,2.1) end
  end
  local function flag(x,y,r,c)
    draw("circle",{pos={x,y},radius=r*1.22,color=rgba(22,17,33,250),segments=12,filled=true});draw("line",{pos={x-r*.53,y-r*.64},p2={x-r*.53,y+r*.74},color=c,thickness=1.4})
    draw("polygon",{points={{x-r*.45,y-r*.68},{x+r*.76,y-r*.35},{x-r*.45,y+r*.09}},color=c,filled=true})
  end
  local function scores(u)
    local brass=rgba(174,147,103,245);local shade=rgba(17,18,25,238)
    for team=0,1 do local left=team==0;local x=(left and 34 or 313)*u;local y=8*u;local bw=226*u;local bh=24*u;local c=color(team);local crest=(left and 17 or 557)*u
      for _,shape in ipairs({{2,15,13,39,brass},{5,11,14,34,c}}) do draw("polygon",{points={{crest,shape[1]*u},{crest+shape[2]*u,shape[3]*u},{crest,shape[4]*u},{crest-shape[2]*u,shape[3]*u}},color=shape[5],filled=true}) end
      mark(crest,18*u,7*u,left and 0 or 3,ink)
      draw("rect",{pos={x-2*u,y-2*u},p2={x+bw+2*u,y+bh+2*u},color=shade,rounding=3*u,filled=true});draw("rect",{pos={x,y},p2={x+bw,y+bh},color=rgba(35,34,46),rounding=2*u,filled=true})
      local fill=bw*view.teams[team+1].score/view.target;if fill>0 then draw("rect",{pos={left and x or x+bw-fill,y},p2={left and x+fill or x+bw,y+bh},color=c,rounding=2*u,filled=true}) end
      draw("rect",{pos={x,y},p2={x+bw,y+bh},color=brass,rounding=2*u,thickness=u});draw("text",{pos={x+bw*.5,y+2*u},value=fmt("%d / %d",view.teams[team+1].score,view.target),color=ink,centered=true,round_extent=true})
      draw("text",{pos={left and x or x+bw,36*u},value=view.teams[team+1].bases.." bases",color=c,align=left and "left" or "right",round_extent=true})
      for i,court in ipairs(view.courts) do local ix=x+((left and 107 or 16)+(i-1)*27)*u;draw("circle",{pos={ix,45*u},radius=10.3*u,color=shade,segments=16,filled=true});if court.contested then draw("circle",{pos={ix,45*u},radius=10.5*u,color=amber,segments=16,thickness=1.2*u}) end;mark(ix,45*u,6.6*u,i-1,court.owner==team and c or rgba(106,103,116,235)) end
    end
    flag(287*u,17*u,11*u,view.flag.state==1 and color(view.flag.team) or amber)
    for i,court in ipairs(view.courts) do draw("text",{pos={(i-.5)*574*u/#view.courts,64*u},value=court.name,color=color(court.owner),centered=true,round_extent=true}) end;ui.add("dummy",{size={574*u,83*u}})
  end
  local plain={"no_decoration","no_saved_settings","no_move","always_auto_resize"};local overlay={"no_decoration","no_saved_settings","no_move","always_auto_resize","no_inputs","no_focus_on_appearing"}
  local function window(id,pos,pivot,flags)ui.add("window_begin",{id=id,label="",pos=pos,pivot=pivot,flags=flags or plain})end
  local function map(size,large)
    local width=size*view.aspect;ui.add("anchor",{id="map"});ui.add("canvas",{service="map",size={width,size},large=large});ui.add("anchor",{id="map-end"})
    local function text(node)node.kind="text";node.relative="anchor";node.anchor="map";ui.add("draw",node)end
    local function hint(id,pos,r,label)ui.add("hit_target",{id=id,relative="anchor",anchor="map",pos={pos[1]*width-r,pos[2]*size-r},size={r*2,r*2},shape="circle",hint=label})end
    text({pos={8,6},value="N",color=ink})
    if large then
      for i,court in ipairs(view.courts) do text({pos={court.pos[1]*width,court.pos[2]*size+(i<=2 and -34 or 13)},value=court.name,color=color(court.owner),centered=true,round_extent=true,background=panel,background_padding={5,2,5,3},rounding=4});hint("court-"..i,court.pos,14,fmt("%s\nAurora %d   Cinder %d",court.contested and "Contested" or court.owner<0 and "Neutral" or view.teams[court.owner+1].label,court.population[1],court.population[2])) end
      for i,team in ipairs(view.teams) do hint("start-"..i,team.start,12,team.label.." launch and fallback graveyard") end
      hint("flag",view.flag.pos,15,view.flag.state==1 and "Pennant carrier" or "Central pennant");for i,supply in ipairs(view.supplies) do hint("supply-"..i,supply.pos,6.5,supply.name) end
    end;ui.add("cursor",{anchor="map-end"})
  end
  if view.phase~=0 then local flags={"no_decoration","no_saved_settings","no_move","always_auto_resize","no_inputs","no_focus_on_appearing","no_background"};window("scores",{d.width*.5,5*s},{.5,0},flags);scores(math.min(s,d.width/547));ui.add("window_end") end
  if view.map then window("map",{d.width*.5,d.height*.55},{.5,.5});ui.text("Stormglass Reach");map(math.min(d.width*.76,d.height*.70,553*s),true);ui.add("button",{id="map",label="Close map",size={-1,0}});ui.add("window_end")
  elseif ended then menu_begin(ui,view,"results",view.winner<0 and "Draw" or view.teams[view.winner+1].name.." wins",3);menu_button(ui,"map","Battle map");menu_button(ui,"restart","New battle");menu_button(ui,"title","Return to title");ui.add("measure",{id="return",kind="item"});menu_end(ui)
  elseif view.phase~=0 and not view.menu then
    if view.notice~="" then window("notice",{d.width*.5,116*s},{.5,0},overlay);ui.text(view.notice);ui.add("window_end") end
    local size=math.min(d.font*8.6,d.width*.2,d.height*.24)*1.12
    window("minimap",{d.width-13*s,d.height-13*s},{1,1},{"no_decoration","no_saved_settings","no_move","always_auto_resize","no_inputs","no_focus_on_appearing","no_background"});map(size,false);ui.add("window_end")
    if view.nearby or view.action~=0 or view.waiting or view.phase==1 then
      window("context",{d.width*.5,d.height*.72},{.5,.5},overlay)
      if view.phase==1 then ui.text(fmt("Gates open in %.0f",math.ceil(view.countdown))) end;if view.waiting then ui.text(fmt("Resurrection in %.0f",math.ceil(view.respawn))) end
      if view.nearby then local c=view.courts[view.nearby+1];ui.text(fmt("%s  %d : %d",c.name,c.population[1],c.population[2]));local w=218*s;local h=7*s;local mid=w*.5;draw("rect",{pos={0,0},p2={w,h},color=rgba(61,52,79),rounding=2*s,filled=true});local reach=c.control*w*.5;if math.abs(reach)>.5 then draw("rect",{pos={math.min(mid,mid-reach),0},p2={math.max(mid,mid-reach),h},color=color(reach>0 and 0 or 1),rounding=2*s,filled=true}) end;draw("line",{pos={mid,-1},p2={mid,h+1},color=ink,thickness=1.3});ui.add("dummy",{size={w,h+2*s}}) end
      if view.channel then ui.add("progress",{value=view.channel,size={218*s,15*s},label="Claiming pennant"}) elseif view.action~=0 then ui.text(view.activate.."  "..(view.action==3 and "Drop pennant" or "Claim pennant")) end;ui.add("window_end")
    end
  end
  return ui.finish()
end
