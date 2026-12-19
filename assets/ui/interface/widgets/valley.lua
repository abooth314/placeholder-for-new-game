local map_ratio=1
return function(view,event,manifest)
  local ui=gui(view,manifest);local d=view.viewport;local u=d.font/20;local fmt=string.format;local ended=view.result.reason~=0
  local gold={.96,.76,.41,1};local lavender={.86,.76,1,1};local muted={.68,.74,.80,1}
  local function color(team)local colors={{.47,.76,1,1},{1,.46,.4,1},{.42,.90,.88,1},{1,.66,.32,1}};return colors[team+1] or muted end
  local function status(site)
    if site.destroyed then return "Destroyed" elseif site.assault>=0 then return view.teams[site.assault+1].label.." assault  /  "..math.ceil(site.remaining).."s"
    elseif site.contested then return "Contested" else return site.owner>=0 and view.teams[site.owner+1].label.." held" or "Neutral" end
  end
  if event.type=="activate" then
    if event.action=="map" then ui.request("valley.map") elseif event.action=="restart" then ui.request("valley.restart") elseif event.action=="exit" then ui.request("valley.exit")
    elseif event.action=="site" then ui.request("valley.focus",{kind="site",index=event.value})
    elseif event.action=="passage" then ui.request("valley.passage",{index=event.value})
    elseif event.action=="map-focus" then local v=event.value;if v.target then ui.request("valley.focus",v.target) else ui.request("valley.focus",{kind="point",point={v.x,v.y},region=event.field=="expanded" and view.region or 0,ratio=event.field=="expanded" and map_ratio or 146/264}) end end
  elseif event.type=="change" and event.action=="region" then ui.request("valley.region",{region=event.value}) end
  -- Valley retains its original cold field palette; menus still use the shared olive package.
  ui.add("style_begin",{colors={text={.94,.96,.98,1},text_disabled=muted,window_bg={.044,.073,.109,.96},popup_bg={.053,.082,.118,.99},border={.38,.52,.66,.5},separator={.38,.52,.66,.46},frame_bg={.13,.19,.26,1},frame_bg_hovered={.19,.30,.43,1},button={.16,.23,.32,1},button_hovered={.25,.37,.52,1},button_active={.30,.43,.60,1}},vars={item_spacing={d.item_spacing[1],8*(d.font_scale or 1)}}})
  local card={"no_title_bar","no_move","no_resize","no_collapse","no_saved_settings"};local auto={"no_title_bar","no_move","no_resize","no_collapse","no_saved_settings","always_auto_resize"};local fixed={"no_title_bar","no_move","no_resize","no_collapse","no_saved_settings","no_inputs","no_scrollbar"}
  local function window(id,pos,pivot,size,flags,alpha)ui.add("window_begin",{id=id,label="",pos=pos,pivot=pivot,size=size,flags=flags or card,alpha=alpha or .94})end
  local function bar(amount,w,h,c)ui.add("style_begin",{colors={plot_histogram=c}});ui.add("progress",{value=math.max(0,math.min(1,amount)),size={w,h},label=""});ui.add("style_end")end
  local function symbol(kind,x,y,r,c)
    local function draw(what,node)node.kind=what;node.layer="background";node.relative="screen";node.color=c;ui.add("draw",node)end
    ui.add("draw",{kind="circle",layer="background",relative="screen",pos={x,y},radius=r+2.4,color=rgba(14,24,37,235),segments=12,filled=true})
    if kind==0 then draw("rect",{pos={x-r,y-r*.3},p2={x+r,y+r*.3},rounding=1,filled=true});draw("rect",{pos={x-r*.3,y-r},p2={x+r*.3,y+r},rounding=1,filled=true})
    elseif kind==1 then draw("rect",{pos={x-r*.76,y-r*.69},p2={x+r*.76,y+r*.79},rounding=1,filled=true});for i=-1,1 do local p=x+r*i*.54;draw("rect",{pos={p-r*.2,y-r},p2={p+r*.2,y-r*.35},filled=true}) end
    else draw("polygon",{points={{x,y-r},{x+r,y},{x,y+r},{x-r,y}},filled=true}) end
  end
  local function atlas(w,h,scale,region,expanded,interactive)
    local anchor=expanded and "expanded" or "mini";ui.add("anchor",{id=anchor});ui.add("canvas",{service="map",size={w,h},scale=scale,region=region,expanded=expanded});ui.add("anchor",{id=anchor.."-end"})
    local r=view.regions[region+1];local half=math.min(1100,math.max(r.width,r.length*w/h));local points={}
    local function pos(p)return {(p[1]+half)/(2*half),(r.center+r.length-p[2])/(2*r.length)}end
    for _,site in ipairs(view.sites) do table.insert(points,{pos=pos(site.pos),radius=10*scale,hint=site.name.."\n"..status(site),value={kind="site",index=site.id}}) end
    for i,team in ipairs(view.teams) do if team.general then table.insert(points,{pos=pos(team.general),radius=10*scale,hint=fmt("%s\n%u / 4 tower wards",team.general_name,team.towers),value={kind="general",index=i-1}}) end end
    for _,path in ipairs(view.paths) do table.insert(points,{pos=pos(path.pos),radius=10*scale,hint=path.name,value={kind="passage",index=path.id}}) end
    ui.add("draw",{kind="text",relative="anchor",anchor=anchor,pos={8*scale,4*scale},value="N",color=rgba(231,240,248)})
    ui.add("hotspots",{id=anchor.."-focus",relative="anchor",anchor=anchor,size={w,h},points=points,action="map-focus",field=expanded and "expanded" or "mini",clickable=interactive and view.player_team<0})
    ui.add("cursor",{anchor=anchor.."-end"});if expanded then map_ratio=w/h end
  end
  if not view.deployment then
    window("reinforcements",{d.width*.5,13*u},{.5,0},{math.min(510*u,d.width-28*u),86*u},fixed)
    ui.add("table_begin",{id="teams",columns=3,flags={"sizing_stretch_prop"}});for _,c in ipairs({{"Left",2.6},{"Time",1},{"Right",2.6}}) do ui.add("table_setup",{label=c[1],width=c[2]}) end;ui.add("table_row")
    for i,team in ipairs(view.teams) do ui.add("table_column",{index=i==1 and 0 or 2});ui.text(team.label.."  "..(team.stock==-1 and "Unlimited" or tostring(team.stock)),{color=color(i-1)});bar(team.stock==-1 and 1 or team.stock/math.max(1,team.cap),-1,4*u,color(i-1));ui.text(fmt("%u field / %u guard / %u towers",team.field,team.guards,team.towers),{disabled=true}) end
    ui.add("table_column",{index=1});local elapsed=math.floor(view.elapsed);ui.text(fmt("%02d:%02d",math.floor(elapsed/60),elapsed%60),{color=gold});ui.add("table_end");ui.add("window_end")
  end
  if view.objectives and not view.console then
    local top=(view.deployment and 24 or 106)*u;local w=math.min(860*u,d.width-28*u);local h=math.min(660*u,d.height-top-20*u)
    local body=h-d.window_padding[2]*2-d.frame_spacing-5-d.cell_padding[2]*2;local left=math.min(278*u,(w-d.window_padding[1]*2)*.36);local mapw=left-d.cell_padding[1]*2;local maph=math.max(70*u,body-d.frame_spacing-d.line_spacing)
    window("objectives",{d.width*.5,top},{.5,0},{w,h},{"no_title_bar","no_move","no_resize","no_collapse","no_saved_settings","no_scrollbar","no_scroll_with_mouse"},.97)
    ui.text("Rimegate Valley",{color=gold,align_frame=true});ui.add("same_line",{offset=w-105*u});ui.add("button",{id="map",label="Close map",size={89*u,0}});ui.add("separator")
    ui.add("table_begin",{id="map-and-objectives",columns=2,flags={"sizing_stretch_prop","borders_inner"}});ui.add("table_setup",{label="Chart",width=left,fixed=true});ui.add("table_setup",{label="Objectives"});ui.add("table_row");ui.add("table_column",{index=0})
    ui.add("select",{id="region",label="",value=view.region,width=-1,options={{id=0,label="Whole valley"},{id=1,label="Frostbrook"},{id=2,label="Northwatch"},{id=3,label="Cinderhold"},{id=4,label="Stonewake"},{id=5,label="Emberpine"}}})
    atlas(mapw,maph,u,view.region,true,true);ui.text("Back passages",{color=lavender});ui.add("table_column",{index=1});ui.add("child_begin",{id="objective-list",size={0,body}});ui.add("tab_bar_begin",{id="categories"})
    local names={"Graveyards","Towers","Mines"};local hints={"Reinforcement waves use held graveyards.","Burn a tower to remove one ward from its general.","Held mines restore reinforcements."}
    for kind=0,2 do ui.add("tab_begin",{id="kind-"..kind,label=names[kind+1]});ui.text(hints[kind+1],{wrap=true});ui.add("table_begin",{id="sites-"..kind,columns=2,flags={"sizing_stretch_prop","row_bg"}});ui.add("table_setup",{label="Site",width=.59});ui.add("table_setup",{label="Control",width=.41});ui.add("table_headers")
      for _,site in ipairs(view.sites) do if site.kind==kind then ui.add("table_row");ui.add("table_column",{index=0});if view.player_team<0 then ui.add("selectable",{id="site-"..site.id,label=site.name,action="site",value=site.id}) else ui.text(site.name,{wrap=true}) end;ui.add("table_column",{index=1});ui.text(status(site),{wrap=true,color=site.contested and gold or color(site.assault>=0 and site.assault or site.owner)}) end end;ui.add("table_end");ui.add("tab_end")
    end
    ui.add("tab_begin",{id="passages",label="Passages"});ui.text("Follow the painted wayposts. Each passage rejoins the main road.",{wrap=true});for _,path in ipairs(view.paths) do ui.add("selectable",{id="path-"..path.id,label=path.name,action="passage",value=path.id}) end;ui.add("tab_end");ui.add("tab_bar_end");ui.add("child_end");ui.add("table_end");ui.add("window_end")
  else
    if not view.deployment then local top=d.width<1000*u and 113*u or 14*u;window("minimap",{d.width-14*u,top},{1,0},nil,auto,.92);atlas(146*u*1.12,264*u*1.12,.8*u,0,false,not view.console and not view.paused and not ended);ui.text(view.bindings.atlas,{disabled=true});ui.add("same_line");ui.add("disabled_begin",{value=view.console or view.paused or ended});ui.add("small_button",{id="map",label="Battle map"});ui.add("disabled_end");ui.add("measure",{id="minimap"});ui.add("window_end") end
    if not view.console and ended then
      menu_begin(ui,view,"result",view.result.winner>=0 and view.teams[view.result.winner+1].label.." wins" or "The battle ends in a draw",2)
      if view.result.reason==1 then ui.text(view.teams[2-view.result.winner].general_name.." has fallen.",{wrap=true}) elseif view.result.reason==2 then ui.text("The opposing army ran out of reinforcements.",{wrap=true}) end
      menu_button(ui,"restart","Play again");menu_button(ui,"exit",view.from_title and "Return to title" or "Exit");menu_end(ui)
    elseif not view.console and not view.deployment and not view.paused then
      if view.general then local g=view.general;window("general",{d.width*.5,106*u},{.5,0},{math.min(368*u,d.width-28*u),94*u},fixed);ui.text(g.name,{single_line=true,color=color(g.team)});bar(g.health/g.maximum,-1,8*u,{.36,.76,.34,1});ui.text(fmt("%u / 4 tower wards",g.towers),{color=gold});ui.add("same_line");ui.text(fmt("%.0f / %.0f HP",g.health,g.maximum),{disabled=true});ui.add("window_end") end
      for _,marker in ipairs(view.markers) do local site=view.sites[marker.site+1];symbol(site.kind,marker.pos[1],marker.pos[2],5*u,site.contested and gold or color(site.assault>=0 and site.assault or site.owner)) end
      if not view.spectator and not view.actor then window("player",{14*u,d.height-14*u},{0,1},{math.min((view.player_team>=0 and 400 or 550)*u,d.width-28*u),(view.player_team>=0 and 5 or 3)*d.line_spacing+d.window_padding[2]*2},fixed,.91)
        if view.player_team>=0 then ui.text(fmt("Next resurrection wave in %.1fs",view.respawn),{color=gold}) else if view.selected then ui.text(view.selected.name,{color=color(view.selected.team)}) end;ui.text("WASD  Move   /   RMB  Look   /   V  Free flight   /   O  Overview",{disabled=true});ui.text("T  Cycle soldiers   /   P  Take control   /   "..view.bindings.console.."  Console",{disabled=true}) end;ui.add("window_end") end
      if view.countdown>0 then window("gates",{d.width*.5,d.height*.66},{.5,0},{math.min(340*u,d.width-28*u),67*u},fixed,.92);ui.text(fmt("Gates open in %.0f s",math.ceil(view.countdown)),{color=gold});bar(view.countdown/view.preparation,-1,4*u,gold);ui.add("window_end")
      elseif view.nearby then local site=view.sites[view.nearby+1];window("flag",{d.width*.5,d.height*.66},{.5,0},{math.min(340*u,d.width-28*u),92*u},fixed,.92);ui.text(site.name)
        if site.contested then ui.text("Clear the flag's defenders",{color=gold}) elseif site.channel==view.player_team then ui.text(site.owner==view.player_team and "Reclaiming flag" or "Taking flag",{color=gold});bar(site.fraction,-1,4*u,gold) else ui.text(view.bindings.activate.."   "..(site.owner==view.player_team and "Reclaim" or "Take").." flag",{color=gold}) end;ui.add("window_end") end
      if #view.notices>0 or view.reading then window("reports",{14*u,14*u},nil,nil,{"no_title_bar","no_move","no_resize","no_collapse","no_saved_settings","always_auto_resize","no_inputs"},.91);for _,notice in ipairs(view.notices) do ui.text(notice.text,{color=color(notice.team)}) end;if view.reading then ui.text("Chat · "..view.reading.sender.." — "..view.reading.text,{wrap=true,wrap_at=d.window_padding[1]+math.min(28*d.font,d.width*.29),color={.75,.88,.81,view.reading.opacity}}) end;ui.add("window_end") end
    end
  end
  ui.add("style_end");return ui.finish()
end
