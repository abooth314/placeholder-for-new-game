return function(view,event,manifest)
  local ui=gui(view,manifest);local d=view.viewport;local s=d.font/17;local fmt=string.format;local ended=view.phase==3
  local backing=rgba(17,21,25,246);local plate=rgba(35,42,48,254);local light=rgba(242,228,206);local muted=rgba(167,174,175);local gold=rgba(230,184,115);local steel=rgba(177,182,192)
  if event.type=="activate" then local commands={resume="cinderlock.resume",release="cinderlock.release",restart="cinderlock.restart",title="cinderlock.title"};if commands[event.action] then ui.request(commands[event.action]) end end
  local function color(team) if team<0 then return steel end;local c=view.teams[team+1].color;return {c[1],c[2],c[3],1} end
  local function draw(kind,node) node.kind=kind;node.relative="cursor";ui.add("draw",node) end
  local function dispatch(lines)
    local h=lines and 88 or 62;draw("rect",{pos={0,0},p2={640*s,h*s},color=backing,rounding=6*s,filled=true})
    for team=0,1 do
      local x=team==1 and 337 or 12;local c=color(team);local data=view.teams[team+1]
      draw("text",{pos={x*s,7*s},font=17*s,value=data.label,color=c});draw("text",{pos={(x+178)*s,7*s},font=17*s,value=fmt("%d / %d",data.score,view.cap),color=light})
      draw("rect",{pos={x*s,33*s},p2={(x+289)*s,46*s},color=plate,rounding=2*s,filled=true});local fill=289*data.score/view.cap
      if fill>0 then draw("rect",{pos={x*s,33*s},p2={(x+fill)*s,46*s},color=c,rounding=2*s,filled=true}) end
    end
    if lines then for i,cart in ipairs(view.carts) do
      local x=15+(i-1)*210;local c=color(cart.active and cart.owner or -1)
      draw("rect",{pos={x*s,64*s},p2={(x+16)*s,74*s},color=c,rounding=2*s,filled=true})
      for _,wheel in ipairs({3,13}) do draw("circle",{pos={(x+wheel)*s,77*s},radius=2.5*s,color=steel,segments=8,filled=true}) end
      draw("text",{pos={(x+23)*s,58*s},font=15*s,value=cart.name,color=c})
      if cart.active and cart.occupants[1]>0 and cart.occupants[2]>0 then draw("circle",{pos={(x+173)*s,69*s},radius=5*s,color=gold,segments=12,thickness=2*s}) end
    end end;ui.add("dummy",{size={640*s,h*s}})
  end
  local panel={"no_decoration","no_saved_settings","always_auto_resize","no_move"};local readout={"no_decoration","no_saved_settings","always_auto_resize","no_move","no_inputs","no_background"}
  local function window(id,pos,pivot,flags) ui.add("window_begin",{id=id,label="",pos=pos,pivot=pivot,flags=flags or panel}) end
  local function map(w,h,labels) ui.add("canvas",{service="map",size={w,h},scale=s,labels=labels}) end
  if view.phase~=0 and not ended then
    window("dispatch",{d.width*.5,12*s},{.5,0},readout);dispatch(true);ui.add("window_end")
    if not view.atlas then
      window("minimap",{d.width-14*s,d.height-90*s},{1,1},readout);map(235*s,235*.88*s,false);ui.text("["..view.bindings.atlas.."] Route map",{disabled=true});ui.add("window_end")
    end
    if not view.paused and not view.atlas and not view.scores then
      window("orders",{d.width*.5,111*s},{.5,0},{"no_decoration","no_saved_settings","always_auto_resize","no_move","no_inputs"})
      if view.phase==1 then ui.text(fmt("Gates lift in %.0fs",math.ceil(view.countdown))) elseif view.recent then ui.text(view.message) end;ui.add("window_end")
      if view.actor then
        window("control",{d.width*.5,d.height*.72},{.5,0},readout)
        if view.local_control then
          local control=view.local_control
          draw("rect",{pos={0,0},p2={254*s,55*s},color=backing,rounding=5*s,filled=true})
          draw("text",{pos={10*s,7*s},font=15*s,value=control.name,color=light});draw("text",{pos={144*s,7*s},font=13*s,value=fmt("%u / %u in range",control.occupants[1],control.occupants[2]),color=muted})
          draw("rect",{pos={11*s,32*s},p2={243*s,41*s},color=plate,rounding=3*s,filled=true});local dir=control.pressure
          if dir~=0 then draw("rect",{pos={math.min(127,127+116*dir)*s,32*s},p2={math.max(127,127+116*dir)*s,41*s},color=color(dir>0 and 1 or 0),rounding=2*s,filled=true}) end
          for _,marker in ipairs({92.2,127,161.8}) do draw("line",{pos={marker*s,30*s},p2={marker*s,43*s},color=muted,thickness=s}) end
          ui.add("dummy",{size={254*s,55*s}})
        end
        if view.breath then ui.text(fmt("Breath  %.0fs",math.ceil(view.breath.remaining)));ui.add("progress",{value=view.breath.remaining/view.breath.maximum,size={175*s,7*s},label=""}) end;ui.add("window_end")
      end
      if view.points then local p=view.points
        window("points",{d.width*.5,d.height*.66},{.5,1},{"no_decoration","no_saved_settings","always_auto_resize","no_move","no_inputs"})
        if p.operating then ui.text("Throwing "..p.name);ui.add("progress",{value=p.progress,size={210,7},label=""})
        elseif p.cooldown>0 then ui.text(fmt("%s ready in %.0fs",p.name,math.ceil(p.cooldown)))
        elseif p.mounted then ui.text("["..view.bindings.activate.."] Dismount and throw the points") else ui.text("["..view.bindings.activate.."] Send the next cart to "..p.destination) end;ui.add("window_end")
      end
      if view.fallen and view.released then
        window("fallen",{d.width*.5,d.height*.53},{.5,.5});ui.text(fmt("Resurrection wave in %.0fs",math.ceil(view.wave)))
        ui.add("window_end")
      end
    end
  end
  if view.atlas and not ended then
    window("atlas",{d.width*.5,d.height*.52},{.5,.5});ui.text("Haul routes");local w=math.min(d.width*.69,685*s,d.height*.80);map(w,w*.88,true)
    ui.text("Gold line  Active branch     Triangle  Berserking     Cross  Restoration",{disabled=true});ui.add("button",{id="resume",label="Close",size={-1,34*s}});ui.add("window_end")
  elseif view.scores or ended then
    window("results",{d.width*.5,d.height*.49},{.5,.5});ui.text(not ended and "Battle results" or view.winner>=0 and view.teams[view.winner+1].name.." wins" or "Draw");dispatch(false)
    ui.text(fmt("Eliminations  %u  /  %u",view.teams[1].kills,view.teams[2].kills))
    if ended then ui.add("button",{id="restart",label="New match",size={140*s,34*s}});ui.add("same_line");ui.add("button",{id="title",label="Return to title",size={174*s,34*s}})
    else ui.add("button",{id="resume",label="Close",size={-1,34*s}}) end;ui.add("window_end")
  end
  return ui.finish()
end
