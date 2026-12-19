local fmt=string.format
local notice=""
return function(view,event,manifest)
  local ui=gui(view,manifest);local action=event.action or ""
  if event.type=="close" then ui.request("council.close")
  elseif event.type=="result" then notice=event.message or ""
  elseif event.type=="change" and action=="preference" then ui.request("settings.apply",{values={[event.field]=event.value}})
  elseif event.type=="change" and action=="world" then ui.request("council.world",{field=event.field,value=event.value})
  elseif event.type=="change" and action=="default-model" then ui.request("model.select",{model=event.value})
  elseif event.type=="change" and action=="spawn-team" then ui.request("council.spawn-team",{value=event.value})
  elseif event.type=="change" and action=="spawn-class" then ui.request("council.spawn-class",{class=event.value})
  elseif event.type=="activate" and action=="deploy" then ui.request("council.deploy",{class=view.spawn_class})
  elseif event.type=="activate" and action=="restart" then ui.request("council.restart")
  elseif event.type=="activate" and action=="rebind" then ui.request("council.rebind",{action=event.value})
  elseif event.type=="activate" and action=="cancel-bind" then ui.request("council.cancel-bind")
  elseif event.type=="activate" and action=="reset-aim" then ui.request("settings.apply",{values={mouse_aim=1,controller_aim=1}})
  elseif event.type=="activate" and action=="recommended" then ui.request("council.recommended")
  else
    for _,team in ipairs(view.teams) do
      if event.field==team.id then
        if event.type=="change" and action=="team-mode" then ui.request("teams.update",{team=team.id,mode=event.value})
        elseif event.type=="change" and action=="team-model" then
          if event.value=="__default" then ui.request("teams.update",{team=team.id,inherit_model=true}) else ui.request("teams.update",{team=team.id,model=event.value}) end
        elseif event.type=="change" and action=="team-pause" then ui.request("teams.update",{team=team.id,paused=event.value})
        elseif event.type=="activate" and action=="team-all" then ui.request("teams.update",{team=team.id,inherit_classes=true})
        elseif event.type=="activate" and action=="team-none" then ui.request("teams.update",{team=team.id,classes={}})
        elseif event.type=="change" and action=="team-class" then
          local classes={};for _,class in ipairs(team.classes) do
            local on=class.enabled;if event.id=="class-"..team.id.."-"..class.id then on=event.value end
            if on then classes[#classes+1]=class.id end
          end
          ui.request("teams.update",{team=team.id,classes=classes})
        end
      end
    end
  end
  local function tip(value) ui.add("tooltip_begin");ui.text(value,{wrap=true});ui.add("tooltip_end") end
  local function heading(label) ui.add("separator_text",{value=label}) end
  local function button(id,label) ui.add("button",{id=id,label=label,action=id,size={-1,0}}) end
  local function pref(id,label,kind,min,max,format)
    if kind=="bool" then ui.add("checkbox",{id="pref-"..id,label=label,action="preference",field=id,value=view.settings[id]})
    else ui.text(label);ui.add("item_width",{value=-1});ui.add("slider",{id="pref-"..id,action="preference",field=id,value=view.settings[id],min=min,max=max,format=format or "%.2f"}) end
  end
  local d=view.viewport;local f=d.font;local margin=f*.7;local width=math.min(f*25,d.width-margin*2)
  ui.add("window_begin",{id="war-council",label="War council",closable=true,pos={d.width-width-margin,view.top},size={width,math.max(f*3,d.height-view.top-margin)},flags={"no_saved_settings","no_move","no_resize"}})
  ui.add("tab_bar_begin",{id="council-tabs"})
  ui.add("tab_begin",{id="armies",label="Armies"})
  if not view.arena then
    if view.population~=nil then ui.text("Population limit per team");ui.add("item_width",{value=-1});ui.add("slider",{id="population",action="world",field="population",value=view.population,min=0,max=view.population_max,integer=true}) end
    ui.text("Reinforcement rate");ui.add("item_width",{value=-1});ui.add("slider",{id="reinforce",action="world",field="reinforce",value=view.reinforce_rate,min=0,max=3,format="%.2fx"})
    ui.add("checkbox",{id="combat",label="Autonomous warfare",action="world",field="combat",value=view.combat})
  end
  local function model_options(team)
    local options={};if team then options[#options+1]={id="__default",label="Use default model"} end
    for _,model in ipairs(view.models) do if model.visible or model.id==(team and team.model or view.selected_model) then options[#options+1]={id=model.id,label=model.label,description=model.description} end end
    return options
  end
  if view.has_teams then
    ui.text("Adaptive combat teams");tip("Scripted uses native tactics. Frozen takes a fixed copy of its model's weights. Learn trains that model's class weights.")
    ui.text("Default bot model");ui.add("item_width",{value=-1});ui.add("select",{id="default-model",action="default-model",value=view.selected_model,options=model_options(),popup_width=math.min(f*40,d.width-20)})
    local stacked=width-d.window_padding[1]*2<f*36;local can_pause=view.teams[1] and view.teams[1].can_pause
    ui.add("table_begin",{id="team-settings",columns=stacked and 2 or can_pause and 5 or 4,flags={"sizing_stretch_prop","row_bg"}})
    local columns=stacked and {"Setting","Value"} or can_pause and {"Faction","Bot mode","Bot model","Spawn classes","Pause"} or {"Faction","Bot mode","Bot model","Spawn classes"}
    for index,label in ipairs(columns) do ui.add("table_setup",{label=label,width=stacked and (index==1 and 1 or 1.3) or ({1.35,1,1.6,1,1})[index]}) end
    if not stacked then ui.add("table_headers") end
    local function stacked_label(label) if stacked then ui.add("table_row");ui.add("table_column");ui.text(label) end;ui.add("table_column");ui.add("item_width",{value=-1}) end
    for _,team in ipairs(view.teams) do
      ui.add("table_row");ui.add("table_column");ui.text(team.label,{wrap=true});stacked_label("Bot mode")
      ui.add("select",{id="mode-"..team.id,action="team-mode",field=team.id,value=team.mode,options={{id="Off",label="Scripted"},{id="Frozen",label="Frozen"},{id="Learn",label="Learn"}}})
      stacked_label("Bot model");local picker={id="model-"..team.id,action="team-model",field=team.id,value=team.inherit_model and "__default" or team.model,options=model_options(team),popup_width=math.min(f*40,d.width-20)}
      if team.inherit_model then picker.preview="Default" end;ui.add("select",picker)
      stacked_label("Spawn classes");local count=0;for _,class in ipairs(team.classes) do if class.enabled then count=count+1 end end
      ui.add("combo_begin",{id="classes-"..team.id,preview=count==0 and "None" or team.inherit_classes and "All" or tostring(count)})
      ui.add("selectable",{id="all-"..team.id,label="All classes",action="team-all",field=team.id,selected=team.inherit_classes})
      ui.add("selectable",{id="none-"..team.id,label="None",action="team-none",field=team.id,selected=not team.inherit_classes and count==0});ui.add("separator")
      for _,class in ipairs(team.classes) do ui.add("checkbox",{id="class-"..team.id.."-"..class.id,label=class.label,action="team-class",field=team.id,value=class.enabled}) end
      ui.add("combo_end");tip(view.arena and "Choose the classes available in the next round or match." or "Select the classes this team can spawn. None disables spawning. Restart for a fresh roster.")
      if team.can_pause then stacked_label("Pause spawning");ui.add("checkbox",{id="pause-"..team.id,action="team-pause",field=team.id,value=team.paused})
        tip(view.arena and "Pause this team's deployment in future rounds. Current fighters keep fighting." or "Pause this team's spawning. Current fighters keep fighting.") end
    end
    ui.add("table_end")
    for _,team in ipairs(view.teams) do if team.learner then ui.text(fmt("%s: %s · %s · updates %d",team.label,team.learner.device,team.learner.checkpoint,team.learner.updates),{wrap=true}) end end
  end
  if not view.arena then
    heading("Deploy a detachment");ui.text("Kingdom");ui.add("item_width",{value=-1});ui.add("select",{id="spawn-team",action="spawn-team",value=view.spawn_faction,options=view.spawn_teams})
    if #view.spawn_classes>0 then ui.text("Role");ui.add("item_width",{value=-1});ui.add("select",{id="spawn-class",action="spawn-class",value=view.spawn_class,options=view.spawn_classes});button("deploy","Deploy 8 soldiers") end
    button("restart","Restart this battlefield")
  end
  if notice~="" then ui.text(notice,{wrap=true}) end
  ui.add("tab_end")
  ui.add("tab_begin",{id="world",label="World"})
  pref("ui_scale","Text size","number",.75,2,"%.2fx")
  ui.add("select",{id="weather",label="Weather",action="world",field="weather",value=view.weather,options={{id=0,label="Clear"},{id=1,label="Snow"},{id=2,label="Rain"}}})
  pref("resource_bars","Overhead resource bars","bool");pref("nameplates","Overhead names","bool")
  heading("Look and aim");ui.add("small_button",{id="reset-aim",label="Reset aim sensitivity",action="reset-aim"})
  local definitions={};for _,definition in ipairs(view.setting_definitions) do definitions[definition.id]=definition end
  for _,value in ipairs({{"mouse_aim","Mouse look / aim sensitivity"},{"controller_aim","Controller look / aim sensitivity"}}) do local def=definitions[value[1]];pref(value[1],value[2],"number",def.min,def.max,"%.2fx") end
  ui.text("1.00x is the original sensitivity.",{disabled=true});heading("Mouse and controller")
  ui.text("Mouse: left button uses primary; right-drag looks and may use secondary; wheel zooms.",{wrap=true})
  ui.text("Controller: left stick moves, right stick looks, A jumps/possesses, X interacts, RT uses primary, LT uses secondary, and Start/B opens the menu.",{wrap=true})
  ui.text("Mouse and controller bindings are fixed.",{disabled=true});heading("Keyboard bindings")
  ui.text("Select an action and press a key. Existing bindings swap; Escape cancels. Escape and F10 are reserved.",{wrap=true})
  if view.pending_binding~=nil then
    for _,binding in ipairs(view.bindings) do if tonumber(binding.id)==view.pending_binding then ui.text("Press a key for "..binding.label,{color={1,.8,.4,1}}) end end
    button("cancel-bind","Cancel rebinding")
  end
  ui.add("table_begin",{id="keyboard",columns=2,flags={"sizing_stretch_prop"}});ui.add("table_setup",{label="Action",width=2});ui.add("table_setup",{label="Key",width=1})
  for _,binding in ipairs(view.bindings) do
    ui.add("table_row");ui.add("table_column");ui.text(binding.label,{wrap=true});ui.add("table_column")
    local waiting=tonumber(binding.id)==view.pending_binding
    ui.add("disabled_begin",{value=view.pending_binding~=nil and not waiting});ui.add("button",{id="bind-"..binding.id,label=waiting and "Press a key..." or binding.key~="" and binding.key or "Unbound",action="rebind",value=tonumber(binding.id),size={-1,0}});ui.add("disabled_end")
  end
  ui.add("table_end");ui.add("tab_end")
  ui.add("tab_begin",{id="graphics",label="Graphics"})
  ui.text(view.graphics_renderer~="" and view.graphics_renderer or "GPU unavailable",{wrap=true,disabled=view.graphics_renderer==""})
  ui.add("table_begin",{id="graphics-options",columns=2,flags={"sizing_stretch_same"}})
  for _,value in ipairs({{"display","Display mode"},{"preset","Quality preset"},{"resolution","Scene resolution"},{"scenery","Scenery detail"},{"actors","Actor detail"},{"effects","Effects detail"},{"camera","Character camera"},{"frame_rate","Frame rate"}}) do
    local id=value[1];local def=definitions[id];ui.add("table_row");ui.add("table_column");ui.text(value[2]);ui.add("table_column");ui.add("item_width",{value=-1})
    if id=="display" then ui.add("disabled_begin",{value=not view.fullscreen_available}) end
    if id=="resolution" then ui.add("slider",{id="graphics-"..id,action="preference",field=id,value=view.settings[id],integer=true,min=50,max=100,format="%d%%"}) else
      local options={};for _,choice in ipairs(def.choices) do if id~="preset" or choice~="Custom" then options[#options+1]={id=choice,label=choice=="Match display" and "Match display (VSync)" or choice} end end
      ui.add("select",{id="graphics-"..id,action="preference",field=id,value=view.settings[id],preview=view.settings[id]=="Match display" and "Match display (VSync)" or view.settings[id],options=options})
    end
    if id=="display" then ui.add("disabled_end") end
    if id=="camera" then tip("Used when joining battle or spectating an actor.") end
  end
  ui.add("table_end");pref("show_fps","Show FPS","bool");ui.add("separator");ui.text("Recommended  "..view.recommended_graphics,{disabled=true});button("recommended","Apply Recommended");ui.add("tab_end")
  ui.add("tab_begin",{id="sound",label="Sound"});pref("mute","Mute","bool")
  for _,value in ipairs({{"master","Master"},{"sound_effects","Effects"},{"ambience","Ambience"},{"music","Music"}}) do pref(value[1],value[2],"number",0,1,"%.2f") end
  local audio=view.audio;ui.text("Native device: "..(audio.device and "open" or "unavailable"),{wrap=true});ui.text(fmt("Voices %d / 24; peak %d",audio.voices,audio.peak))
  if audio.error~="" then ui.text(audio.error,{wrap=true}) end;if audio.music_title~="" then ui.text("Playing "..audio.music_title,{wrap=true}) end;if audio.music_error~="" then ui.text("Music unavailable. "..audio.music_error,{wrap=true}) end
  ui.add("tab_end");ui.add("tab_bar_end");ui.add("window_end");return ui.finish()
end
