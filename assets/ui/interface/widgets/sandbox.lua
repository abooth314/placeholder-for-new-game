return function(view,event,manifest)
  local ui=gui(view,manifest);local d=view.viewport;local f=d.font;local m=f*.7;local fmt=string.format
  local actor_view=view.character or view.spectating;local drill=view.drill and not actor_view
  local status=view.arena and not actor_view and view.arena_height or ((actor_view and (view.arena and 4.5 or 1.9) or 6.4)*f+d.window_padding[2]*2)
  local top=drill and m or m*2+status;local height=math.max(f*3,d.height-top-m);local side=math.min(f*14.4,d.width*.32)
  ui.plan.output={top=top,side_width=side,maps=view.maps};local flags={"no_title_bar","no_resize","no_collapse","no_move","no_saved_settings","no_focus_on_appearing"}
  local function shortcut(label,key) return label.." ["..view.bindings[key].."]" end
  local function button(id,label,small,size) ui.add(small and "small_button" or "button",{id=id,label=label,size=size or {-1,0}}) end
  local function window(id,label,pos,size,extra)
    local values={id=id,label=label,pos=pos,size=size,flags=flags};if extra then for k,v in pairs(extra) do values[k]=v end end;ui.add("window_begin",values)
  end
  local function pool(label,current,maximum,color)
    ui.add("value_bar",{label=label,value=fmt("%.0f / %.0f",current,maximum),fraction=current/math.max(1,maximum),color=color,label_width=3.85,label_reserve="Sprinting",value_reserve="10000 / 10000"})
  end
  local gold={1,.84,.49,1};local neutral={.88,.76,.49,1}
  local function tint(c) return {c[1],c[2],c[3],1} end
  local function atlas(size,full,watch) ui.add("canvas",{service="atlas",size={size,size},full_map=full,watch=watch}) end
  if event.type=="activate" then
    local toggles={menu="menu",council="council",atlas="atlas",maps="maps",diplomacy="diplomacy",inspector="inspector",help="help",pause="pause",["atlas-close"]="atlas"}
    local camera={camera="first-person",release="possess",focus="focus",overview="overview",fly="free",watch="watch",["spectator-stop"]="stop-spectating"}
    if toggles[event.action] then ui.request("sandbox.toggle",{command=toggles[event.action]})
    elseif camera[event.action] then ui.request("sandbox.camera",{command=camera[event.action]})
    elseif event.action=="speed" then ui.request("sandbox.speed",{value=event.value})
    elseif event.action=="visit" then ui.request("sandbox.visit",{team=event.value})
    elseif event.action=="site" then ui.request("sandbox.select",{id=event.value,command="site"})
    elseif event.action=="inspect-object" or event.action=="center" or event.action=="follow" or event.action=="spectate" then
      if view.object then ui.request("sandbox.select",{id=view.object.id,command=event.action=="inspect-object" and "inspect" or event.action}) end
    elseif event.action=="map-close" then ui.request("sandbox.maps")
    elseif event.action=="curvature-reset" then ui.request("sandbox.curvature",{reset=true})
    elseif event.action=="curvature-flat" then ui.request("sandbox.curvature",{value=0})
    elseif event.action=="map-enter" then ui.request("sandbox.map",{map=event.value}) end
  elseif event.type=="change" then
    if event.action=="pan" then ui.request("sandbox.pan",event.value)
    elseif event.action=="speed" then ui.request("sandbox.speed",{value=event.value})
    elseif event.action=="curvature" then ui.request("sandbox.curvature",{value=event.value})
    elseif event.action=="seed" then ui.request("sandbox.seed",{value=event.value}) end
  elseif event.type=="close" and event.action=="map-close" then ui.request("sandbox.maps") end
  local highest=0;for _,team in ipairs(view.teams) do highest=math.max(highest,team.kills) end
  if view.atlas then
    local margin=f*.75;local header=f+d.frame_padding[2]*2+d.item_spacing[2]+d.window_padding[2]*2
    local size=math.min(d.height-margin*2-header,d.width*.59)
    local sidebar=math.min(f*17,d.width-margin*2-size-d.window_padding[1]*2-d.item_spacing[1])
    local w=size+sidebar+d.window_padding[1]*2+d.item_spacing[1];local h=size+header
    ui.add("draw",{kind="rect",relative="screen",layer="background",pos={0,0},p2={d.width,d.height},color=rgba(6,14,12,176),filled=true})
    window("tactical-map","Tactical map",{(d.width-w)*.5,(d.height-h)*.5},{w,h})
    ui.text(view.map_name,{align_frame=true});ui.add("same_line",{align="right",label=shortcut("Close","atlas")});button("atlas-close",shortcut("Close","atlas"),false,{0,0})
    atlas(size,true,false);ui.add("same_line");ui.add("child_begin",{id="map-ownership",size={sidebar,size}})
    ui.add("separator_text",{value=view.scenery and "Castles" or "Faction kills"})
    for _,keep in ipairs(view.keeps) do local team=view.teams[keep.team+1]
      ui.text(team.label,{color=tint(team.color)});ui.add("same_line");ui.text(fmt("%u kills%s",team.kills,view.scenery and keep.ruined and "  |  Ruined" or ""),{color=team.kills>0 and team.kills==highest and gold or nil,disabled=not(team.kills>0 and team.kills==highest)})
    end
    if view.scenery then ui.add("separator_text",{value="Outposts"}) end
    for _,site in ipairs(view.sites) do
      if not view.possessed and not view.spectating and not view.respawning then ui.add("selectable",{id="site-"..site.id,label=site.name,selected=site.selected,action="site",value=site.id}) else ui.text(site.name,{wrap=true}) end
      if site.owner<0 then ui.text("Unoccupied",{disabled=true}) else local team=view.teams[site.owner+1];ui.text(fmt("%s  |  %u guards%s",team.label,site.defenders,site.under_attack and "  |  Under attack" or ""),{color=tint(team.color)}) end
    end
    ui.add("child_end");ui.add("window_end");return ui.finish()
  end
  if actor_view then
    window("character-controls","Character controls",{m,m},nil,{alpha=.90,flags={"no_title_bar","no_resize","no_collapse","no_move","no_saved_settings","no_focus_on_appearing","always_auto_resize"}})
    button("menu",shortcut("Menu","menu"),true);ui.add("same_line");button("council",shortcut("Council","council"),true);ui.add("same_line");button("atlas",shortcut("Map","atlas"),true)
    if view.paused then ui.add("same_line");button("pause",shortcut("Resume","pause"),true) end
    if view.actor then
      button("camera",shortcut(view.first_person and "Third person" or "First person","camera"),true);ui.add("same_line");button("release",shortcut("Release","possess"),true)
      if view.noclip then ui.text("Noclip",{disabled=true}) else actor_action(ui,view.actor,true,view.bindings.secondary) end
    end
    if view.arena and not view.spectating and view.lives~=-1 then ui.text(fmt("%d %s left",view.lives,view.lives==1 and "life" or "lives"),{disabled=true}) end
    if view.arena and view.spectated_actor then
      button("camera",shortcut(view.first_person and "Third person" or "First person","camera"),true);ui.add("same_line",{if_fits_label="Stop spectating"});button("spectator-stop","Stop spectating",true)
      ui.add("tooltip_begin");ui.text("Spectating "..view.spectated_actor.name);actor_action(ui,view.spectated_actor,false)
      if view.spectated_actor.primary_cooldown>0 then ui.text(fmt("Primary cooldown  %.1fs",view.spectated_actor.primary_cooldown)) end
      if view.spectated_actor.secondary_cooldown>0 then ui.text(fmt("Secondary cooldown  %.1fs",view.spectated_actor.secondary_cooldown)) end
      ui.add("tooltip_end")
    end
    ui.add("measure",{id="controls"});ui.add("window_end")
    if not view.drill and not view.council and not view.inspector then
      local size=math.min(f*8.6,d.width*.2,d.height*.24)*1.12;local pad=d.window_padding
      window("minimap","Minimap",{d.width-m-size-pad[1]*2,m*2+view.counter[2]},{size+pad[1]*2,size+pad[2]*2},{alpha=.92,flags={"no_title_bar","no_resize","no_collapse","no_move","no_saved_settings","no_focus_on_appearing","no_inputs","no_scrollbar"}})
      atlas(size,false,false);ui.add("window_end")
    end
  elseif not drill and not view.arena then
    window("battle-status","Battle status",{m,m},{d.width-m*3-view.counter[1],status})
    ui.add("table_begin",{id="kingdom-status",columns=#view.teams+1,flags={"sizing_stretch_same"}});ui.add("table_column")
    ui.text(view.map_name,{wrap=true});ui.text(view.geometry)
    local clock=fmt("%02d:%02d",math.floor(view.time/60),math.floor(view.time)%60);local state=view.paused and "PAUSED" or "LIVE"
    ui.text(clock.."  "..state,{fit_labels={clock.."  "..state,clock},fit_tail=state})
    for _,team in ipairs(view.teams) do
      ui.add("table_column");local leads=team.kills>0 and team.kills==highest;if leads then ui.add("table_background",{target="cell",color=rgba(174,133,51,54)}) end
      ui.text(team.label,{wrap=true,color=tint(team.color)});ui.text(fmt("%u kills",team.kills),{color=leads and gold or nil});ui.text(fmt("%u alive",team.alive),{disabled=true})
      ui.add("small_button",{id="visit-"..team.id,label="Visit",fit_labels={view.scenery and "Visit fortress" or "Visit deployment","Visit","Go"},action="visit",value=team.id})
      ui.add("tooltip_begin");ui.text("Visit "..team.label..(view.scenery and " fortress" or " deployment area"));ui.add("tooltip_end")
    end
    ui.add("table_end");ui.add("window_end")
  end
  if not actor_view then
    window("battle-controls","Battle controls",{m,top},{side,height})
    button("menu",shortcut("Menu","menu"));button("atlas",shortcut("Tactical map","atlas"))
    if not drill then if not view.arena then button("maps",shortcut("Battlefields","maps"));button("diplomacy",shortcut("Diplomacy","diplomacy")) end;button("council",shortcut("War council","council")) end
    button("inspector",shortcut("Inspector","inspect"));button("help",shortcut("Field guide","help"));ui.add("separator_text",{value="Time"});button("pause",shortcut(view.paused and "Resume" or "Pause","pause"))
    if view.drill then
      local options={};for _,speed in ipairs({.5,1,2,4,8,12,16,20}) do table.insert(options,{id=speed,label=fmt("%gx",speed)}) end
      ui.add("item_width",{value=-1});ui.add("select",{id="speed",label="",action="speed",value=view.test_speed,options=options});ui.add("tooltip_begin");ui.text("Simulation speed");ui.add("tooltip_end")
    else
      ui.add("table_begin",{id="simulation-speed",columns=4,flags={"sizing_stretch_same"}})
      for _,speed in ipairs({.5,1,2,4}) do ui.add("table_column");ui.add("button",{id="speed-"..speed,label=fmt("%gx",speed),size={-1,0},action="speed",value=speed}) end;ui.add("table_end")
    end
    if view.bindings.fast~="" then ui.text(view.bindings.fast.."  Unrendered fast-forward",{disabled=true}) end
    ui.add("collapsing_begin",{id="camera-options",label="Camera"});button("focus",shortcut("Find battle","focus"));button("overview",shortcut("Overview","overview"));button("fly",shortcut(view.free and "Ground" or "Fly","freecam"));ui.add("collapsing_end")
    ui.add("collapsing_begin",{id="tactical-atlas",label="Tactical atlas",default_open=not drill and d.height>f*38})
    local size=math.min(f*11,side-d.window_padding[1]*2);atlas(size,true,true)
    ui.add("hit_target",{id="pan-atlas",action="pan",relative="item",pos={0,0},size={size,size},drag=true})
    if view.waystations then ui.text("Diamonds mark waystations",{disabled=true}) end;ui.add("collapsing_end")
    ui.text(view.flat and fmt("Seed %u",view.seed) or fmt("L %.0f m | Seed %u",view.radius,view.seed),{wrap=true})
    if view.message~="" then ui.add("separator");ui.text(view.message,{wrap=true}) end;ui.add("window_end")
  elseif not view.spectating and not view.council and not view.inspector and not view.possessed then
    window("fallen-character","Character",{m,d.height-m},{math.min(f*19,d.width*.51),0},{pivot={0,1},alpha=.94,flags={"no_title_bar","no_resize","no_collapse","no_move","no_saved_settings","no_focus_on_appearing","always_auto_resize"}})
    ui.text("You have fallen",{color=neutral})
    if view.respawning then ui.text(fmt("Respawn in %.1f s at %s",view.respawn,view.home),{wrap=true}) else button("watch",view.arena and "Spectate" or "Watch the war",true) end;ui.add("window_end")
  end
  if view.maps then
    ui.add("popup_open",{id="battlefields",label="Choose your battlefield",modal=true})
    ui.add("popup_begin",{id="battlefields",label="Choose your battlefield",modal=true,action="map-close",pos={d.width*.5,d.height*.5},pivot={.5,.5},size={math.min(f*39,d.width-m*2),math.min(f*28,d.height-m*2)},flags={"no_resize"}})
    ui.text("World curvature",{align_frame=true});ui.add("same_line",{if_fits_label="Use map defaults",align="right",label="Use map defaults"});ui.add("disabled_begin",{value=view.curvature_default});button("curvature-reset","Use map defaults",true);ui.add("disabled_end")
    ui.text(view.curvature_default and "Map defaults" or view.curvature_label);ui.add("item_width",{value=-1});ui.add("slider",{id="curvature",label="",value=view.curvature,min=-64,max=64,integer=true,format="",no_input=true,center_snap=true})
    ui.text("Hyperbolic",{disabled=true});ui.add("same_line",{align="center",label="Flat",text_only=true});ui.text("Flat",{disabled=true,clickable=true,id="curvature-flat"});ui.add("same_line",{align="right",label="Spherical",text_only=true});ui.text("Spherical",{disabled=true})
    ui.text("World seed");ui.add("item_width",{value=-1});ui.add("number_input",{id="seed",label="",action="seed",value=view.map_seed,min=1,max=99999999})
    for _,map in ipairs(view.maps_list) do ui.add("separator");ui.text(map.name,{color={.86,.75,.48,1}});ui.text(map.description,{wrap=true});ui.add("button",{id="map-"..map.id,label="Enter battlefield",size={-1,0},action="map-enter",value=map.id,close_popup=true}) end
    ui.add("button",{id="map-close",label="Return to battle",close_popup=true});ui.add("popup_end")
  end
  local object=view.object
  if object then
    local w=math.min(f*21,d.width*.43);local h=view.character and f*6+d.window_padding[2]*2 or math.min(height,f*22)
    window("selected-object","Selected object",{d.width-w-m,d.height-h-m},{w,h})
    if not view.character then
      if object.animal then ui.text("Neutral",{color=neutral}) elseif object.faction>=0 then local team=view.teams[object.faction+1];ui.text(team.name,{color=tint(team.color)}) end
    end
    ui.text(object.name,{single_line=view.character,wrap=not view.character})
    if object.actor and not view.character and not object.animal then
      local actor=object.actor;ui.text("Armor: "..actor.armor)
      local labels={"Health","Mana","Stamina","Rage","Focus","Energy"};local colors={{.36,.76,.34,1},{.33,.63,.90,1},{.22,.78,.77,1},{1,0,0,1},{1,.48,0,1},{1,1,0,1}}
      for _,row in ipairs(actor.pools) do if not row.empty and row.maximum>0 then pool(row.sprinting and "Sprinting" or labels[row.kind+1],row.current,row.maximum,colors[row.kind+1]) else ui.add("dummy",{size={0,f}}) end end
      ui.text(fmt("%s  |  Morale %.0f%%",actor.state,actor.morale*100),{wrap=true});ui.text(fmt("%s %.0f  |  Range %.1f m",actor.heals and "Healing" or actor.damage_type,actor.damage,actor.range),{wrap=true})
      ui.text(fmt("Speed %.2f m/s  |  Cooldown %.2f s",actor.speed,actor.cooldown),{wrap=true});button("release",shortcut("Possess character","possess"))
      if object.can_spectate then button("spectate","Spectate actor") end;button("follow","Follow")
    elseif object.max_health>0 then pool("Health",object.health,object.max_health,{.36,.76,.34,1}) end
    if not view.character then button("center","Center camera") end;button("inspect-object","Inspect",view.character);ui.add("window_end")
  end
  return ui.finish()
end
