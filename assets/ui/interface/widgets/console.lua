return function(view,event,manifest)
  local ui=gui(view,manifest)
  if event.type=="close" then ui.request("console.close")
  elseif event.type=="submit" and event.action=="command" then ui.request("console.submit",{text=event.value})
  elseif event.type=="change" and event.action=="command" then ui.request("console.draft",{text=event.value})
  elseif event.type=="activate" and event.action=="choose" then ui.request("console.draft",{text=event.value,focus=true}) end
  if not view.open then return ui.finish() end
  local display=view.viewport;local font=display.font
  local margin=math.min(font*.8,display.height*.035)
  local height=display.height*.45
  ui.add("window_begin",{id="developer-console",label="Developer console",closable=true,focus=view.focus,
    close_popups=view.focus,pos={margin,display.height-height-margin},size={display.width-margin*2,height},
    flags={"no_saved_settings","no_move","no_resize","no_collapse"}})
  ui.text("help  |  Tab complete  |  Up/Down history  |  Esc close",{wrap=true})
  if view.target then ui.text("Target: "..view.target.name.."  |  RefId "..view.target.ref,{wrap=true})
  elseif view.has_world then ui.text("Click a character, castle or tree above the console to select a target.",{wrap=true})
  else ui.text("Use coc to list locations or coc testingroom to practice.",{wrap=true}) end
  ui.add("item_width",{value=-1})
  if view.focus then ui.add("focus_item") end
  ui.add("input",{id="command",action="command",value=view.draft,maximum=view.maximum,editor="commands"})
  if #view.suggestions>0 then
    ui.add("child_begin",{id="suggestions",size={0,font*2.7},borders=true})
    for i,choice in ipairs(view.suggestions) do ui.add("selectable",{id="suggestion-"..i,label=choice,action="choose",value=choice}) end
    ui.add("child_end")
  end
  ui.add("separator")
  ui.add("child_begin",{id="output",size={0,0},remaining_height=true,min_height=font*2,flags={"horizontal_scrollbar"}})
  for _,line in ipairs(view.lines) do ui.text(line,{wrap=true}) end
  if view.focus then ui.add("scroll_here",{value=1}) end
  ui.add("child_end");ui.add("window_end")
  return ui.finish()
end
