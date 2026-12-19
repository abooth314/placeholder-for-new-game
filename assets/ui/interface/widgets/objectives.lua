local fmt=string.format
return function(view,event,manifest)
  local ui=gui(view,manifest)
  if event.type=="activate" and event.action=="interact" then ui.request("objectives.interact") end
  ui.add("window_begin",{id="pack-match",label="Battle objectives",pos={view.viewport.width*.5,12},pivot={.5,0},alpha=.9,
    flags={"always_auto_resize","no_move","no_saved_settings","no_collapse","no_focus_on_appearing"}})
  ui.text(view.title);ui.text(view.score_label)
  for index,score in ipairs(view.scores) do if index>1 then ui.add("same_line",{spacing=24}) end;ui.text(fmt("%s  %d / %d",score.label,score.value,view.cap)) end
  if view.preparing then ui.text(fmt("Battle begins in %.1f seconds",view.remaining))
  elseif view.complete then ui.text(view.winner~="" and view.winner.." wins" or "Draw")
  elseif view.remaining>0 then ui.text(fmt("Time remaining %.0f seconds",view.remaining)) end
  for _,objective in ipairs(view.objectives) do
    ui.text(objective.label..": "..(objective.owner~="" and objective.owner or "Neutral"))
    if objective.attacked then ui.add("progress",{value=objective.progress,size={180,0}}) end
  end
  if view.can_interact then ui.add("button",{id="interact",label="Interact with objective",action="interact"});ui.add("same_line");ui.text(view.binding,{disabled=true}) end
  if view.error~="" then ui.text(view.error,{wrap=true}) end
  ui.add("window_end");return ui.finish()
end
