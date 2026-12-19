return function(view,event,manifest)
  local ui=gui(view,manifest);local actor=view.actor
  if event.type=="activate" then local types={camera="spectator.camera",stop="spectator.stop",start="spectator.start"};if types[event.action] then ui.request(types[event.action]) end end
  local d=view.viewport;local f=d.font;local margin=f*.7
  ui.add("window_begin",{id="actor-view",label="",pos={margin,d.height-margin-(actor and f*7.5 or 0)},pivot={0,1},size={math.min(f*21,d.width*.55),0},
    min_size={0,0},max_size={100000,d.height-margin*2},alpha=.94,flags={"no_title_bar","no_resize","no_collapse","no_move","no_saved_settings","no_focus_on_appearing","always_auto_resize"}})
  if actor then
    ui.text("Spectating "..actor.name,{wrap=true});actor_action(ui,actor,false)
    if actor.primary_cooldown>0 then ui.text(string.format("Primary cooldown  %.1fs",actor.primary_cooldown)) end
    if actor.secondary_cooldown>0 then ui.text(string.format("Secondary cooldown  %.1fs",actor.secondary_cooldown)) end
    ui.add("separator");ui.add("small_button",{id="camera",label=(view.first_person and "Third person" or "First person").." ("..view.camera_key..")",action="camera"})
    ui.add("same_line",{if_fits_label="Stop spectating"});ui.add("small_button",{id="stop",label="Stop spectating",action="stop"})
  end
  if view.selected then
    if actor then ui.add("separator") end;ui.text(view.selected,{wrap=true});ui.add("button",{id="start",label="Spectate actor",action="start",size={-1,0}})
  end
  ui.add("window_end");return ui.finish()
end
