return function(view,event,manifest)
  local ui=gui(view,manifest)
  if event.type=="close" or event.type=="activate" and event.action=="close" then ui.request("guide.close") end
  local d=view.viewport;local margin=d.font*.7
  ui.add("popup_open",{id="field-guide",label="Field guide",modal=true})
  ui.add("popup_begin",{id="field-guide",label="Field guide",modal=true,closable=true,pos={d.width*.5,d.height*.5},pivot={.5,.5},
    size={math.min(d.font*39,d.width-margin*2),math.min(d.font*28,d.height-margin*2)},flags={"no_resize"}})
  ui.text("WATCH THE WAR. PLAY AS A CHARACTER.",{color={.85,.75,.48,1}})
  ui.text("Play as character in the main menu begins at your kingdom's home and respawns you after death. Select another compatible soldier and possess it to take control of that body.",{wrap=true})
  ui.text("Switch between eye level and orbit with the First person binding. Attack with RT or left mouse. For a bow, hold to draw and release when ready; hold LT or the Secondary binding while drawing to zoom. On a shield bearer, hold Secondary to raise the shield. As an Arcanist, aim at the ground and hold Secondary to aim a proximity rune and release to place it. An Oathkeeper uses Secondary to cast Judgment at an enemy. A Cleric's primary heals allies or fires at enemies. Tap Secondary as an Infiltrator to Sneak while out of combat. Primary alternates your blades. Kill a surprised target within three seconds to earn one combat re-entry into Sneak.",{wrap=true})
  ui.add("table_begin",{id="bindings",columns=2,flags={"sizing_stretch_prop"}})
  for _,binding in ipairs(view.bindings) do ui.add("table_column");ui.text(binding.label,{wrap=true});ui.add("table_column");ui.text(binding.key) end
  ui.add("table_end")
  ui.text("Mouse wheel zooms. Right-drag orbits or looks in free flight. In free flight, use R/C to rise or descend. Hold Shift for 3x speed or Ctrl for one-third speed. Escape opens the menu or closes a panel. Open the console and click the world above it to select characters, castles or trees. Use help, Tab completion, and Up/Down command history there.",{wrap=true})
  ui.add("button",{id="close",label="Return to battle",action="close",size={-1,0},close_popup=true});ui.add("popup_end");return ui.finish()
end
