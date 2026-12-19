local state={shown=0,scroll=false}
return function(view,event,manifest)
  local ui=gui(view,manifest)
  if event.type=="submit" and event.action=="draft" then ui.request("chat.send",{text=event.value})
  elseif event.type=="change" and event.action=="draft" then ui.request("chat.draft",{text=event.value})
  elseif event.type=="close" then ui.request("chat.close") end
  local last=view.messages[#view.messages]
  local fresh=last and last.age_seconds<=13
  if not view.open and not fresh then return ui.finish() end
  if event.type=="refresh" then state.scroll=state.shown~=(last and last.sequence or 0) or view.focus;state.shown=last and last.sequence or 0 end
  local display=view.viewport;local unit=display.font/17
  local flags={"no_decoration","no_saved_settings","no_move","always_auto_resize"}
  if not view.open then table.insert(flags,"no_inputs");table.insert(flags,"no_focus_on_appearing") end
  ui.add("window_begin",{id="team-chat",label="",flags=flags,pos={16*unit,display.height-165*unit},pivot={0,1},
    size={math.min(395*unit,display.width*.46),0},alpha=view.open and .93 or .78,focus=view.open and view.focus})
  if view.open then
    ui.text("Team chat")
    ui.add("child_begin",{id="history",size={0,114*unit}})
    for _,message in ipairs(view.messages) do ui.text(message.sender..": "..message.text,{wrap=true}) end
    if state.scroll and #view.messages>0 then ui.add("scroll_here",{value=1}) end
    ui.add("child_end")
    if view.focus then ui.add("focus_item") end
    ui.add("item_width",{value=-1})
    ui.add("input",{id="draft",action="draft",value=view.draft,maximum=view.maximum,hint=view.hint~="" and view.hint or "Message your team"})
    local errors={no_speaker="Take control of a character to send team chat.",too_long="Team chat is limited to "..view.maximum.." bytes.",invalid_text="Use printable text on a single line.",cooldown="Wait a moment before sending again."}
    if errors[view.error] then ui.text(errors[view.error],{disabled=true}) end
  else
    ui.text(view.binding.."  Team chat",{disabled=true})
    for i=math.max(1,#view.messages-3),#view.messages do
      local message=view.messages[i];if message.age_seconds<=13 then ui.text(message.sender..": "..message.text,{wrap=true}) end
    end
  end
  ui.add("window_end");return ui.finish()
end
