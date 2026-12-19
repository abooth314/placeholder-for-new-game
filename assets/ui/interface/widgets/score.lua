local state={details=false}
local fmt=string.format
return function(view,event,manifest)
  local ui=gui(view,manifest);local v=view.viewport;local arena=view.arena;local controls=arena and arena.controls or {}
  if event.type=="activate" then
    if event.action=="team" then ui.request("score.team",{id=event.value})
    elseif event.action=="control" then ui.request("score.control",{id=event.value})
    elseif event.action=="details" then state.details=true end
  end
  local rim=rgba(157,129,78,245);local gold=rgba(245,207,133);local pale=rgba(246,239,220);local muted=rgba(202,196,176)
  local dark=rgba(13,19,20,242);local warning=rgba(255,191,108)
  local function ink(id,light,alpha)
    if id<0 or not view.teams[id+1] then return muted end
    local c=view.teams[id+1].color;return {c[1]*(light or 1),c[2]*(light or 1),c[3]*(light or 1),alpha or 1}
  end
  local function draw(kind,fields) fields.kind=kind;ui.add("draw",fields) end
  local function rect(x,y,w,h,c,r,filled) draw("rect",{pos={x,y},p2={x+w,y+h},color=c,rounding=r or 0,filled=filled or false}) end
  local function line(x,y,x2,y2,c,t) draw("line",{pos={x,y},p2={x2,y2},color=c,thickness=t or 1}) end
  local function text(value,x,y,size,c,width,centered) draw("text",{value=tostring(value),pos={x,y},font=size,color=c,limit=math.max(0,width),centered=centered~=false,shadow=true}) end
  local function poly(points,c,filled,t) draw("polygon",{points=points,color=c,filled=filled or false,thickness=t or 1}) end
  local function circle(x,y,r,c,filled,t) draw("circle",{pos={x,y},radius=r,color=c,filled=filled or false,thickness=t or 1}) end
  local function gradient(x,y,w,h,a,b) draw("gradient",{pos={x,y},p2={x+w,y+h},inks={a,a,b,b}}) end
  local function tooltip(lines) ui.add("tooltip_begin");for _,value in ipairs(lines) do ui.text(value) end;ui.add("tooltip_end") end
  local function target(id,action,value,x,y,w,h)
    if view.interactive then ui.add("hit_target",{id=id,action=action,value=value,pos={x,y},size={w,h}}) end
  end
  local flags={"no_decoration","no_move","no_saved_settings","no_nav","no_background","no_bring_to_front_on_focus"}
  if not view.interactive then flags[#flags+1]="no_inputs" end
  local margin=v.font*.7
  if not arena then
    local count=#view.teams;if count==0 then return ui.finish() end
    local font=math.min(v.font,v.height*.046);local padding=font*.34;local gap=font*.22
    local available=math.max(font*3,view.right_edge-margin)
    local max_columns=math.max(1,math.min(count,math.floor((available-padding*2+gap)/(font*2.55+gap))))
    local rows=math.floor((count+max_columns-1)/max_columns);local columns=math.floor((count+rows-1)/rows)
    local cw=math.min(font*4.65,(available-padding*2-(columns-1)*gap)/columns)
    local width=columns*cw+(columns-1)*gap+padding*2;local hh=font*1.1;local ch=font*1.9
    local height=hh+rows*ch+(rows-1)*gap+padding
    local left=math.max(margin,math.min((v.width-width)*.5,view.right_edge-width))
    local top=left<view.controls_end[1]+gap and view.controls_end[2]+gap or margin
    ui.add("window_begin",{id="battle-score",label="",pos={math.floor(left+.5),math.floor(top+.5)},size={width,height},flags=flags})
    rect(0,0,width,height,rgba(17,17,14,235),font*.19,true);rect(0,0,width,height,rgba(166,129,62,228),font*.19)
    text("Team kills"..(view.paused and "   |   Paused" or ""),width*.5,font*.17,font*.76,rgba(248,205,115),width-padding*2)
    local lead=0;for _,team in ipairs(view.teams) do lead=math.max(lead,team.score) end
    for index,team in ipairs(view.teams) do
      local row=math.floor((index-1)/columns);local in_row=math.min(columns,count-row*columns)
      local x=padding+(columns-in_row)*(cw+gap)*.5+((index-1)%columns)*(cw+gap);local y=hh+row*(ch+gap)
      local leading=team.score~=0 and team.score==lead;local brass=rgba(166,129,62,228)
      gradient(x,y,cw,ch,ink(team.id,1,.32),ink(team.id,1,.09));rect(x,y,cw,ch,leading and rgba(248,205,115) or rgba(119,103,66,196))
      local cx=x+font*.65;local cy=y+font*.80;local size=font*.79
      local points={{cx-size*.43,cy-size*.45},{cx+size*.43,cy-size*.45},{cx+size*.35,cy+size*.14},{cx,cy+size*.51},{cx-size*.35,cy+size*.14}}
      poly(points,ink(team.id),true);poly(points,brass);line(cx,cy-size*.30,cx,cy+size*.30,rgba(255,239,195,155))
      local tw=cw-font*1.3;local center=x+font*1.17+tw*.5
      text(team.score,center,y+font*.06,font*1.05,leading and rgba(248,205,115) or rgba(244,224,179),tw)
      text(team.short_name,center,y+font*1.07,font*.67,rgba(244,224,179),tw)
    end
    ui.add("window_end");return ui.finish()
  end
  local available=math.max(1,math.min(v.width-margin*2,view.right_edge-margin))
  local cap=view.controls_end[1]>0 and v.width<1100 and 20 or v.font
  local font=math.min(v.font,v.height*.035,available/17,cap);local width=math.min(available,font*22);local gap=font*.30
  local teams={};for _,team in ipairs(view.teams) do if team.playing then teams[#teams+1]=team end end
  local count=#teams;local columns=count<=2 and math.max(1,count) or math.max(1,math.min(count,math.floor(width/(font*10))))
  local rows=math.max(1,math.floor((count+columns-1)/columns));local tw=(width-gap*(columns-1))/columns;local th=font*2.10
  local pc=#controls==0 and 1 or math.max(1,math.min(#controls,math.floor(width/(font*6.8))))
  local pr=math.floor((#controls+pc-1)/pc);local ph=font*2.05;local height=font+rows*(th+gap)+pr*(ph+gap)-gap
  local left=math.max(margin,math.min((v.width-width)*.5,view.right_edge-width));local top=left<view.controls_end[1]+gap and math.max(margin,view.controls_end[2]+gap) or margin
  left=math.floor(left+.5);top=math.floor(top+.5);ui.plan.output={bottom=top+height}
  ui.add("style_begin",{vars={window_padding={0,0}}})
  ui.add("window_begin",{id="arena-score",label="",pos={left,top},size={width,height},flags=flags})
  rect(0,0,width,font*.9,dark,font*.15,true)
  local heading="Round "..arena.round..(arena.round_limit~=-1 and " / "..arena.round_limit or "")
  if not arena.ready then heading=heading..(arena.placement_failed and "  |  Deployment full" or "  |  Waiting for teams")
  elseif arena.seconds_left~=-1 then heading=heading..fmt("  |  %d:%02d",math.floor(arena.seconds_left/60),arena.seconds_left%60) end
  if view.paused then heading=heading.."  |  PAUSED" end
  text(heading,width*.5,0,font*.71,gold,width-font*(view.interactive and 3 or 1))
  if view.interactive then target("details","details",0,width-font*1.15,0,font*1.15,font*.9);text("+",width-font*.57,0,font*.70,pale,font);tooltip({"Standings, paused teams and scoring rules"}) end
  for index,team in ipairs(teams) do
    local row=math.floor((index-1)/columns);local x=(columns-math.min(columns,count-row*columns))*(tw+gap)*.5+((index-1)%columns)*(tw+gap)
    local y=font+row*(th+gap);local right=count==2 and index==2
    local badge=right and x+tw-font*.85 or x+font*.85;local bar_left=x+(right and font*.25 or font*1.6);local bar_right=x+tw-(right and font*1.6 or font*.25)
    local center=(bar_left+bar_right)*.5;local scoring=0;for _,control in ipairs(controls) do if control.owner==team.id and control.scoring then scoring=scoring+1 end end
    rect(x,y,tw,th,dark,font*.2,true);rect(x,y,tw,th,rim,font*.2)
    local s=font*.93;local cy=y+font*1.15;local points={{badge-s*.48,cy-s*.52},{badge+s*.48,cy-s*.52},{badge+s*.37,cy+s*.15},{badge,cy+s*.59},{badge-s*.37,cy+s*.15}}
    poly(points,ink(team.id,.65),true);poly(points,gold,false,math.max(1,s*.07));line(badge,cy-s*.32,badge,cy+s*.28,pale,s*.10);line(badge-s*.21,cy-s*.06,badge+s*.21,cy-s*.06,pale,s*.08)
    text(team.short_name..(#controls>0 and fmt("  +%d/2s",scoring*arena.control_points) or ""),center,y+font*.06,font*.8,pale,bar_right-bar_left)
    local low=y+font*.96;local high=y+font*1.98;rect(bar_left,low,bar_right-bar_left,high-low,rgba(5,8,10),font*.12,true)
    local limited=arena.score_limit~=-1;local progress=limited and math.max(0,math.min(1,team.score/arena.score_limit)) or 0
    if progress>0 then local length=(bar_right-bar_left-4)*progress;gradient(right and bar_right-2-length or bar_left+2,low+2,length,high-low-4,ink(team.id,.9),ink(team.id,.4)) end
    rect(bar_left,low,bar_right-bar_left,high-low,rim,font*.12);text(team.score..(limited and " / "..arena.score_limit or " pts"),center,low,font,pale,bar_right-bar_left-4)
    target("team-"..team.id,"team",team.id,x,y,tw,th)
    if view.interactive then
      local lines={fmt("%s: %d points",team.name,team.score),fmt("%d kills | %d alive | %d round wins",team.kills,team.alive,team.wins)}
      if #controls>0 then lines[#lines+1]=fmt("%d scoring posts | +%d points every 2s",scoring,scoring*arena.control_points) end
      if team.spawn_paused then lines[#lines+1]="Spawning paused for next round" end
      lines[#lines+1]="Click to visit deployment. + opens all standings.";tooltip(lines)
    end
  end
  if count==0 then text("No active teams - open standings for details",width*.5,font*1.8,font*.85,pale,width-font) end
  local pw=(width-gap*(pc-1))/pc
  for index,control in ipairs(controls) do
    local x=((index-1)%pc)*(pw+gap);local y=font+rows*(th+gap)+math.floor((index-1)/pc)*(ph+gap)
    local owner=control.owner>=0 and view.teams[control.owner+1].short_name or "Neutral"
    local attacker=control.attacker>=0 and view.teams[control.attacker+1].short_name or "";local assault=control.state==2 or control.state==3
    local labels={[0]="Neutral",[1]=owner.." held",[2]=attacker.." claim - "..control.seconds_left.."s",[3]=attacker.." assault - "..control.seconds_left.."s",[4]="Contested - no income"}
    rect(x,y,pw,ph,dark,font*.15,true);rect(x,y,pw,ph,control.contested and warning or rim,font*.15)
    local cx=x+font*.70;local cy=y+font*.80;local s=font*.66
    circle(cx,cy,s*.70,dark,true);circle(cx,cy,s*.67,ink(control.owner),false,math.max(1.5,s*.13))
    line(cx-s*.22,cy-s*.48,cx-s*.22,cy+s*.44,pale,math.max(1,s*.1))
    poly({{cx-s*.13,cy-s*.46},{cx+s*.51,cy-s*.22},{cx-s*.13,cy+s*.02}},ink(control.attacker>=0 and control.attacker or control.owner),true)
    if control.contested then local px=cx+s*.48;local py=cy+s*.42;line(px-s*.19,py-s*.19,px+s*.19,py+s*.19,warning,2);line(px-s*.19,py+s*.19,px+s*.19,py-s*.19,warning,2) end
    local name=control.name..((control.state==3 or control.contested and control.owner>=0) and " - "..owner or "")
    text(name,x+font*1.3,y+font*.08,font*.80,gold,pw-font*1.5,false);text(labels[control.state],x+pw*.5,y+font*.97,font*.72,control.contested and warning or pale,pw-font*.4)
    local bw=pw-font*.5;local ly=y+ph-font*.30;rect(x+font*.25,ly,bw,font*.15,rgba(48,51,47),0,true)
    local fill=assault and control.fraction or control.scoring and 1 or 0;if fill>0 then rect(x+font*.25,ly,bw*fill,font*.15,ink(assault and control.attacker or control.owner),0,true) end
    target("control-"..control.id,"control",control.id,x,y,pw,ph)
    if view.interactive then
      local lines={control.name.." | Owner: "..owner};if assault then lines[#lines+1]=fmt("%s: %.1f / %.1f seconds",attacker,control.progress,control.duration) end
      lines[#lines+1]=control.scoring and fmt("+%d points every 2 seconds",arena.control_points) or "No resource income from this post"
      lines[#lines+1]="Capture on foot, visible and uncontested inside the ring.";lines[#lines+1]="Click to focus this capture yard.";tooltip(lines)
    end
  end
  if view.interactive then
    if state.details then ui.add("popup_open",{id="arena-details"});if event.type=="refresh" then state.details=false end end
    local dw=math.min(v.font*23,v.width-v.font*1.4)
    ui.add("style_begin",{vars={window_padding={v.font*.5,v.font*.4}}})
    ui.add("popup_begin",{id="arena-details",label="",size={dw,0},min_size={dw,0},max_size={dw,v.height*.8}})
    ui.text("Arena standings",{color={1,.86,.55,1}});ui.text(arena.score_limit~=-1 and arena.score_limit.." points to win" or "No score limit")
    ui.text(fmt("Kill: %+d points   Death: %+d points",arena.kill_points,arena.death_points),{wrap=true})
    if #controls>0 then ui.text(fmt("Each uncontested held post: +%d / 2s",arena.control_points),{wrap=true}) end
    if arena.last_end~=0 then ui.text(arena.last_winner>=0 and "Last round: "..view.teams[arena.last_winner+1].short_name.." won" or "Last round: Draw") end
    ui.add("separator")
    for _,team in ipairs(view.teams) do
      ui.add("style_begin",{colors={text=ink(team.id)}});ui.add("small_button",{id="details-team-"..team.id,label=team.short_name,action="team",value=team.id});ui.add("style_end");ui.add("same_line")
      ui.text(team.score.." pts");ui.text(fmt("%d kills | %d alive | %d round wins",team.kills,team.alive,team.wins),{wrap=true})
      if not team.playing then ui.text("Out this round"..(team.spawn_paused and " - spawning paused" or ""),{disabled=true}) elseif team.spawn_paused then ui.text("Spawning paused for next round",{disabled=true}) end
    end
    ui.add("popup_end");ui.add("style_end")
  end
  ui.add("window_end");ui.add("style_end");return ui.finish()
end
