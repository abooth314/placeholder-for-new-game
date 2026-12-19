local site_shapes={
  {{-8,-7},{-4,-7},{-4,1},{-2,4},{2,4},{4,1},{4,-7},{8,-7},{8,2},{6,6},{3,8},{-3,8},{-6,6},{-8,2}},
  {{-9,-5},{9,-5},{7,-2},{3,0},{2,4},{6,5},{6,7},{-6,7},{-6,5},{-2,4},{-3,1},{-7,-1}},
  {{-9,-1},{0,-8},{9,-1},{7,-1},{7,7},{2,7},{2,2},{-2,2},{-2,7},{-7,7},{-7,-1}},
  {{-2,-8},{2,-9},{3,-6},{7,-6},{7,-2},{9,0},{7,3},{7,7},{3,7},{0,9},{-2,7},{-6,7},{-6,3},{-9,1},{-7,-2},{-7,-6},{-4,-6}},
  {{-8,-4},{-4,-8},{2,-8},{7,-5},{9,0},{5,-2},{2,-3},{-3,8},{-6,7},{-1,-4},{-5,-5}}}
local shields={{{0,-14},{11,-10},{10,2},{7,8},{0,14},{-7,8},{-10,2},{-11,-10}},{{0,-12},{11,-14},{9,-7},{11,-2},{7,7},{0,14},{-7,7},{-11,-2},{-9,-7},{-11,-14}}}
local emblems={{{-6,-6},{-3,-6},{-3,-3},{-1,-3},{-1,-6},{1,-6},{1,-3},{3,-3},{3,-6},{6,-6},{6,-1},{4,0},{4,6},{-4,6},{-4,0},{-6,-1}},{{0,-8},{5,-2},{2,-3},{2,2},{6,0},{6,3},{0,7},{-6,3},{-6,0},{-2,2},{-2,-3},{-5,-2}}}
return function(view,event,manifest)
  local ui=gui(view,manifest);local d=view.viewport;local f=d.font;local u=f/17;local fmt=string.format
  local gold={.96,.79,.43,1};local neutral={.83,.78,.60,1};local ended=view.phase==3
  local function color(team)
    if team<0 or team>=#view.teams then return neutral end
    local c=view.teams[team+1].color;return {math.min(c[1]+.09,1),math.min(c[2]+.09,1),math.min(c[3]+.09,1),1}
  end
  if event.type=="activate" then
    local commands={resume="coppermere.resume",restart="coppermere.restart",title="coppermere.title"}
    if commands[event.action] then ui.request(commands[event.action]) elseif event.action=="focus" then ui.request("coppermere.focus",{site=event.value}) end
  end
  ui.add("style_begin",{colors={window_bg={.075,.10,.083,.94},border={.48,.44,.33,.9},text={.95,.93,.86,1},text_disabled={.73,.72,.65,1},button={.25,.28,.20,1},button_hovered={.37,.41,.27,1},plot_histogram=gold}})
  local function draw(kind,values)
    values.kind=kind;values.relative="screen";values.layer="background";ui.add("draw",values)
  end
  local function symbol(points,x,y,unit,ink,edge)
    local p={};for _,point in ipairs(points) do table.insert(p,{x+point[1]*unit,y+point[2]*unit}) end
    if edge then draw("polygon",{points=p,color=edge,thickness=2.2*unit}) end;draw("polygon",{points=p,color=ink,filled=true})
  end
  local scale=math.min(u,d.width/290)
  for team=0,1 do
    local blue=team==0;local side=blue and -1 or 1;local inner=d.width*.5+side*6*scale;local outer=inner+side*103*scale
    local lo=math.min(inner,outer);local hi=math.max(inner,outer);local c=color(team);local score=view.teams[team+1].resources
    draw("rect",{pos={lo-scale,13*scale},p2={hi+scale,36*scale},color=rgba(12,14,13,240),rounding=4*scale,filled=true})
    draw("rect",{pos={lo,14*scale},p2={hi,34*scale},color=rgba(21,24,25,239),rounding=3*scale,filled=true})
    if score>0 then
      local length=(hi-lo-4*scale)*score/view.cap;local left=blue and lo+2*scale or hi-2*scale-length
      local light={c[1]*.86,c[2]*.86,c[3]*.86,1};local dark={c[1]*.44,c[2]*.44,c[3]*.44,1}
      draw("gradient",{pos={left,16*scale},p2={left+length,32*scale},inks={light,light,dark,dark}})
    end
    draw("rect",{pos={lo,14*scale},p2={hi,34*scale},color=rgba(154,134,100,237),rounding=3*scale,thickness=scale})
    local text=fmt("%u/%u",score,view.cap)
    draw("text",{pos={(lo+hi)*.5,16*scale+scale},font=16*scale,centered=true,value=text,color=rgba(8,10,11)})
    draw("text",{pos={(lo+hi)*.5,16*scale},font=16*scale,centered=true,value=text,color=rgba(248,242,226)})
    local x=outer+side*9*scale;local y=24*scale
    symbol(shields[team+1],x,y,scale,rgba(180,151,101),rgba(13,14,14,248))
    symbol(shields[team+1],x,y,scale*.84,{c[1]*.4,c[2]*.4,c[3]*.4,1})
    symbol(emblems[team+1],x,y-scale,scale,rgba(235,219,174))
    local slot=0
    for i,site in ipairs(view.sites) do
      local contested=site.attacker>=0;local owner=contested and site.attacker or site.owner
      if owner==team then
        local at=inner+side*(9+19*slot)*scale;slot=slot+1;local ink={c[1],c[2],c[3],contested and .60 or 1};local shadow=rgba(12,17,18,254)
        if contested then
          draw("circle",{pos={at,46*scale},radius=9*scale,color=shadow,filled=true,segments=16})
          draw("circle",{pos={at,46*scale},radius=8.7*scale,color=rgba(233,188,99,245),thickness=1.15*scale,segments=16})
        end
        symbol(site_shapes[i],at,46*scale,scale*(contested and .69 or .91),ink,shadow)
        if i==4 then draw("circle",{pos={at,46*scale},radius=1.6*scale,color=shadow,filled=true,segments=8}) end
      end
    end
  end
  local base={"no_decoration","no_saved_settings","no_move"};local fixed={"no_decoration","no_saved_settings","no_move","no_inputs","no_focus_on_appearing"}
  local overlay={"no_decoration","no_saved_settings","no_move","no_inputs","no_focus_on_appearing","always_auto_resize"}
  local function window(id,pos,size,pivot,flags) ui.add("window_begin",{id=id,label="",pos=pos,size=size,pivot=pivot,flags=flags or fixed}) end
  local function map(width,large)
    local height=width*.687;ui.add("anchor",{id="map-origin"});ui.add("canvas",{service="map",size={width,height},expanded=large});ui.add("anchor",{id="map-end"})
    if large then
      local reach=6*d.font_scale+6
      for _,site in ipairs(view.sites) do
        local hint=site.attacker>=0 and (view.teams[site.attacker+1].name.." claiming "..site.name.."\n"..site.seconds.." seconds to secure") or site.owner>=0 and (view.teams[site.owner+1].name.." holds "..site.name) or (site.name.." is neutral")
        ui.add("hit_target",{id="map-site-"..site.id,relative="anchor",anchor="map-origin",pos={site.map[1]*width-reach,site.map[2]*height-reach},size={reach*2,reach*2},shape="circle",hint=hint,action="focus",value=site.id})
        if site.pickup then local r=6*d.font_scale;local p=site.pickup.pos
          ui.add("hit_target",{id="map-pickup-"..site.id,relative="anchor",anchor="map-origin",pos={p[1]*width-r,p[2]*height-r},size={r*2,r*2},shape="circle",hint=site.pickup.name,action="pickup-info"})
        end
      end
      ui.add("cursor",{anchor="map-end"})
    end
  end
  if ended or view.scores then
    window("results",{d.width*.5,d.height*.46},nil,{.5,.5},{"no_decoration","no_saved_settings","no_move","always_auto_resize"})
    ui.text(ended and (view.winner>=0 and view.teams[view.winner+1].name.." wins" or "Draw") or "Scoreboard",{color=ended and view.winner>=0 and color(view.winner) or gold});ui.add("spacing")
    ui.add("table_begin",{id="standings",columns=3,flags={"sizing_fixed_fit","row_bg"}})
    ui.add("table_setup",{label="Team total",fixed=true,width=148});for _,team in ipairs(view.teams) do ui.add("table_setup",{label=team.name,fixed=true,width=135}) end;ui.add("table_headers")
    local rows={{"Resources","resources"},{"Bases held","bases"},{"Most bases held","most_bases"},{"Eliminations","kills"},{"Honor bonuses","honor"},{"Reputation","reputation"}}
    if ended then table.insert(rows,{"Battle marks","marks"}) end
    for _,row in ipairs(rows) do
      ui.add("table_row");ui.add("table_column",{index=0});ui.text(row[1]);for team=0,1 do ui.add("table_column",{index=team+1});ui.text(fmt("%u",view.teams[team+1][row[2]]),{color=color(team)}) end
    end
    ui.add("table_end")
    if view.tally then local t=view.tally;ui.add("spacing");ui.text(fmt("%u assaults    %u defenses    %u deaths    %u pickups",t.assaults,t.defenses,t.deaths,t.pickups)) end
    ui.add("spacing")
    if ended then ui.add("button",{id="restart",label="New battle",size={154,37}});ui.add("same_line");ui.add("button",{id="title",label="Return to title",size={148,37}}) else ui.add("button",{id="resume",label="Close",size={125,34}}) end
    ui.add("window_end")
  elseif view.map then
    window("battle-map",{d.width*.5,d.height*.53},nil,{.5,.5},{"no_decoration","no_saved_settings","no_move","always_auto_resize"})
    ui.text("Battle map",{color=gold});map(math.min(d.width*.81,d.height*.97),true)
    ui.text("Diamonds  Bases     +  Graveyards     Dots  Supplies",{disabled=true});ui.add("same_line");ui.add("small_button",{id="resume",label="Close"});ui.add("window_end")
  else
    window("minimap",{d.width-15,d.height-15},nil,{1,1},overlay);ui.text(view.area,{color=gold});map(math.max(170,math.min(290,d.width*.185))*1.12,false)
    ui.text((view.controller and "View" or view.bindings.atlas).."  Battle map",{disabled=true});ui.add("window_end")
    if view.phase~=0 and not view.paused then
      local has_buffs=false;for _,value in ipairs(view.buffs) do has_buffs=has_buffs or (view.actor and value>0) end
      if has_buffs or (not view.actor and view.waiting) then
        window("character",{16*u,d.height-16*u-(view.actor and f*7.5 or 0)},{math.min(408*u,d.width*.52),0},{0,1},fixed)
        if view.actor then local first=true;for i,value in ipairs(view.buffs) do if value>0 then if not first then ui.add("same_line") end;ui.text(fmt("%s %.0fs",({"Swiftness","Renewal","Fury"})[i],math.ceil(value)),{color=gold});first=false end end
        else ui.text(fmt("Resurrection in %u seconds",math.ceil(view.respawn)),{color=gold}) end;ui.add("window_end")
      end
      local flag_hint=view.flag_hint and view.flag_hint~=""
      if view.phase==1 or view.channel or (view.actor and view.nearby) or flag_hint then
        window("objective-status",{d.width*.5,d.height*.66},{math.min(350*u,d.width-32*u),68*u},{.5,0},fixed)
        if view.phase==1 then ui.text(fmt("Gates open in %u seconds",math.ceil(view.countdown)),{color=gold})
        elseif view.channel then ui.text("Securing "..view.sites[view.channel+1].name,{color=gold});ui.add("progress",{value=view.channel_fraction,size={-1,8*u},label=""})
        elseif flag_hint then ui.text(view.flag_hint,{color=gold,wrap=true})
        elseif view.nearby then local site=view.sites[view.nearby+1];ui.text((view.controller and "X / Square" or view.bindings.activate).."   "..(site.owner==view.player_team and "Defend" or "Assault").." "..site.name,{color=gold}) end
        ui.add("window_end")
      end
      for _,label in ipairs(view.labels) do
        local site=view.sites[label.site+1];local p=label.pos;local c=color(site.attacker>=0 and site.attacker or site.owner)
        draw("text",{pos={p[1],p[2]-f-2},centered=true,value=site.name,color=c,background=rgba(22,27,23,212),background_padding={7,3,7,4},rounding=3})
        local y=p[2]+7;symbol({{0,-1},{1,0},{0,1},{-1,0}},p[1],y,5,rgba(21,27,22));symbol({{0,-1},{1,0},{0,1},{-1,0}},p[1],y,3.5,c)
      end
      window("announcements",{16,14},nil,nil,{"no_decoration","no_saved_settings","no_move","no_inputs","no_focus_on_appearing","always_auto_resize","no_background"})
      for _,notice in ipairs(view.notices) do ui.text(notice.message,{color=notice.team<0 and gold or color(notice.team)}) end
      if view.reading then ui.text("Chat · "..view.reading.sender.." — "..view.reading.text,{wrap=true,wrap_at=math.min(28*f,d.width*.29)+d.window_padding[1],color={.75,.88,.81,view.reading.opacity}}) end
      ui.add("window_end")
    end
  end
  ui.add("style_end");return ui.finish()
end
