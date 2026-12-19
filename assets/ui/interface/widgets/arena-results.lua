local focus=true
return function(view,event,manifest)
  local ui=gui(view,manifest)
  if event.type=="activate" and event.action=="again" then ui.request("arena-results.again")
  elseif event.type=="activate" and event.action=="leave" then ui.request("arena-results.leave") end
  local d=view.viewport;local f=d.font;local margin=math.min(f*.8,math.min(d.width,d.height)*.04)
  ui.add("draw",{kind="rect",layer="background",relative="screen",pos={0,0},p2={d.width,d.height},color=rgba(6,14,9,165),filled=true})
  ui.add("style_begin",{vars={frame_border_size=1},colors={text={.94,.92,.84,1},text_disabled={.68,.74,.66,1},window_bg={.055,.105,.085,.97},popup_bg={.055,.105,.085,1},border={.60,.54,.32,.60},
    scrollbar_bg={.04,.085,.065,1},scrollbar_grab={.18,.27,.19,1},scrollbar_grab_hovered={.28,.37,.24,1},scrollbar_grab_active={.41,.44,.27,1},
    button={.16,.23,.16,1},button_hovered={.30,.36,.21,1},button_active={.46,.43,.25,1},frame_bg={.12,.19,.14,1},frame_bg_hovered={.22,.30,.19,1},frame_bg_active={.29,.36,.21,1},
    header={.22,.31,.20,1},header_hovered={.33,.38,.25,1},check_mark={.88,.78,.48,1},slider_grab={.85,.74,.47,1},nav_cursor={.95,.81,.46,1}}})
  ui.add("window_begin",{id="arena-result",label="",pos={d.width*.5,d.height*.5},pivot={.5,.5},size={math.max(1,math.min(f*36,d.width-margin*2)),math.max(1,math.min(f*(6.5+2.35*8),d.height-margin*2))},
    flags={"no_title_bar","no_resize","no_collapse","no_move","no_saved_settings"}})
  ui.text("ASTERHALLOW GAMES",{align="center",color={.80,.70,.43,1}})
  ui.text("Match complete",{align="center",font_scale=1.35})
  ui.text(view.winner~="" and view.winner.." wins" or "Match drawn",{align="center"});ui.add("spacing");ui.add("separator")
  ui.add("child_begin",{id="content",size={0,0},nav_flattened=true});ui.add("spacing")
  if view.notice~="" then ui.text(view.notice,{wrap=true}) end
  ui.add("table_begin",{id="final-standings",columns=3,flags={"sizing_stretch_prop","row_bg"}})
  for _,label in ipairs({"Kingdom","Rounds won","Final round score"}) do ui.add("table_setup",{label=label}) end;ui.add("table_headers")
  for _,team in ipairs(view.rows) do
    ui.add("table_row");if team.winner then ui.add("table_background",{color=rgba(77,86,45,200)}) end
    ui.add("table_column");ui.text(team.name);ui.add("table_column");ui.text(team.wins);ui.add("table_column");ui.text(team.score)
  end
  ui.add("table_end");ui.text(view.rounds..(view.rounds==1 and " round" or " rounds").." played  |  "..view.draws..(view.draws==1 and " draw" or " draws"),{disabled=true});ui.add("spacing")
  for _,button in ipairs({{"again","Play again"},{"leave",view.has_lobby and "Return to Arena lobby" or "Quit"}}) do
    if focus and button[1]=="again" then ui.add("focus_item") end
    ui.add("button",{id=button[1],label=button[2],action=button[1],size={f*21,f*1.9},align="center",fit_width=true,feedback="confirm"})
  end
  if event.type=="refresh" then focus=false end
  ui.add("child_end");ui.add("window_end");ui.add("style_end");return ui.finish()
end
