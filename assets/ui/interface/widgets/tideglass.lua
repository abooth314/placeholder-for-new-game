local last_phase=-1
return function(view,event,manifest)
  local ui=gui(view,manifest);local d=view.viewport;local f=d.font;local fmt=string.format
  local ink=rgba(226,230,220);local muted=rgba(183,194,185);local neutral=rgba(217,207,169);local backdrop=rgba(18,27,30,242)
  local focus=view.phase==3 and last_phase~=3;if event.type=="refresh" then last_phase=view.phase end
  if event.type=="activate" then local commands={["map-close"]="tideglass.map.close",restart="tideglass.restart",title="tideglass.title"};if commands[event.action] then ui.request(commands[event.action]) end end
  local function color(team) if team<0 then return neutral end;local c=view.teams[team+1].color;return {c[1],c[2],c[3],1} end
  local function draw(kind,values) values.kind=kind;values.relative="screen";values.layer="foreground";ui.add("draw",values) end
  local function text(value,x,y,ink,align) draw("text",{value=value,pos={x,y},color=ink,align=align,round_extent=true}) end
  local function time(seconds) local whole=math.ceil(seconds);return fmt("%u:%02u",math.floor(whole/60),whole%60) end
  local function glyph(x,y,r,site,ink)
    local stroke=math.max(1.15,r*.19)
    local function at(a,b) return {x+a*r,y+b*r} end
    local function line(a,b,c,e,width) draw("line",{pos=at(a,b),p2=at(c,e),color=ink,thickness=width or stroke}) end
    if site==1 then
      draw("polygon",{points={at(-.31,.72),at(.31,.72),at(.18,-.40),at(-.18,-.40)},color=ink,thickness=stroke})
      draw("rect",{pos=at(-.42,-.61),p2=at(.42,-.34),color=ink,thickness=stroke})
      draw("polygon",{points={at(-.49,-.63),at(.49,-.63),at(0,-.93)},color=ink,thickness=stroke});line(-.79,-.4,-.53,-.4);line(.53,-.4,.79,-.4)
    elseif site==2 then
      draw("circle",{pos=at(0,-.12),radius=r*.61,color=ink,segments=12,thickness=stroke})
      for spoke=0,7 do local angle=spoke*math.pi/4;line(0,-.12,.60*math.cos(angle),-.12+.60*math.sin(angle),stroke*.75) end
      line(-.8,.72,.8,.72);line(-.55,.22,-.55,.72);line(.55,.22,.55,.72)
    else
      draw("polygon",{points={at(-.73,.70),at(-.73,-.16),at(-.38,-.65),at(.38,-.65),at(.73,-.16),at(.73,.70)},color=ink,closed=false,thickness=stroke})
      line(-.87,.70,.87,.70);line(-.26,.65,-.26,-.27);line(.26,.65,.26,-.27)
    end
  end
  local card={"no_decoration","no_saved_settings","no_move","always_auto_resize"};local fixed={"no_decoration","no_saved_settings","no_move","always_auto_resize","no_inputs","no_focus_on_appearing"}
  local function window(id,label,pos,pivot,flags,alpha) ui.add("window_begin",{id=id,label=label,pos=pos,pivot=pivot,flags=flags or fixed,alpha=alpha}) end
  if view.map then
    window("atlas","Reach map",{d.width*.5,d.height*.5},{.5,.5},card);ui.text("Tideglass Reach")
    local size=math.max(f*13,math.min(d.width*.69,d.height*.75,f*34));ui.add("canvas",{service="map",size={size,size},large=true});ui.add("button",{id="map-close",label="Close map",size={size,0}});ui.add("window_end")
  elseif view.phase~=0 then
    window("minimap","Reach minimap",{d.width-f*.50,f*.36},{1,0},fixed,.91)
    local size=math.min(math.min(f*8.6,d.width*.2,d.height*.24)*1.12,d.width*.145);ui.add("canvas",{service="map",size={size,size},large=false});ui.add("window_end")
  end
  if view.phase~=0 and view.phase~=3 and not view.map and not view.paused then
    local half=math.min(f*13.6,d.width*.33);local x=d.width*.5;local y=f*.36;local a=x-half;local b=x+half;local meter=half-f*2.15
    draw("rect",{pos={a,y},p2={b,y+f*5.08},color=backdrop,rounding=7,filled=true});draw("rect",{pos={a,y},p2={b,y+f*5.08},color=rgba(112,132,123,186),rounding=7})
    for team=0,1 do
      local left=team==0 and a+f*.73 or x+f*1.42;local c=color(team);local data=view.teams[team+1]
      text(data.name,team==0 and left or left+meter,y+f*.58,c,team==0 and "left" or "right")
      text(tostring(data.score),team==0 and left+meter or left,y+f*.58,ink,team==0 and "right" or "left")
      draw("rect",{pos={left,y+f*1.73},p2={left+meter,y+f*2.02},color=rgba(60,75,72,240),rounding=2.4,filled=true})
      local span=meter*data.score/view.cap;if span>0 then draw("rect",{pos={team==0 and left+meter-span or left,y+f*1.73},p2={team==0 and left+meter or left+span,y+f*2.02},color=c,rounding=2.4,filled=true}) end
      for i=0,#view.sites-1 do local pip=team==0 and left+i*f*.58 or left+meter-i*f*.58
        draw("circle",{pos={pip+(team==0 and 2 or -2),y+f*2.38},radius=f*.12,color=i<data.bases and c or rgba(74,87,82),segments=8,filled=true})
      end
    end
    text(time(view.remaining),x,y+f*.60,muted,"center");text("1,500",x,y+f*1.64,muted,"center")
    for i,post in ipairs(view.sites) do
      local at=x+(i-2)*half*.67;local p=y+f*3.25;local r=f*.59;local c=color(post.owner)
      draw("circle",{pos={at,p},radius=r+1.4,color=rgba(14,24,27),segments=20,filled=true});draw("circle",{pos={at,p},radius=r,color=c,segments=20,thickness=1.15});glyph(at,p,r*.68,i,c)
      if post.challenger>=0 then
        local points={};for n=0,24 do local angle=-1.571+6.283*post.fraction*n/24;table.insert(points,{at+(r+1.45)*math.cos(angle),p+(r+1.45)*math.sin(angle)}) end
        draw("polygon",{points=points,color=color(post.challenger),closed=false,thickness=2.55});text(time(post.remaining),at+f*.72,y+f*2.78,color(post.challenger))
      end
      text(post.name,at,y+f*3.89,muted,"center")
    end
    local cue=false
    if view.phase==1 then window("countdown","Reach countdown",{x,d.height*.75},{.5,1},fixed,.88);ui.text(fmt("Gates open in %.0f",math.ceil(view.countdown)));cue=true
    elseif view.waiting then window("resurrection","Reach resurrection",{x,d.height*.75},{.5,1},fixed,.88);ui.text(fmt("Next resurrection wave in %.0f s",math.ceil(view.respawn)));cue=true
    elseif view.channel then
      window("tuning","Reach tuning",{x,d.height*.75},{.5,1},fixed,.88);ui.text("Claiming "..view.sites[view.channel+1].name);ui.add("style_begin",{colors={plot_histogram={.67,.84,.72,1}}});ui.add("progress",{value=view.fraction,size={12*f,f*.42},label=""});ui.add("style_end");cue=true
    elseif view.nearby then
      window("interaction","Reach interaction",{x,d.height*.75},{.5,1},fixed,.88);local post=view.sites[view.nearby+1]
      ui.text(view.mounted and "Dismount to claim" or "["..view.activate.."] "..(post.owner==view.player_team and "Defend" or "Claim").." "..post.name);cue=true
    end
    if cue then ui.add("window_end") end
    if view.breath then window("breath","Reach breath",{x,d.height*.82},{.5,1},fixed,.88);ui.text(fmt("Breath  %.0f s",math.ceil(view.breath)));ui.add("window_end") end
    for i,notice in ipairs(view.notices) do
      local at=(5.47+(i-1)*1.36)*f
      draw("text",{value=notice.text,pos={x,at},align="center",round_extent=true,color=color(notice.team),background=backdrop,background_padding={f*.54,2,f*.54,f*.12},rounding=4})
    end
    for i,remain in ipairs(view.buffs) do if remain>0 then text(fmt("%s  %.0fs",view.buff_names[i],math.ceil(remain)),f*.64,f*(5.65+(i-1)*1.2),neutral) end end
  end
  if not view.map and view.phase==3 then
    menu_begin(ui,view,"reach-result",view.winner<0 and "Draw" or view.teams[view.winner+1].name.." wins",2)
    ui.text(view.teams[1].name.." "..view.teams[1].score.."  /  "..view.teams[2].name.." "..view.teams[2].score,{align="center"})
    ui.text(view["end"]==2 and "Time expired" or "Resource target reached",{align="center"});menu_button(ui,"restart","New round",focus);menu_button(ui,"title","Return to title");menu_end(ui)
  end
  return ui.finish()
end
