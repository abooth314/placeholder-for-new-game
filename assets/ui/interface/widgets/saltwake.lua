local previous_phase=-1
return function(view,event,manifest)
  local ui=gui(view,manifest);local d=view.viewport;local u=d.font/17;local fmt=string.format;local gold=rgba(202,165,85);local ink=rgba(235,225,198);local neutral=rgba(164,162,145)
  local focus=view.phase==3 and previous_phase~=3;if event.type=="refresh" then previous_phase=view.phase end
  if event.type=="activate" then local commands={map="saltwake.map",restart="saltwake.restart",exit="saltwake.exit"};if commands[event.action] then ui.request(commands[event.action]) end end
  local function color(team) if team<0 then return neutral end;local c=view.teams[team+1].color;return {c[1],c[2],c[3],1} end
  local function scores(scale)
    local w=550*scale
    local function draw(kind,node) node.kind=kind;node.relative="cursor";ui.add("draw",node) end
    local function emblem(x,y,r,team,c)
      if team==0 then draw("polygon",{points={{x-r,y-r},{x+r,y-r},{x+r*.8,y+r*.4},{x,y+r},{x-r*.8,y+r*.4}},filled=true,color=c});draw("line",{pos={x,y-r*.6},p2={x,y+r*.5},color=gold,thickness=2})
      else
        draw("polygon",{points={{x,y-r},{x+r,y+r*.75},{x-r,y+r*.75}},filled=true,color=c})
        draw("polygon",{points={{x,y+r},{x+r*.5,y-r*.7},{x-r*.5,y-r*.7}},filled=true,color=c})
      end
    end
    draw("rect",{pos={0,0},p2={w,105*scale},filled=true,color=rgba(20,25,28,235),rounding=6*scale});draw("rect",{pos={0,0},p2={w,105*scale},color=gold,rounding=6*scale})
    for team=0,1 do
      local x=(team==1 and 306 or 36)*scale;local c=color(team);emblem((team==1 and 531 or 19)*scale,22*scale,12*scale,team,c)
      draw("text",{pos={x,9*scale},color=ink,value=view.teams[team+1].label.."   "..view.teams[team+1].score})
      draw("rect",{pos={x,32*scale},p2={x+208*scale,40*scale},color=rgba(56,58,59),rounding=2*scale,filled=true})
      draw("rect",{pos={x,32*scale},p2={x+208*scale*view.teams[team+1].score/view.target,40*scale},color=c,rounding=2*scale,filled=true})
    end
    for i,node in ipairs(view.nodes) do
      local x=(i-.5)*w/#view.nodes;local c=color(node.claim>=0 and node.claim or node.owner)
      draw("circle",{pos={x,62*scale},radius=7*scale,color=c,segments=8,filled=true})
      if node.claim>=0 then draw("circle",{pos={x,62*scale},radius=10*scale,color=gold,segments=14,thickness=2*scale}) end
      draw("text",{pos={x,79*scale},value=node.name,color=c,centered=true,round_extent=true})
    end;ui.add("dummy",{size={w,105*scale}})
  end
  local plain={"no_decoration","no_saved_settings","always_auto_resize"};local overlay={"no_decoration","no_saved_settings","always_auto_resize","no_inputs","no_focus_on_appearing"}
  local function window(id,label,pos,pivot,flags) ui.add("window_begin",{id=id,label=label or "",pos=pos,pivot=pivot,flags=flags or overlay}) end
  local function map(size,large)
    ui.add("anchor",{id="map-origin"});ui.add("canvas",{service="map",size={size,size},large=large});ui.add("anchor",{id="map-end"})
    if large then
      for i,gate in ipairs(view.gates) do
        ui.add("hit_target",{id="gate-"..i,relative="anchor",anchor="map-origin",pos={gate.pos[1]*size-10,gate.pos[2]*size-10},size={20,20},shape="circle",hint=fmt("%s %s gate\n%.0f / %.0f",gate.name,({"Front","West","East"})[gate.kind+1],gate.health,view.gate_health)})
      end;ui.add("cursor",{anchor="map-end"})
    end
  end
  if view.phase~=0 then
    window("scores",nil,{d.width*.5,5*u},{.5,0},{"no_decoration","no_saved_settings","always_auto_resize","no_inputs","no_focus_on_appearing","no_background"});scores(math.min(u,d.width/570));ui.add("window_end")
  end
  if view.map then
    window("atlas","Saltwake map",{d.width*.5,d.height*.54},{.5,.5},plain);ui.text(view.title);map(math.min(d.height*.72,560*u),true);ui.add("button",{id="map",label="Close map",size={-1,0}});ui.add("window_end")
  elseif view.phase==3 then
    menu_begin(ui,view,"saltwake-result",view.winner<0 and "Draw" or view.teams[view.winner+1].name.." wins",5)
    ui.text(fmt("Captures %u   Gates breached %u",view.stats.captures,view.stats.gates));ui.text(fmt("Deaths  Alliance %u / Horde %u",view.stats.deaths[1],view.stats.deaths[2]))
    menu_button(ui,"map","Battle map",focus);menu_button(ui,"restart","New battle");menu_button(ui,"exit","Return to title");ui.add("measure",{id="return",kind="item"});menu_end(ui)
  elseif not view.menu and view.phase~=0 then
    if view.notice~="" then window("notice",nil,{d.width*.5,118*u},{.5,0});ui.text(view.notice);ui.add("window_end") end
    window("context",nil,{d.width*.5,d.height*.76},{.5,.5})
    if view.phase==1 then ui.text(fmt("Battle begins in %.0f",math.ceil(view.countdown)))
    elseif view.player_team>=0 and not view.actor then ui.text(fmt("Resurrection in %.0f",math.ceil(view.respawn)))
    elseif view.actor then
      if view.prompt~="" then ui.text(view.activate.."  "..view.prompt) end
      for _,fraction in ipairs(view.channels) do ui.add("progress",{value=fraction,size={240*u,17*u},label="Opening"}) end
      if view.carrying then ui.text("Seaforium carried") end
    end;ui.add("window_end")
    window("minimap",nil,{d.width-12*u,d.height-12*u},{1,1},{"no_decoration","no_saved_settings","always_auto_resize","no_inputs","no_focus_on_appearing","no_background"})
    map(math.min(d.font*8.6,d.width*.2,d.height*.24)*1.12,false);ui.add("window_end")
  end
  return ui.finish()
end
