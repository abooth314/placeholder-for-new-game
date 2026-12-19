return function(view,event,manifest)
  local ui=gui(view,manifest);local d=view.viewport;local s=d.font/17;local fmt=string.format
  local ended=view.phase==3;local gold=rgba(235,196,94);local parchment={.93,.89,.78,1}
  if event.type=="activate" then local commands={resume="kilnwater.resume",restart="kilnwater.restart",title="kilnwater.title"};if commands[event.action] then ui.request(commands[event.action]) end end
  local function color(team) local c=view.teams[team+1].color;return {c[1],c[2],c[3],1} end
  local function draw(kind,node)node.kind=kind;node.relative="cursor";ui.add("draw",node)end
  local function score()
    draw("rect",{pos={0,0},p2={156*s,66*s},color=rgba(18,24,19,100),rounding=3*s,filled=true})
    for team=0,1 do local y=3+21*team;local c=color(team);local x=26;local cy=y+8
      draw("rect",{pos={(x-6)*s,(cy-7)*s},p2={(x+6)*s,(cy+3)*s},color=c,rounding=s,filled=true})
      draw("polygon",{points={{(x-6)*s,(cy+2)*s},{(x+6)*s,(cy+2)*s},{x*s,(cy+8)*s}},color=c,filled=true})
      if team==0 then draw("rect",{pos={(x-3)*s,(cy-3)*s},p2={(x+3)*s,(cy+3)*s},color=gold,filled=true});draw("line",{pos={(x-3)*s,(cy-4)*s},p2={(x+3)*s,(cy-4)*s},color=gold,thickness=2*s})
      else for _,offset in ipairs({-3,3}) do draw("line",{pos={(x+offset)*s,(cy+4)*s},p2={x*s,(cy-5)*s},color=gold,thickness=1.7*s}) end end
      draw("text",{pos={94*s,y*s},value=fmt("%d / %d",view.teams[team+1].score,view.target),color=gold,centered=true,round_extent=true})
    end
    draw("circle",{pos={26*s,53*s},radius=6*s,color=gold,segments=16,thickness=1.5*s});draw("line",{pos={26*s,53*s},p2={26*s,49*s},color=gold,thickness=1.2*s});draw("line",{pos={26*s,53*s},p2={29*s,54*s},color=gold,thickness=1.2*s})
    local clock=math.ceil(view.remaining);draw("text",{pos={94*s,45*s},value=fmt("%02d:%02d",math.floor(clock/60),clock%60),color=gold,centered=true,round_extent=true});ui.add("dummy",{size={156*s,66*s}})
  end
  local panel={"no_decoration","no_move","no_saved_settings","always_auto_resize"};local fixed={"no_decoration","no_move","no_saved_settings","always_auto_resize","no_inputs","no_focus_on_appearing"}
  local function window(id,pos,pivot,flags)ui.add("window_begin",{id=id,label="",pos=pos,pivot=pivot,flags=flags or panel})end
  local function map(width,large)
    local height=width*668/1002;ui.add("anchor",{id="map"});ui.add("canvas",{service="map",size={width,height},large=large});ui.add("anchor",{id="map-end"})
    local function ink(kind,node)node.kind=kind;node.relative="anchor";node.anchor="map";ui.add("draw",node)end
    ink("text",{pos={6,4},value="N",color=rgba(246,237,218)})
    if large then
      for i,town in ipairs(view.towns) do ink("text",{pos={town.pos[1]*width,town.pos[2]*height-28},value=town.label,color=color(i-1),centered=true,round_extent=true,background=rgba(22,31,30,237),background_padding={4,2,4,2},rounding=3}) end
      for i,site in ipairs(view.landmarks) do ui.add("hit_target",{id="landmark-"..i,relative="anchor",anchor="map",pos={site.pos[1]*width-7,site.pos[2]*height-7},size={14,14},shape="circle",hint=site.label}) end
      for _,label in ipairs(view.labels) do ink("text",{pos={label.pos[1]*width+5,label.pos[2]*height-6},value=label.label,color=rgba(247,224,166,250)}) end
    end;ui.add("cursor",{anchor="map-end"})
  end
  if ended or view.scores then
    window("results",{d.width*.5,d.height*.49},{.5,.5});ui.text(ended and view.winner>=0 and view.teams[view.winner+1].label.." win" or ended and "Draw" or "Battle standings",{color=ended and view.winner>=0 and color(view.winner) or parchment})
    if ended then ui.text(view.decision==1 and "Elimination target reached" or view.decision==2 and "Time expired" or "Match policy result",{disabled=true}) end
    score();ui.text(fmt("Fighters defeated   %u - %u",view.fighter_kills[1],view.fighter_kills[2]));ui.text(fmt("Guards defeated     %u - %u",view.guard_kills[1],view.guard_kills[2]))
    if ended then ui.add("button",{id="restart",label="New battle",size={153*s,34*s}});ui.add("same_line");ui.add("button",{id="title",label="Return to title",size={178*s,34*s}});ui.add("measure",{id="return",kind="item"})
    else ui.add("button",{id="resume",label="Close standings",size={-1,34*s}}) end;ui.add("window_end")
  elseif view.atlas then
    window("atlas",{d.width*.5,d.height*.5},{.5,.5});ui.text(view.title,{color=parchment});map(math.min(d.width-56*s,(d.height-120*s)/.76,650*s),true);ui.add("button",{id="resume",label="Close map",size={-1,34*s}});ui.add("window_end")
  elseif view.phase~=0 and not view.paused then
    local overlay={"no_decoration","no_move","no_saved_settings","always_auto_resize","no_inputs","no_focus_on_appearing","no_background"}
    window("score",{d.width*.5,9*s},{.5,0},overlay);score();ui.add("window_end")
    if view.opens>0 or view.waiting then window("status",{d.width*.5,d.height*.73},{.5,0},fixed);ui.text(fmt(view.opens>0 and "Battle begins in %.0fs" or "Resurrection in %.0fs",math.ceil(view.opens>0 and view.opens or view.wave)),{color=parchment});ui.add("window_end") end
    window("minimap",{d.width-13*s,d.height-13*s},{1,1},fixed);map(math.min(d.font*8.6,d.width*.2,d.height*.24)*1.12,false)
    if view.actor then ui.text(view.rank>0 and fmt("Rank %u   +%u%%",view.rank,view.rank) or "Recruit",{color=parchment});if view.rank<view.max_rank then ui.text(fmt("%u / %u to next rank",view.honorable%view.kills_per_rank,view.kills_per_rank),{disabled=true}) end end;ui.add("window_end")
  end
  return ui.finish()
end
