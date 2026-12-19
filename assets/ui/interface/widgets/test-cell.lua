local fmt=string.format
return function(view,event,manifest)
  local ui=gui(view,manifest)
  if event.type=="change" then
    local types={model="test.model",setup="test.setup",environment="test.environment",checkpoint="test.checkpoint"}
    if types[event.action] then ui.request(types[event.action],{value=event.value}) end
  elseif event.type=="activate" and event.action=="focus" then ui.request("test.focus",{index=event.value}) end
  local function tip(lines) ui.add("tooltip_begin");for _,line in ipairs(lines) do ui.text(line) end;ui.add("tooltip_end") end
  local d=view.viewport;local f=d.font;local margin=f*.7
  local top=view.show_fps and margin*2+f+f*.52 or margin
  local bottom=view.show_target and margin*2+f*6+d.window_padding[2]*2 or margin
  ui.add("window_begin",{id="ai-test-cell",label="AI Test Cell",pos={d.width-margin,top},pivot={1,0},first_pos=true,
    min_size={0,0},max_size={d.width-margin*2,math.max(f*3,d.height-top-bottom)},alpha=.91,
    flags={"always_auto_resize","no_saved_settings","no_focus_on_appearing"}})
  ui.text(fmt("%s  |  Round %d",view.field and "Field  |  Frozen" or view.training and "Learn" or "Frozen",view.round));tip({"Scenario seed "..view.seed})
  if view.shaped and view.training and not view.full_combat then ui.text(view.demonstrating and "Guided demonstration (unscored)" or "Independent practice",{disabled=true}) end
  if not view.fixed_roster then
    local models={};for _,model in ipairs(view.model_library.models) do if model.visible or model.id==view.model_library.selected_model then models[#models+1]={id=model.id,label=model.label,description=model.description} end end
    ui.text("Bot model");ui.add("item_width",{value=-1});ui.add("select",{id="model",action="model",value=view.model_library.selected_model,options=models,popup_width=math.min(f*40,d.width-20)})
  end
  if view.log.first~="" then ui.text(view.log.first,{disabled=true});tip({view.log.full});if view.log.last~="" then ui.text(view.log.last,{disabled=true}) end end
  if not view.requested_abilities then
    ui.add("item_width",{value=f*6});ui.add("select",{id="setup",label="Target setup",action="setup",value=view.setup,options=view.setup_options});tip({"Takes effect at the next round."})
  end
  ui.add("item_width",{value=f*9});ui.add("select",{id="environment",label="Practice environment",action="environment",value=view.environment,options=view.environment_options})
  tip({"Mirror duels runs both bots with the same class and model.","Takes effect at the next round."})
  local labels={"Class"}
  if view.abilities then labels={"Class","Ability","Legal offers","Casts","Outcomes"} else
    if not view.live_fire and not view.mirror then labels[#labels+1]="Drill" end
    for _,label in ipairs({"Target","Hits","Attempts",view.field and "Shots hit" or "Aim time"}) do labels[#labels+1]=label end
    if view.mirror then labels[#labels+1]="Decisive duels" end
  end
  ui.add("table_begin",{id="drill-results",columns=#labels,flags={"row_bg","sizing_fixed_fit"}})
  for _,label in ipairs(labels) do ui.add("table_setup",{label=label}) end;ui.add("table_headers")
  local function cell(value,disabled) ui.add("table_column");ui.text(value,{disabled=disabled or false}) end
  for index,lane in ipairs(view.lanes) do
    ui.add("table_row");ui.add("table_column");ui.add("selectable",{id="lane-"..index,label=lane.name,action="focus",value=index-1,span_columns=true})
    if view.abilities then
      if not lane.ability then cell("No class ability",true) else
        cell(lane.ability.name);cell(lane.ability.opportunities);cell(lane.ability.casts);cell(lane.ability.outcomes)
      end
    else
      if not view.live_fire and not view.mirror then cell(lane.skill_name) end
      cell(lane.setup_name);tip({fmt("Started at %+.0f degrees and %+.1f m elevation",lane.bearing,lane.elevation)})
      local score=lane.score;cell(score.hits)
      local lines={"Damage events on scored targets; full combat includes periodic effects.",fmt("%d of %d independent rounds for this setup/environment had a hit (includes the active round).",score.rounds_with_hit,score.rounds)}
      if lane.ambush then lines[#lines+1]=fmt("%d Sneak entries\n%d surprise hits\n%d Vanishes",score.sneaks,score.openings,score.vanishes) end
      if not view.live_fire and not view.mirror and lane.tracking then lines[#lines+1]=score.moving_hits.." hits while the target was moving" end;tip(lines)
      cell(score.attempts);if score.resolved_projectiles>0 then tip({fmt("%d of %d resolved projectiles reached a scored target.",score.projectile_hits,score.resolved_projectiles)}) end
      if view.field then
        cell(score.resolved_projectiles>0 and fmt("%d / %d",score.projectile_hits,score.resolved_projectiles) or "--",score.resolved_projectiles==0)
        tip({"Projectiles hitting a scored target out of all resolved shots.","Shots still in flight are excluded."})
      else
        cell(score.acquisitions>0 and fmt("%.2fs",score.acquisition_seconds/score.acquisitions) or "--",score.acquisitions==0)
        tip({view.autonomous and "Autonomous Complex receives no computed aim/alignment target; Aim time is unavailable." or fmt("Mean time from first sight to alignment. %d of %d acquired.",score.acquisitions,score.targets_seen)})
      end
      if view.mirror then local decisive=score.first_side_wins+score.second_side_wins;cell(fmt("%d / %d",decisive,decisive+score.duel_draws));tip({"Completed rounds with exactly one survivor."}) end
    end
  end
  ui.add("table_end");ui.add("small_button",{id="overview",label="Overview",action="focus",value=-1})
  if view.field and #view.lanes>1 then ui.text("Select a class to watch its lane.",{disabled=true}) end
  if not view.field then
    ui.add("checkbox",{id="checkpoint",label="Use checkpoint in battles this launch",action="checkpoint",value=view.use_checkpoint});tip({"Select Frozen or Learn for the teams using these weights."})
  end
  ui.add("window_end");return ui.finish()
end
