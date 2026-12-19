return function(view,event,manifest)
  local ui=gui(view,manifest);local d=view.viewport;local f=d.font;local u=f/17;local fmt=string.format;local pale={.94,.86,.68,1};local ended=view.phase==3
  if event.type=="activate" then local commands={resume="gulch.resume",restart="gulch.restart",title="gulch.title"};if commands[event.action] then ui.request(commands[event.action]) end end
  local function color(team) local c=view.teams[team+1].color;return {math.min(c[1]+.12,1),math.min(c[2]+.12,1),math.min(c[3]+.12,1),1} end
  local panel={"no_decoration","no_saved_settings","no_move","always_auto_resize"};local fixed={"no_decoration","no_saved_settings","no_move","always_auto_resize","no_inputs","no_focus_on_appearing"}
  local function window(id,pos,pivot,flags,extra)
    local node={id=id,label="",pos=pos,pivot=pivot,flags=flags or fixed};if extra then for k,v in pairs(extra) do node[k]=v end end;ui.add("window_begin",node)
  end
  local function scores()
    local rim=rgba(148,122,69);local gold=rgba(242,218,164);local fills={rgba(30,43,68,240),rgba(68,30,29,240)}
    local function draw(kind,fields) fields.kind=kind;fields.relative="cursor";ui.add("draw",fields) end
    local function text(value,x,y,size,ink,limit)
      draw("text",{value=value,pos={(x+1)*u,(y+1)*u},font=size*u,centered=true,color=rgba(0,0,0,235),limit=limit*u,fit_vertical=false})
      draw("text",{value=value,pos={x*u,y*u},font=size*u,centered=true,color=ink,limit=limit*u,fit_vertical=false})
    end
    for team=0,1 do
      local x=team*190;local ink=color(team);local data=view.teams[team+1];local state=data.flag
      draw("rect",{pos={x*u,2*u},p2={(x+190)*u,71*u},color=fills[team+1],rounding=4*u,filled=true})
      draw("rect",{pos={x*u,2*u},p2={(x+190)*u,71*u},color=rim,rounding=4*u})
      draw("line",{pos={(x+12)*u,29*u},p2={(x+178)*u,29*u},color=rim,thickness=u})
      text(data.label,x+93,6,14,gold,136);text(view.goal==-1 and tostring(data.score) or fmt("%u / %u",data.score,view.goal),x+95,29,23,gold,116)
      text(({"At base","Carried","Dropped","Resetting"})[state+1],x+95,55,12,rgba(220,219,203),130)
      local flag_x=x+(team==0 and 18 or 170);draw("line",{pos={flag_x*u,35*u},p2={flag_x*u,58*u},color=gold,thickness=1.5*u})
      if state~=3 then
        local drop=state==2 and 7 or 0;draw("polygon",{points={{(flag_x+1)*u,(35+drop)*u},{(flag_x+14)*u,(37+drop)*u},{(flag_x+12)*u,(47+drop)*u},{(flag_x+1)*u,(45+drop)*u}},color=ink,filled=true})
        if state==1 then draw("polygon",{points={{(flag_x+5)*u,29*u},{(flag_x+11)*u,29*u},{(flag_x+8)*u,24*u}},color=gold,filled=true}) end
      end
    end
    if view.goal==-1 then text("Unlimited captures",190,73,12,gold,260) end
    ui.add("dummy",{size={380*u,(view.goal==-1 and 92 or 73)*u}})
  end
  local function map(w,h,large)
    ui.add("anchor",{id="map-origin"});ui.add("canvas",{service="map",size={w,h},large=large});ui.add("anchor",{id="map-end"})
    if large then
      for i,hint in ipairs(view.map_hints) do
        local r=hint.kind=="lane" and 13 or hint.kind=="roof" and 10 or hint.kind=="grave" and 9 or 7
        local label=hint.kind=="lane" and ({"Tunnel","Ramp","Graveyard path"})[hint.lane+1] or hint.kind=="roof" and "Tunnel side exit to roof" or hint.kind=="grave" and view.teams[hint.team+1].label.." graveyard" or ({"Speed","Restoration","Fury"})[(hint.type or 0)+1]
        ui.add("hit_target",{id="map-hint-"..i,relative="anchor",anchor="map-origin",pos={hint.pos[1]*w-r,hint.pos[2]*h-r},size={r*2,r*2},shape="circle",hint=label})
      end
      for _,hall in ipairs(view.map_halls) do
        ui.add("draw",{kind="text",relative="anchor",anchor="map-origin",pos={hall.pos[1]*w,hall.pos[2]*h+(hall.team==0 and -25 or 8)},centered=true,value=hall.name,color=color(hall.team),background=rgba(21,24,23,218),background_padding={4,2,4,0},rounding=3})
      end
      ui.add("cursor",{anchor="map-end"})
    end
  end
  if view.phase~=0 and not ended then
    window("scores",{d.width*.5,12*u},{.5,0},{"no_decoration","no_saved_settings","no_move","always_auto_resize","no_inputs","no_focus_on_appearing","no_background"});scores();ui.add("window_end")
    if not view.map and not view.paused and not view.scores then
      local buffs=false;for _,value in ipairs(view.buffs) do buffs=buffs or (view.actor and value>0) end
      if not view.spectator and (not view.actor or buffs) then
        window("actor",{17*u,d.height-14*u-(view.actor and f*7.5 or 0)},{0,1},fixed,{min_size={278*u,0},max_size={400*u,d.height*.5}})
        if view.actor then for i,value in ipairs(view.buffs) do if value>0 then ui.text(fmt("%s  %.0fs",({"Speed","Restoration","Fury"})[i],math.ceil(value))) end end
        elseif view.player_team>=0 then ui.text(fmt("Resurrection in %.0fs",math.ceil(view.respawn))) else ui.text("Watching battle");ui.text(view.bindings.atlas.."  Battle map",{disabled=true}) end;ui.add("window_end")
      end
      window("minimap",{d.width-14*u,d.height-14*u},{1,1});map(129*u*1.12,200*u*1.12,false);ui.add("window_end")
      if view.countdown>0 or view.recent or view.flag_action~=0 then
        window("callout",{d.width*.5,d.height*.82},{.5,0})
        if view.countdown>0 then ui.text(fmt("Gates open in %.0fs",math.ceil(view.countdown)),{color=pale}) elseif view.recent then ui.text(view.message,{color=pale}) end
        if view.flag_action~=0 then
          ui.text(view.bindings.activate.."  "..({"Take flag","Return flag","Drop flag"})[view.flag_action])
          if view.flag_action==3 then ui.text(view.own_away and "Your flag must be home to score" or "Return to your flag room",{disabled=true}) end
        end;ui.add("window_end")
      end
      if view.reading then
        window("chat-reading",{16,14},nil,{"no_decoration","no_saved_settings","no_move","always_auto_resize","no_inputs","no_focus_on_appearing","no_background"})
        ui.text("Chat · "..view.reading.sender.." — "..view.reading.text,{wrap=true,wrap_at=d.window_padding[1]+math.min(28*f,d.width*.29),color={.75,.88,.81,view.reading.opacity}});ui.add("window_end")
      end
    end
  end
  if view.map and not ended then
    window("atlas",{d.width*.5,d.height*.52},{.5,.5},panel);ui.text("Battle map",{color=pale});local h=math.min(d.height-171*u,552*u);map(h*view.aspect,h,true)
    ui.add("button",{id="resume",label="Close",size={-1,33*u}});ui.add("window_end")
  elseif view.scores or ended then
    window("results",{d.width*.5,d.height*.46},{.5,.5},panel);ui.text(ended and view.message or "Scoreboard",{color=pale});scores()
    ui.text(fmt("Eliminations  %u - %u",view.teams[1].kills,view.teams[2].kills))
    if ended then ui.add("button",{id="restart",label="New battle",size={132*u,35*u}});ui.add("same_line");ui.add("button",{id="title",label="Return to title",size={145*u,35*u}})
    else ui.add("button",{id="resume",label="Close",size={-1,34*u}}) end;ui.add("window_end")
  end
  return ui.finish()
end
