return function(view,event,manifest)
  local ui=gui(view,manifest)
  if event.type=="close" or event.type=="activate" and event.action=="close" then ui.request("diplomacy.close")
  elseif event.type=="change" and event.action=="mirror" then ui.request("diplomacy.mirror",{value=event.value})
  elseif event.type=="activate" and event.action=="preset" then ui.request("diplomacy.preset",{id=event.value})
  elseif event.type=="activate" and event.action=="relation" then
    local from=event.value.from;local to=event.value.to;local current=view.relations[from+1][to+1]
    ui.request("diplomacy.relation",{from=from,to=to,value=current<0 and 1 or current>0 and 0 or -1})
  end
  local d=view.viewport;local margin=d.font*.7
  ui.add("popup_open",{id="diplomacy",label="The table of kingdoms",modal=true})
  ui.add("popup_begin",{id="diplomacy",label="The table of kingdoms",modal=true,closable=true,pos={d.width*.5,d.height*.5},pivot={.5,.5},
    size={math.min(d.font*39,d.width-margin*2),math.min(d.font*28,d.height-margin*2)},flags={"no_resize"}})
  ui.text("Each row decides its outgoing attitude. Click to cycle enemy, ally and neutral.",{wrap=true})
  for _,preset in ipairs(view.presets) do ui.add("button",{id="preset-"..preset.id,label=preset.label,action="preset",value=preset.id,size={-1,0}}) end
  ui.add("separator");ui.add("table_begin",{id="relations",columns=#view.teams+1,flags={"borders","sizing_stretch_same","scroll_x"},size={0,-d.font*5},inner_width=d.font*40})
  ui.add("table_column");ui.text("From / to")
  local function name(team) ui.text(team.label,{color={team.color[1],team.color[2],team.color[3],1}}) end
  for _,team in ipairs(view.teams) do ui.add("table_column");name(team) end
  for from,team in ipairs(view.teams) do
    ui.add("table_row");ui.add("table_column");name(team)
    for to in ipairs(view.teams) do
      ui.add("table_column")
      if from==to then ui.text("Own") else local value=view.relations[from][to]
        ui.add("button",{id="relation-"..from.."-"..to,label=value<0 and "Enemy" or value>0 and "Ally" or "Neutral",action="relation",value={from=from-1,to=to-1},size={-1,0}})
      end
    end
  end
  ui.add("table_end");ui.add("checkbox",{id="mirror",label="Mirror edits in both directions",action="mirror",value=view.mirror})
  ui.text("Neutral kingdoms hold fire and offer no support. Asymmetric relations are allowed.",{wrap=true})
  ui.add("button",{id="close",label="Return to battle",action="close",close_popup=true});ui.add("popup_end");return ui.finish()
end
