local fmt=string.format
local function keys(values) local out={};for key in pairs(values or {}) do out[#out+1]=key end;table.sort(out);return out end
return function(view,event,manifest)
  local ui=gui(view,manifest);local panel=view.panel;local current=panel.current;local progress=panel.progress
  if event.type=="activate" then
    local actions={fast="training.fast",pause="training.pause",next="training.next",camera="training.camera",leave="training.leave"}
    if actions[event.action] then ui.request(actions[event.action]) end
  end
  local function text(value,options) ui.text(value,options) end
  local function section(id,label,open) ui.add("collapsing_begin",{id=id,label=label,default_open=open or false}) end
  local function tooltip(value) ui.add("tooltip_begin");text(value,{wrap=true});ui.add("tooltip_end") end
  local function table_begin(id,labels)
    ui.add("table_begin",{id=id,columns=#labels,flags={"row_bg","sizing_fixed_fit"}})
    for _,label in ipairs(labels) do ui.add("table_setup",{label=label}) end
    ui.add("table_headers")
  end
  local function row(values) ui.add("table_row");for _,value in ipairs(values) do ui.add("table_column");text(tostring(value)) end end
  local function class_name(name) return view.classes[name] or name end
  local display=view.viewport;local fast=view.fast;local font=display.font
  local width=math.min(display.width-32,fast and 1600 or 780)
  ui.add("window_begin",{id="autonomous-training",label="Autonomous training",pos=fast and {display.width*.5,display.height*.5} or {18,18},
    pivot=fast and {.5,.5} or {0,0},size={width,math.max(180,display.height-32)},flags={"no_collapse","no_saved_settings","no_resize"}})
  text(view.model_label,{disabled=true})
  if panel.training_log then
    local log=panel.training_log;text("Training log: "..log.state,{disabled=true});tooltip(log.directory.."\n"..log.error)
    text(fmt("Played: %.2f h real | %.2f h simulated",log.time_played.total_wall_seconds/3600,log.time_played.total_simulated_seconds/3600),{disabled=true})
  end
  if view.model_copy~="" then text(view.model_family.."  |  "..view.model_copy,{disabled=true}) end
  text(view.paused and "Paused" or fast and "Fast-forward" or "Live view");text(current.lesson)
  text(fmt("%s  |  Side %d  |  Cycle %d",panel.guided and current.phase or current.held_out and "Frozen benchmark" or "Learning",current.side+1,current.cycle+1))
  local elapsed=current.simulation_seconds;local duration=current.duration_seconds
  ui.add("progress",{value=math.max(0,math.min(1,elapsed/math.max(1,duration))),size={-1,0},label=fmt("%d / %d s",math.floor(elapsed),math.floor(duration))})
  text(fmt("Completed exercises  %d",progress.completed_episodes));text(fmt("Training updates  %d",progress.training_updates))
  text((view.test_cell and "AI Test Cell" or "Battles").." checkpoint",{disabled=true})
  text("Autosave: every 15 exercises or after 90 s, at exercise end",{disabled=true,wrap=true})
  local footer=(font+display.frame_padding[2]*2+display.item_spacing[2])*(fast and 2 or 3)+display.item_spacing[2]+4
  ui.add("child_begin",{id="training-details",size={0,-footer}})
  local columns=fast and width-display.window_padding[1]*2>=760
  if columns then ui.add("table_begin",{id="dashboard",columns=2,flags={"sizing_stretch_same"}});ui.add("table_row");ui.add("table_column") end
  section("trends","Training trends",fast)
  local trends=view.trends
  text(fmt("Learning  %.1f accepted updates/min",trends.update_rate));text(fmt("Simulation speed  %.1fx real time",trends.simulation_rate))
  text("Rates use a 10 s wall-time window; pause includes zero activity.",{wrap=true})
  local maximum=1;for _,value in ipairs(trends.updates) do maximum=math.max(maximum,value*1.15) end
  local plots={
    {"Frozen combat accuracy (%)",trends.frozen,{.85,.72,.38,1},fmt("Latest: %d / %d hits",trends.last_hits[2],trends.last_attempts[2]),100},
    {"Independent combat accuracy (%)",trends.practice,{.42,.76,.56,1},fmt("Latest: %d / %d hits",trends.last_hits[1],trends.last_attempts[1]),100},
    {"Learning throughput",trends.updates,{.45,.68,.88,1},fmt("%.1f accepted updates/min",trends.update_rate),maximum}}
  for i,plot in ipairs(plots) do
    text(plot[1]);if #plot[2]==0 then text("No completed episodes yet.",{disabled=true}) else
      ui.add("style_begin",{colors={plot_lines=plot[3]}});ui.add("plot",{id="trend-"..i,values=plot[2],overlay=plot[4],min=0,max=plot[5],size={-1,58}});ui.add("style_end")
    end
  end
  text("Combat plots combine all six classes, with teacher demonstrations excluded. Each point is one completed episode; zero attempts plots as zero. Difficulty can change. History is capped at 120 points per plot.",{wrap=true})
  ui.add("collapsing_end")
  local metrics=current.metrics
  if metrics and metrics.per_class then
    section("class-progress","Class progress",true)
    tooltip("Results here describe this exercise. A class advances after 32 successes in 40 unaided Frozen validation trials.")
    for _,name in ipairs(keys(metrics.per_class)) do local value=metrics.per_class[name]
      if value.level then text(fmt("%s   level %d   %s",class_name(name),value.level,value.success and "completed" or "practicing")) end
    end
    ui.add("collapsing_end")
  end
  local function metric_pairs(names)
    for _,item in ipairs(names) do local value=metrics[item[1]];if value and type(value)=="table" and #value==2 then text(fmt("%s  %.0f / %.0f",item[2],value[1],value[2])) end end
  end
  if metrics then
    if metrics.hits and metrics.attempts then text(fmt("Hits / attempts  %d / %d",metrics.hits,metrics.attempts)) else
      metric_pairs({{"team_scores","Score"},{"captures","Captures"},{"team_kills","Kills"},{"team_healing","Healing"}})
      if metrics.flag_returns or metrics.cannon_combat_damage then
        section("objective-details","Objective and movement details")
        metric_pairs({{"flag_takes","Flags taken"},{"flag_returns","Flags returned"},{"pickups","Ground pickups"},{"glaive_structure_damage","Glaive structure damage"},{"cannon_combat_damage","Cannon damage"},{"swimming_metres","Swimming metres"},{"mounted_metres","Mounted metres"}})
        ui.add("collapsing_end")
      end
    end
  end
  if columns then ui.add("table_column") end
  section("frozen-results","Frozen results",fast)
  if panel.guided then
    text("Unaided validation: each class advances after 32 successes in its latest 40 trials at the same level.",{wrap=true})
    local shown=false
    for _,skill in ipairs({{"combat","Combat"},{"navigation","Navigation"},{"riding","Riding"},{"water","Water"}}) do
      local records=panel.pacing and panel.pacing[skill[1]]
      if records and #keys(records)>0 then
        shown=true;ui.add("separator_text",{value=view.lessons[skill[1]] or skill[2]});table_begin("validation-"..skill[1],{"Class","Level","Successes / trials"})
        for _,key in ipairs(keys(records)) do local record=records[key];local trials=record.trials or 0;local passed=record.passed or 0
          if record.validation then trials=#record.validation;passed=0;for _,success in ipairs(record.validation) do if success then passed=passed+1 end end end
          row({class_name(record.class or key),record.level or 0,fmt("%d / %d",passed,trials)})
          if trials==0 then tooltip("No validation trials at this level yet.") end
        end
        ui.add("table_end")
      end
    end
    if not shown then text("No Frozen validation trials completed yet.",{disabled=true}) end
  end
  local comparisons=false
  for _,name in ipairs(keys(panel.skills)) do local skill=panel.skills[name];local means=skill.rolling_summary
    if (skill.benchmark_count or 0)>0 and means and means.mean_learner_team_scores and means.mean_opponent_team_scores then
      if not comparisons then ui.add("separator_text",{value="Held-out match comparisons"}) end;comparisons=true
      text(name);text(fmt("Average score  %.1f vs %.1f  (%d games)",means.mean_learner_team_scores,means.mean_opponent_team_scores,means.episodes))
    end
  end
  if not comparisons then text(panel.guided and "Held-out matches unlock after all six classes pass combat level 0." or "No Frozen team-score comparisons completed yet.",{wrap=true}) end
  ui.add("collapsing_end")
  local recent=panel.recent
  if #recent>0 then
    section("recent","Recent exercises",fast)
    for index=#recent,math.max(1,#recent-4),-1 do local exercise=recent[index];local result=exercise.metrics;local outcome=""
      if exercise.lesson and exercise.lesson~="" then
        if result.hits and result.attempts then outcome=fmt("%d / %d hits",result.hits,result.attempts)
        elseif result.per_class then local passed=0;for _,value in pairs(result.per_class) do if value.success then passed=passed+1 end end;outcome=fmt("%d / %d classes succeeded",passed,#keys(result.per_class))
        elseif exercise.result then outcome=exercise.result.outcome or "";if outcome=="incomplete" then outcome=(exercise.result.scored_result or "").." at exercise end" end end
        text(fmt("%s | %s | %s: %s",exercise.lesson,exercise.phase or "",result.per_class and "All classes" or "Exercise total",outcome),{wrap=true})
        if result.per_class then
          local id="recent-"..(#recent-index);ui.add("tree_begin",{id=id,label="Class results",default_open=index==#recent})
          local combat=result.attempts~=nil;local labels=combat and {"Class","Level","Hits / attempts","Result"} or {"Class","Level","Result"}
          table_begin(id.."-classes",labels)
          for _,base in ipairs(keys(result.per_class)) do local value=result.per_class[base];local cells={class_name(base),value.level or 0}
            if combat then cells[#cells+1]=fmt("%d / %d",value.hits or 0,value.attempts or 0) end
            cells[#cells+1]=value.success and "Succeeded" or "No success";row(cells)
          end
          ui.add("table_end");ui.add("tree_end")
        end
      end
    end
    ui.add("collapsing_end")
  end
  if columns then ui.add("table_end") end
  ui.add("child_end");ui.add("separator")
  local function binding(label,value) return label..(value~="" and " ("..value..")" or "") end
  local function button(id,label) ui.add("button",{id=id,action=id,label=label}) end
  button("fast",binding(fast and "Watch" or "Fast-forward",view.bindings.fast));ui.add("same_line");button("pause",view.paused and "Resume" or "Pause")
  if not fast then
    button("next","Next fighter");ui.add("same_line");button("camera",binding(view.free and "Follow fighter" or "Free camera",view.bindings.free))
    if view.free then
      text("Right-drag to look; wheel to zoom",{disabled=true})
      local b=view.bindings;tooltip(fmt("%s/%s forward/back, %s/%s left/right, %s/%s up/down\n%s faster, %s slower. Camera movement also works while paused.",b.forward,b.back,b.left,b.right,b.rise,b.descend,b.sprint,b.secondary))
    end
  end
  button("leave","Save and return");ui.add("window_end");return ui.finish()
end
