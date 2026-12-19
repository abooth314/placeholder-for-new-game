return function(view,event,manifest)
  local ui=gui(view,manifest);local d=view.viewport;local f=d.font;local margin=f*.7;local ms=math.max(.001,view.milliseconds);local fps=1000/ms
  if view.kind=="split" then ui.add("style_begin",{vars={window_padding={f*.42,f*.26}}}) end
  ui.add("window_begin",{id="performance",label="",pos={d.width-margin-view.offset,margin},pivot={1,0},size=view.size,alpha=.88,flags={"no_decoration","no_inputs","no_saved_settings","always_auto_resize","no_focus_on_appearing"}})
  if view.kind=="split" then ui.text(string.format("%.0f FPS",fps),{color=fps>=55 and {.55,.92,.50,1} or fps>=30 and {.98,.80,.35,1} or {1,.40,.33,1}});ui.add("same_line",{spacing=f*.55});ui.text(string.format("%.1f ms",ms))
  else ui.text(string.format("%.0f FPS  %.1f ms",fps,ms)) end
  ui.add("window_end");if view.kind=="split" then ui.add("style_end") end;return ui.finish()
end
