-- Owns ephemeral navigation and drafts only. World/profile/training observations
-- arrive as copies, and every outcome is requested through the native contract.
local state = { page=nil, history={}, selected=nil, seed=nil, role="frontend", arena_name="", rule_draft={}, model_draft={}, draft={}, dirty=false,
  summary="", details="", kind="bug", include_screenshot=true, include_diagnostics=true,
  chat="", command="", address="127.0.0.1", binding=nil, notice="", team=nil, parameter_draft={}, model_focus=nil, model_name="", model_notes="", model_visible=true, model_copy_name="", model_path="", checkpoint=1, backup=1, confirm_restore=false, settings_return="title" }

local function clone(value)
  if type(value) ~= "table" then return value end
  local result = {}; for key,item in pairs(value) do result[key] = clone(item) end; return result
end
local last_hud_view = nil
local function equal(left,right)
  if type(left)~=type(right) then return false end
  if type(left)~="table" then return left==right end
  for key,value in pairs(left) do if not equal(value,right[key]) then return false end end
  for key in pairs(right) do if left[key]==nil then return false end end
  return true
end
local function locate(list,id)
  for _,item in ipairs(list or {}) do if item.id == id then return item end end
end
local function display(value)
  if type(value) == "boolean" then return value and "On" or "Off" end
  if type(value) == "number" then return string.format("%.2f",value) end
  return tostring(value or "")
end
return function(view,event,manifest)
  -- Retain the already validated RML picture while its copied inputs are equal.
  -- Any input/result/open event still runs the complete presentation policy.
  if event.type=="refresh" and state.role=="hud" and state.page=="hud" and last_hud_view and equal(last_hud_view,view) then
    return {document=state.page,patches={},requests={},capture_key=state.binding~=nil}
  end
  last_hud_view=nil
  local next = clone(state)
  next.model_search=next.model_search or "";next.model_filter=next.model_filter or "all"
  if view.model_file and view.model_file.sequence~=(next.file_sequence or 0) then
    next.file_sequence=view.model_file.sequence
    if view.model_file.path~="" then next.model_path=view.model_file.path end
    if view.model_file.error~="" then next.notice=view.model_file.error end
  end
  next.page = next.page or manifest.entry
  next.seed=next.seed or tostring(view.seed or 8147)
  local plan = { document=next.page, patches={}, requests={}, focus=event.type=="mount" and "first" or nil }
  local function patch(op,id,value) table.insert(plan.patches,{op=op,id=id,value=value}) end
  local function text(id,value) patch("text",id,tostring(value or "")) end
  local function rows(id,template,values) table.insert(plan.patches,{op="repeat",id=id,template=template,rows=values}) end
  local function property(id,name,value) table.insert(plan.patches,{op="property",id=id,name=name,value=value}) end
  local function request(kind,values)
    values = values or {}; values.type=kind; values.epoch=view.epoch; values.revision=view.revision
    table.insert(plan.requests,values)
  end
  local function backup_page()
    local model=locate(view.models,next.model_focus);local checkpoint=model and model.checkpoints[next.checkpoint]
    local page=view.model_backups
    if page and page.model==next.model_focus and page.checkpoint==next.checkpoint-1 then return page.rows,page.offset,page.total end
    return checkpoint and checkpoint.backups or {},0,checkpoint and (checkpoint.backup_count or #checkpoint.backups) or 0
  end
  local function backup_index()local backups=backup_page();return backups[next.backup] and backups[next.backup].index or -1 end
  local function go(page)
    if not manifest.documents[page] then error("Unknown presentation document: "..tostring(page)) end
    if page ~= next.page then
      table.insert(next.history,{page=next.page,focus=event.id or ""})
      if #next.history > 32 then table.remove(next.history,1) end
      if page == "settings" then next.settings_return=next.page end
      next.page=page; next.binding=nil; plan.focus="first"; next.notice=""
    end
  end
  local function back()
    if next.binding then next.binding=nil; next.notice="Rebinding cancelled"; return end
    if next.dirty and (next.page=="settings" or next.page=="controls" or manifest.documents[next.page].category) then
      next.notice="Apply or discard your changes before leaving"; return
    end
    if #next.history==0 and next.role=="session" then if view.session.started then request("session.resume") end; return end
    local previous=table.remove(next.history)
    next.page=previous and previous.page or manifest.documents[next.page].back or manifest.entry
    plan.focus=previous and previous.focus or "first"
  end
  local action=event.action or ""
  local value=event.value or ""
  if event.type=="open" then
    next.role=event.role; next.history={}; next.page=(manifest.entrypoints or {})[event.role] or manifest.entry; plan.focus="first"
  elseif event.type=="hover" then next.hover=value;next.hover_id=event.id
  elseif event.type=="unhover" then if next.hover_id==event.id then next.hover=nil;next.hover_id=nil end
  elseif event.type=="intent" then
    if event.intent=="launch-session" then
      next.selected=event.session
      local chosen=locate(view.sessions,next.selected)
      if chosen and chosen.setup~="direct" then request("session.prepare",{session=next.selected})
      else request("session.launch",{session=next.selected,seed=tonumber(next.seed)}) end
    elseif event.intent=="prepared-session" then go(view.prepared.setup=="arena" and "arena" or "maps")
    else local target=(manifest.intents or {})[event.intent]; if target then go(target) end end
  elseif event.type=="preview" then next.history={}; go(event.document)
  elseif (event.type=="back" or action=="back") and next.role~="loading" then back()
  elseif event.type=="shortcut" then
    local destination=manifest.shortcuts[event.key]
    if destination==next.page then back() elseif destination then go(destination) end
  elseif event.type=="key" and next.binding then
    request("controls.bind",{action=next.binding,key=event.key}); next.binding=nil
  elseif event.type=="result" then
    next.notice=event.message or ""
    if event.accepted then
      if event.created_model then next.model_focus=event.created_model;next.model_loaded=nil;next.model_search="";next.model_filter="all" end
      if event.request_type=="settings.apply" then next.draft={}; next.dirty=false end
      if event.request_type=="feedback.save" then next.summary=""; next.details=""; next.notice="Preview report recorded" end
      if event.request_type=="chat.send" then next.chat="" end
      if event.request_type=="console.submit" then next.command="" end
      if event.request_type=="session.prepare" then go(view.prepared.setup=="arena" and "arena" or "maps") end
      if event.request_type=="arena.update" then next.rule_draft={} end
      if event.request_type=="session.parameter" and next.parameter_sent then next.parameter_draft[next.parameter_sent]=nil;next.parameter_sent=nil end
      if event.request_type=="actor.possess" or event.request_type=="session.resume" or event.request_type=="session.watch" then go("hud") end
      if event.request_type=="session.leave" then next.history={}; go("title") end
    end
  elseif action=="navigate" then go(value)
  elseif action=="select-session" then next.selected=value
  elseif action=="seed" then next.seed=value
  elseif action=="launch" then
    local seed=tonumber(next.seed)
    local chosen=locate(view.sessions,next.selected or view.sessions[1].id)
    if not seed or seed%1~=0 then next.notice="Enter a whole-number seed"
    elseif chosen.setup~="direct" then request("session.prepare",{session=chosen.id})
    else request("session.launch",{session=chosen.id,seed=seed}) end
  elseif action=="launch-prepared" then request("session.launch",{session=view.prepared.session,map=view.prepared.map,seed=tonumber(next.seed)})
  elseif action=="map-select" then request("map.select",{map=value})
  elseif action=="geometry" then request("geometry.set",{position=tonumber(value)})
  elseif action=="geometry-default" then request("geometry.set",{default=true})
  elseif action=="arena-select" then request("arena.select",{mode=value})
  elseif action=="arena-rule" then next.rule_draft[event.field]=value
  elseif action=="arena-commit-rule" then
    local values={}; local valid=true; local count=0
    for id,text in pairs(next.rule_draft) do count=count+1; local number=tonumber(text); if not number or number%1~=0 then valid=false else values[id]=number end end
    if valid and count>0 then request("arena.update",{values=values}) else next.notice="Enter a whole-number rule and press Enter" end
  elseif action=="arena-boolean" then local values={}; values[event.field]=not view.arena.rules[event.field]; request("arena.update",{values=values})
  elseif action=="arena-name" then next.arena_name=value
  elseif action=="arena-save" then request("arena.save",{name=next.arena_name})
  elseif action=="arena-discard" then next.rule_draft={}; request("arena.discard")
  elseif action=="application-quit" then request("application.quit")
  elseif action=="feedback-open" then request("feedback.open")
  elseif action=="session-map" then request("session.map")
  elseif action=="console-open" then request("console.open")
  elseif action=="deployment-faction" then request("deployment.team",{team=value})
  elseif action=="deployment-role" then request("deployment.role",{role=value})
  elseif action=="deployment-team" then request("deployment.join",{team=value,role=view.deployment.role})
  elseif action=="deployment-site" then request("deployment.site",{site=value})
  elseif action=="ability" then
    for _,ability in ipairs(view.hud.abilities) do if tostring(ability.slot)==value then
      if ability.mount then request("player.mount") else request("player.ability",{slot=ability.slot}) end
    end end
  elseif action=="possess" then request("actor.possess",{actor=value})
  elseif action=="resume" then request("session.resume")
  elseif action=="watch" then request("session.watch")
  elseif action=="leave" then go("confirmation"); plan.focus="cancel-leave"
  elseif action=="confirm-leave" then request("session.leave")
  elseif action=="restart" then request("session.restart")
  elseif action=="setting-number" then
    local number=tonumber(value)
    if number then next.draft[event.field]=number; next.dirty=true end
  elseif action=="setting-select" then
    local def=locate(view.setting_definitions,event.field)
    if def.kind=="bool" then next.draft[def.id]=value=="true" else next.draft[def.id]=value end
    next.dirty=true
  elseif action=="setting-cycle" then
    local def=locate(view.setting_definitions,event.field)
    local current=next.draft[def.id]; if current==nil then current=view.settings[def.id] end
    if def.kind=="bool" then next.draft[def.id]=not current
    else
      local index=1; for i,choice in ipairs(def.choices) do if choice==current then index=i%#def.choices+1 end end
      next.draft[def.id]=def.choices[index]
    end
    next.dirty=true
  elseif action=="settings-recommend" then next.draft.preset=view.recommended_graphics;next.dirty=true
  elseif action=="setting-check" then next.draft[event.field]=event.checked;next.dirty=true
  elseif action=="settings-apply" then if next.dirty then request("settings.apply",{values=clone(next.draft)}) end
  elseif action=="settings-discard" then next.draft={}; next.dirty=false; next.notice="Changes discarded"
  elseif action=="bind" then next.binding=value; next.notice="Press a key · Escape cancels"
  elseif action=="team-select" then next.team=value;next.team_expanded=true
  elseif action=="team-mode" then request("teams.update",{team=event.field,mode=value})
  elseif action=="team-model" then request("teams.update",{team=next.team,model=value=="inherit" and nil or value,inherit_model=value=="inherit"})
  elseif action=="team-model-row" then request("teams.update",{team=event.field,model=value=="inherit" and nil or value,inherit_model=value=="inherit"})
  elseif action=="team-close" then next.team_expanded=false
  elseif action=="team-class" then
    local team=locate(view.teams,next.team);local classes={}
    for _,item in ipairs(team.classes) do if (item.id==value and not item.enabled) or (item.id~=value and item.enabled) then table.insert(classes,item.id) end end
    request("teams.update",{team=next.team,classes=classes})
  elseif action=="team-all" then request("teams.update",{team=next.team,inherit_classes=true})
  elseif action=="team-none" then request("teams.update",{team=next.team,classes={}})
  elseif action=="team-pause" then local team=locate(view.teams,next.team);request("teams.update",{team=next.team,paused=not team.paused})
  elseif action=="parameter-edit" then next.parameter_draft[event.field]=value
  elseif action=="parameter-toggle" then local def=locate(view.parameters,value);request("session.parameter",{parameter=value,value=def.value==0 and 1 or 0})
  elseif action=="parameter-apply" then
    -- Each option is a separate native command, so the player applies one
    -- edited numeric option at a time and receives its actual owner result.
    for id,draft in pairs(next.parameter_draft) do
      local number=tonumber(draft);if number then request("session.parameter",{parameter=id,value=number});next.parameter_sent=id;break else next.notice="Enter a valid numeric option" end
    end
  elseif action=="team-cycle" then
    local team=locate(view.teams,value); local modes={Off="Learn",Learn="Frozen",Frozen="Off"}
    request("teams.update",{team=value,mode=modes[team.mode]})
  elseif action=="model-select" then request("model.select",{model=value})
  elseif action=="model-focus" then next.model_focus=value;next.model_loaded=nil;next.confirm_restore=false
  elseif action=="model-use" then request("model.select",{model=next.model_focus})
  elseif action=="model-name" then next.model_name=value
  elseif action=="model-notes" then next.model_notes=value
  elseif action=="model-visible" then next.model_visible=not next.model_visible
  elseif action=="model-copy-name" then next.model_copy_name=value
  elseif action=="model-path" then next.model_path=value
  elseif action=="model-search" then next.model_search=value
  elseif action=="model-filter" then next.model_filter=value
  elseif action=="model-checkpoint" then next.checkpoint=tonumber(value) or 1;next.backup=1;next.confirm_restore=false
  elseif action=="model-backups-older" or action=="model-backups-newer" then
    local backups,offset,total=backup_page();local target=action=="model-backups-older" and offset+64 or math.max(0,offset-64)
    if target<total then request("model.backups",{model=next.model_focus,checkpoint=next.checkpoint-1,offset=target});next.backup=1;next.confirm_restore=false end
  elseif action=="model-backup-choice" then next.backup=tonumber(value) or 1;next.confirm_restore=false
  elseif action=="model-browse" then request("model.browse",{filters={{label="Combat checkpoints",pattern="bin"},{label="All files",pattern="*"}}})
  elseif action=="model-copy-path" then request("model.copy_path",{model=next.model_focus,checkpoint=next.checkpoint-1})
  elseif action=="model-updates" then request("model.updates",{model=next.model_focus,checkpoint=next.checkpoint-1})
  elseif action=="model-edit" then request("model.edit",{model=next.model_focus,name=next.model_name,notes=next.model_notes,visible=next.model_visible})
  elseif action=="model-next-checkpoint" then local model=locate(view.models,next.model_focus);next.checkpoint=next.checkpoint%math.max(1,#model.checkpoints)+1;next.backup=1;next.confirm_restore=false
  elseif action=="model-next-backup" then local model=locate(view.models,next.model_focus);local checkpoint=model.checkpoints[next.checkpoint];next.backup=next.backup%math.max(1,#checkpoint.backups)+1
  elseif action=="model-restore" then next.confirm_restore=true
  elseif action=="model-cancel-restore" then next.confirm_restore=false
  elseif action=="model-confirm-restore" then request("model.restore",{model=next.model_focus,checkpoint=next.checkpoint-1,backup=backup_index()});next.confirm_restore=false
  elseif action=="model-backup" then request("model.backup",{model=next.model_focus,checkpoint=next.checkpoint-1})
  elseif action=="model-copy" then request("model.copy",{model=next.model_focus,checkpoint=next.checkpoint-1,name=next.model_copy_name})
  elseif action=="model-copy-backup" then request("model.copy_backup",{model=next.model_focus,checkpoint=next.checkpoint-1,backup=backup_index(),name=next.model_copy_name})
  elseif action=="model-import" then request("model.import",{model=next.model_focus,path=next.model_path,name=next.model_copy_name})
  elseif action=="training-pause" then request("training.pause",{paused=not view.training.paused})
  elseif action=="training-speed" then request("training.speed",{speed=view.training.speed==1 and 5 or view.training.speed==5 and 20 or 1})
  elseif action=="address" then next.address=value
  elseif action=="lobby-port" then next.port=value
  elseif action=="lobby-host" then request("lobby.host",{session=next.selected or view.sessions[1].id,port=tonumber(next.port) or view.lobby.port})
  elseif action=="lobby-join" then request("lobby.join",{address=next.address,port=tonumber(next.port) or view.lobby.port})
  elseif action=="lobby-ready" then request("lobby.ready")
  elseif action=="lobby-leave" then request("lobby.leave")
  elseif action=="chat-edit" then next.chat=value
  elseif action=="chat-send" then request("chat.send",{text=next.chat})
  elseif action=="console-edit" then next.command=value
  elseif action=="console-send" then request("console.submit",{text=next.command})
  elseif action=="feedback-summary" then next.summary=value
  elseif action=="feedback-details" then next.details=value
  elseif action=="feedback-kind" then
    next.kind=value; next.include_screenshot=value=="bug"; next.include_diagnostics=value=="bug"
  elseif action=="feedback-screenshot" then next.include_screenshot=not next.include_screenshot
  elseif action=="feedback-diagnostics" then next.include_diagnostics=not next.include_diagnostics
  elseif action=="feedback-save" then
    request("feedback.save",{kind=next.kind,summary=next.summary,details=next.details,
      screenshot=next.include_screenshot,diagnostics=next.include_diagnostics})
  end

  plan.document=next.page
  local page=manifest.documents[next.page]
  for _,role in ipairs({"frontend","session","hud","console","loading","training","chat"}) do table.insert(plan.patches,{op="class",id="interface-root",name=role,value=next.role==role}) end
  for _,style in ipairs({"title","simple","wide"}) do
    local enabled=style=="title" and next.page=="title" or style=="simple" and (next.page=="title" or next.page=="pause" or next.page=="settings" or next.page=="confirmation") or style=="wide" and (next.page=="models" or next.page=="teams" or next.page=="arena" or next.page=="battlefields" or next.page=="maps")
    table.insert(plan.patches,{op="class",id="interface-root",name="menu-"..style,value=enabled or false})
  end
  patch("image","menu-backdrop",(manifest.vectors or {}).backdrop or "")
  text("page-title",next.page=="pause" and (view.session.started and "Paused" or view.session.label) or page.title)
  text("page-caption",next.page=="hud" and view.session.label or "Procedural battlefields · native curved worlds")
  text("status",next.notice)
  patch("visible","back",next.page~="title" and next.page~="pause" and next.page~="loading")
  if next.page=="pause" then
    local caps={};for _,cap in ipairs(view.capabilities) do caps[cap]=true end
    patch("visible","resume",caps["session.resume"] or false)
    patch("visible","pause-teams",caps["teams.update"] or false)
    text("pause-character",view.session.character_label);text("pause-watch",view.session.watch_label);text("pause-leave",view.session.exit_label)
    patch("visible","pause-map",caps["session.map"] or false)
    patch("visible","pause-restart",caps["session.restart"] or false)
    patch("visible","pause-console",caps["console.open"] or false)
  elseif next.page=="battlefields" then
    local list={}
    next.selected=next.selected or view.sessions[1].id
    for _,session in ipairs(view.sessions) do
      table.insert(list,{id=session.id,label=session.label,description=session.description,
        selected=session.id==next.selected and "selected" or ""})
    end
    rows("sessions","session",list)
    local selected=locate(view.sessions,next.selected) or view.sessions[1]
    text("session-name",selected.label); text("session-description",selected.description)
    text("session-rules",selected.rules); patch("value","seed",next.seed)
  elseif next.page=="deployment" then
    text("session-name",view.session.label)
    text("deployment-note",view.session.character_note or "");patch("visible","deployment-note",(view.session.character_note or "")~="")
    local factions={};for i,item in ipairs(view.deployment.teams) do table.insert(factions,{key=i,id=item.id,label=item.label,selected=item.id==view.deployment.team and "selected" or ""}) end
    rows("deployment-factions","deployment-faction",factions);patch("visible","deployment-faction-picker",view.deployment.pick_team or false)
    local list={};for i,item in ipairs(view.deployment.roles) do local row=clone(item);row.key=i;row.selected=item.id==view.deployment.role and "selected" or "";table.insert(list,row) end
    rows("deployment-roles","deployment-role",list)
    list={};for i,item in ipairs(view.deployment.teams) do local row=clone(item);row.key=i;table.insert(list,row) end
    rows("deployment-teams","deployment-team",list)
    for i,item in ipairs(view.deployment.teams) do patch("enabled","join-"..i,item.allowed);patch("visible","join-"..i,not view.deployment.pick_team or item.id==view.deployment.team) end
    list={};for i,item in ipairs(view.deployment.sites or {}) do local row=clone(item);row.key=i;row.selected=item.id==view.deployment.site and "selected" or "";table.insert(list,row) end
    rows("deployment-sites","deployment-site",list);patch("visible","site-heading",#list>0)
    for i,item in ipairs(view.deployment.sites or {}) do patch("enabled","site-"..i,item.allowed) end
  elseif next.page=="maps" or next.page=="arena" then
    local list={}; for _,map in ipairs(view.maps or {}) do local row=clone(map); row.selected=map.id==view.prepared.map and "selected" or ""; table.insert(list,row) end
    rows("maps","map",list); patch("value","seed",next.seed)
    if next.page=="maps" then text("curvature-label",view.curvature.label); patch("value","curvature",tostring(view.curvature.position))
    else
      local modes={}; for _,mode in ipairs(view.arena.modes) do local row=clone(mode); row.selected=mode.id==view.arena.selected and "selected" or ""; table.insert(modes,row) end
      rows("arena-modes","arena-mode",modes)
      text("arena-name",view.arena.name); text("arena-description",view.arena.description); text("arena-issue",view.arena.issue~="" and view.arena.issue or view.arena.error)
      local fields={}; for _,def in ipairs(manifest.arena_fields) do local row=clone(def); row.value=view.arena.rules[def.id]; table.insert(fields,row) end
      rows("arena-rules","arena-rule",fields)
      for id,draft in pairs(next.rule_draft) do patch("value","rule-"..id,draft) end
      text("arena-survival",view.arena.rules.survival_wins and "Last team standing: On" or "Last team standing: Off")
      text("arena-spawns",view.arena.rules.randomize_team_spawns and "Random team spawns: On" or "Random team spawns: Off")
      patch("value","arena-save-name",next.arena_name)
    end
  elseif next.page=="confirmation" then text("confirm-leave",view.session.exit_label)
  elseif next.page=="loading" then
    text("loading-label","Loading "..view.loading.label);text("loading-message",view.loading.message)
    patch("visible","loading-message",view.loading.message~="")
    -- RmlUi measures shrink-to-fit with a zero percentage base; retain an absolute viewport cap.
    property("frame","max-width",tostring(((view.viewport or {}).width or 1280)*.9).."dp")
  elseif page.category then
    if next.page~="controls" then
      patch("visible","graphics-info",next.page=="graphics");patch("visible","graphics-recommend",next.page=="graphics")
      if next.page=="graphics" then text("graphics-info",view.graphics_renderer.." · Recommended "..view.recommended_graphics) end
    end
    -- Each native observation has its semantic bounds; layout and widgets live here.
    local numbers,choices={},{}
    for _,def in ipairs(view.setting_definitions) do
      if def.category==page.category then
        local current=next.draft[def.id]; if current==nil then current=view.settings[def.id] end
        if def.kind=="number" then table.insert(numbers,{id=def.id,label=(manifest.labels or {})[def.id] or def.label,value=view.settings[def.id],
          display=display(view.settings[def.id]),min=def.min,max=def.max,step=def.step})
        else table.insert(choices,{id=def.id,kind=def.kind,label_for=(def.kind=="bool" and "checkbox-" or "setting-")..def.id,label=(manifest.labels or {})[def.id] or def.label,display=display(view.settings[def.id])}) end
      end
    end
    rows("number-settings","setting-number",numbers); rows("choice-settings","setting-choice",choices)
    for _,def in ipairs(view.setting_definitions) do
      if def.category==page.category then
        local current=next.draft[def.id]; if current==nil then current=view.settings[def.id] end
        if def.kind=="number" then text("value-"..def.id,display(current)); patch("value","setting-"..def.id,tostring(current))
        elseif def.kind=="bool" then patch("checked","checkbox-"..def.id,current);patch("visible","checkmark-"..def.id,current)
        else
          local options={}
          for _,choice in ipairs(def.kind=="bool" and {true,false} or def.choices) do
            table.insert(options,{id=tostring(choice),label=((manifest.choice_labels or {})[def.id] or {})[choice] or display(choice)})
          end
          rows("setting-"..def.id,"select-option",options);patch("value","setting-"..def.id,tostring(current))
        end
      end
    end
    patch("enabled","apply-settings",next.dirty); patch("enabled","discard-settings",next.dirty)
    if next.page=="controls" then rows("bindings","binding",view.bindings); text("bind-notice",next.binding and "Press a key · Escape cancels" or "Existing keys swap. Escape and F10 are reserved.") end
  elseif next.page=="hud" then
    patch("image","character-portrait",view.hud.portrait or "");patch("visible","character-portrait",(view.hud.portrait or "")~="")
    local title_end=#view.hud.name+1
    for i=1,#view.hud.name do local byte=string.byte(view.hud.name,i);if byte==10 or byte==13 then title_end=i;break end end
    text("character-name",string.sub(view.hud.name,1,title_end-1));text("character-role",view.hud.role)
    local status=view.hud.combat and "In combat" or ""
    for _,effect in ipairs(view.hud.statuses or {}) do if effect.dazed or effect.id=="dazed" or effect.id=="core:dazed" then status="Dazed "..string.format("%.1fs",effect.remaining);break end end
    text("character-status",status)
    local vp=view.viewport or {};local viewport=vp.width or 1280;local height=vp.height or 800
    local density=vp.density or 1;local font=vp.font or 15.111111;local edge=math.max(8/density,font*.7)
    local panel_width=math.min(font*17.1,viewport*.43)
    local dp=function(value)return string.format("%.4fdp",value)end
    local pools={};for i,pool in ipairs(view.hud.pools) do table.insert(pools,{key=i,id=pool.id,kind=pool.kind,tooltip=pool.id=="health" and "ward" or ""}) end;rows("resource-pools","pool",pools)
    local breath=false;for _,pool in ipairs(view.hud.pools) do if pool.id=="breath" then breath=true end end
    local panel_height=font*(7.15+(breath and 1.37 or 0));local panel_y=math.max(edge,height-edge-panel_height)
    property("character-panel","font-size",dp(font));property("character-panel","width",dp(panel_width))
    property("character-panel","height",dp(panel_height));property("character-panel","left",dp(edge));property("character-panel","top",dp(panel_y))
    property("character-strip","width",dp(math.max(2/density,font*.13)))
    for i,pool in ipairs(view.hud.pools) do
      local label=(manifest.pool_labels or {})[pool.id] or pool.id
      if pool.id=="resource" then label=({[1]="Mana",[3]="Rage",[4]="Focus",[5]="Energy"})[pool.kind] or label end
      if pool.id=="stamina" and view.hud.sprinting then label="Sprinting" end
      if pool.id=="breath" then label=pool.current<=0 and "Drowning - find air" or (view.hud.breath_wet and "Breath (seconds)" or "Breath - recovering") end
      text("pool-"..i.."-label",label)
      local absorb=pool.id=="health" and view.hud.absorb or 0
      text("pool-"..i.."-amount",string.format("%.0f / %.0f",pool.current,pool.maximum)..(absorb>0 and string.format("  +%.0f",absorb) or ""))
      property("pool-"..i,"top",dp(font*({health=0,resource=1.37,stamina=2.74,breath=4.11})[pool.id]))
      patch("visible","pool-"..i,pool.maximum>0)
      local progress=pool.maximum>0 and math.min(1,math.max(0,pool.current/pool.maximum)) or 0
      patch("meter","pool-"..i.."-fill",progress)
      local ward=pool.maximum>0 and math.min(1,math.max(0,absorb/pool.maximum)) or 0
      local overflow=math.max(0,progress+ward-1)
      for _,segment in ipairs({{name="ward",left=progress,width=math.min(ward,1-progress)},{name="overflow",left=1-overflow,width=overflow}}) do
        local id="pool-"..i.."-"..segment.name
        patch("visible",id,segment.width>0);property(id,"left",tostring(segment.left*100).."%");property(id,"width",tostring(segment.width*100).."%")
        patch("image",id.."-image",segment.width>0 and ((manifest.vectors or {}).ward or "") or "")
      end
      patch("visible","pool-"..i.."-ward-tip",overflow>0)
    end
    local abilities={};for _,ability in ipairs(view.hud.abilities) do
      local row=clone(ability);local low=not ability.god and ability.cost>ability.available
      row.state=ability.hidden and "Hidden" or ability.primed and "Primed" or ability.mounted and "Mounted" or ability.cooldown>0 and string.format("%.1f s",ability.cooldown) or low and "Low resource" or "Ready"
      row.state_class=low and "low-resource" or (ability.hidden or ability.primed or ability.mounted) and "selected" or ""
      row.state_class=row.state_class..((ability.icon or "")=="" and " no-picture" or "")
      row.cooldown_label=ability.cooldown>0 and not ability.hidden and not ability.primed and string.format(ability.cooldown<10 and "%.1f" or "%.0f",ability.cooldown<10 and ability.cooldown or math.ceil(ability.cooldown)) or ""
      row.active_label=ability.hidden and "HIDDEN" or ability.primed and "PRIMED" or ""
      row.tooltip=ability.description.." · "..string.format("Cost %.0f · Cooldown %.1f s · Range %.1f m",ability.cost,ability.duration,ability.range)
      if ability.mount then row.tooltip="Stand still outdoors and out of combat to mount. Press again to dismount." end
      table.insert(abilities,row)
    end
    local tiles={};for _,ability in ipairs(abilities) do table.insert(tiles,{slot=ability.slot,label=ability.label,binding=ability.binding}) end
    rows("abilities","ability",tiles)
    local gap=font*.35;local pad=gap;local count=#abilities
    local map_size=math.min(font*8.6,viewport*.2,height*.24)*1.12
    local right_limit=viewport-map_size-(vp.window_padding or 13)*2-edge
    local available=right_limit-(edge+panel_width+edge)-pad*2-gap*math.max(0,count-1)
    local tile=math.max(font*.85,math.min(font*3.2,available/math.max(1,count)))
    local bar_width=tile*count+gap*math.max(0,count-1)+pad*2;local bar_height=tile+pad*2+font*.72
    local bar_x=(viewport-bar_width)*.5;local bar_y=height-edge-bar_height
    if bar_x<edge+panel_width+edge then
      if edge+panel_width+edge+bar_width<=right_limit+.5/density then bar_x=edge+panel_width+edge
      else bar_x=math.max(edge,math.min(bar_x,right_limit-bar_width));bar_y=math.max(edge,panel_y-edge-bar_height) end
    end
    patch("visible","ability-bar",count>0)
    property("ability-bar","font-size",dp(font));property("ability-bar","width",dp(bar_width));property("ability-bar","height",dp(bar_height))
    property("ability-bar","left",dp(bar_x));property("ability-bar","top",dp(bar_y))
    property("ability-strip","height",dp(math.max(1/density,font*.09)))
    property("hud-cursor-hint","top",dp(pad+tile+font*.12))
    local observed_cast=view.hud.cast or {};local cast=nil
    if next.cast_actor~=view.hud.identity then next.cast=nil end
    next.cast_actor=view.hud.identity
    if observed_cast.active then
      next.cast=clone(observed_cast);cast=next.cast
    elseif next.cast then
      if not next.cast.result then
        next.cast.result=((next.cast.kind=="mount" and observed_cast.mount_complete) or
          (next.cast.kind~="mount" and observed_cast.weapon_complete)) and "complete" or "interrupted"
        next.cast.expires=(view.hud.time or 0)+.55
      end
      if (view.hud.time or 0)<next.cast.expires then cast=next.cast else next.cast=nil end
    end
    patch("visible","cast-bar",cast~=nil)
    if cast then
      local fraction=math.max(0,math.min(1,cast.elapsed/cast.duration))
      if cast.result=="complete" then fraction=1 end
      local ready=not cast.result and cast.held and fraction>=1
      local cast_width=math.min(font*23,viewport-edge*2)
      local cast_x=(viewport-cast_width)*.5;local cast_y=bar_y-edge-font*2.8
      if cast_x<edge+panel_width+edge then cast_y=math.min(cast_y,panel_y-edge-font*2.8) end
      property("cast-bar","font-size",dp(font));property("cast-bar","width",dp(cast_width))
      property("cast-bar","left",dp(cast_x));property("cast-bar","top",dp(math.max(edge,cast_y)))
      patch("image","cast-icon",cast.icon or "");patch("visible","cast-icon",(cast.icon or "")~="")
      text("cast-stage",cast.result=="complete" and "Complete" or cast.result=="interrupted" and "Cast stopped" or
        ready and "Ready · release to fire" or cast.kind=="mount" and "Mounting" or cast.kind=="draw" and "Drawing" or cast.kind=="load" and "Loading" or "Casting")
      local cast_name=cast.name~="" and cast.name or ({draw="Draw bow",load="Load siege shot",charge="Charge spell"})[cast.kind] or "Casting"
      text("cast-name",cast.result=="interrupted" and "Interrupted" or cast_name)
      text("cast-time",cast.result and "" or ready and "Ready" or string.format("%.1f s",math.max(0,cast.duration-cast.elapsed)))
      patch("meter","cast-fill",fraction);property("cast-spark","left",tostring(fraction*100).."%")
      patch("visible","cast-spark",not cast.result and fraction>0 and fraction<1)
      for _,name in ipairs({"complete","interrupted","ready"}) do
        table.insert(plan.patches,{op="class",id="cast-bar",name=name,value=name=="ready" and ready or cast.result==name})
      end
    end
    for i,ability in ipairs(abilities) do
      property("ability-"..ability.slot,"width",dp(tile));property("ability-"..ability.slot,"height",dp(tile))
      property("ability-"..ability.slot,"left",dp(pad+(i-1)*(tile+gap)));property("ability-"..ability.slot,"top",dp(pad))
      patch("enabled","ability-"..ability.slot,view.hud.interactive and view.hud.controlled)
      patch("image","ability-picture-"..ability.slot,ability.icon or "")
      patch("meter","mount-progress-"..ability.slot,ability.mount and ability.cooldown>0 and math.max(0,math.min(1,1-ability.cooldown/ability.duration)) or 0)
      text("ability-cooldown-"..ability.slot,ability.cooldown_label);text("ability-state-"..ability.slot,ability.active_label)
      table.insert(plan.patches,{op="class",id="ability-"..ability.slot,name="low-resource",value=not ability.god and ability.cost>ability.available})
      table.insert(plan.patches,{op="class",id="ability-"..ability.slot,name="selected",value=(ability.hidden or ability.primed or ability.mounted) and true or false})
      table.insert(plan.patches,{op="class",id="ability-"..ability.slot,name="no-picture",value=(ability.icon or "")==""})
    end
    local hovered=nil;for _,ability in ipairs(abilities) do if tostring(ability.slot)==next.hover then hovered=ability end end
    local ward_hover=next.hover=="ward" and view.hud.absorb>0
    patch("visible","ability-tooltip",hovered~=nil or ward_hover)
    if hovered then
      text("tooltip-name",hovered.label);text("tooltip-description",hovered.mount and "Mount for increased movement speed. Stand still outdoors and out of combat for the three-second cast. Press again to dismount." or hovered.description)
      text("tooltip-cost",hovered.mount and "" or string.format("Cost %.0f · Cooldown %.1f s · Range %.1f m",hovered.cost,hovered.duration,hovered.range))
      text("tooltip-state",hovered.state);text("tooltip-binding",hovered.binding)
    end
    if ward_hover then text("tooltip-name","Ward");text("tooltip-description",string.format("%.1f damage absorption",view.hud.absorb));text("tooltip-cost","");text("tooltip-state","");text("tooltip-binding","") end
    if hovered or ward_hover then property("ability-tooltip","left",dp(math.max(edge,math.min(bar_x,viewport-320))));property("ability-tooltip","bottom",dp(height-bar_y+edge)) end
    text("target-name",view.hud.target);patch("visible","hud-target",view.hud.target~="")
    text("hud-cursor-hint",view.hud.controlled and view.hud.cursor_key~="" and ("Hold "..view.hud.cursor_key.." to inspect") or "")
  elseif next.page=="scoreboard" then rows("scores","score",view.scores); text("match-result",view.result)
  elseif next.page=="teams" then
    local selected=locate(view.teams,next.team) or view.teams[1];next.team=selected and selected.id or nil
    local list={};for i,team in ipairs(view.teams) do local row={id=team.id,label=team.label,count=team.count,key=i,selected=team.id==next.team and "selected" or ""};table.insert(list,row) end
    rows("teams","team",list);text("team-heading",selected and selected.label or "No configurable teams")
    local models={{id="inherit",label="Default"}};local defaults={}
    for _,model in ipairs(view.models) do
      local option={id=model.id,label=model.label}
      if model.visible then table.insert(models,option) end
      if model.visible or model.id==view.selected_model then table.insert(defaults,option) end
    end
    rows("default-model-picker","select-option",defaults);patch("value","default-model-picker",view.selected_model)
    for i,team in ipairs(view.teams) do
      patch("value","team-mode-"..i,team.mode)
      local options=clone(models);local chosen=locate(view.models,team.model)
      if chosen and not chosen.visible then table.insert(options,{id=chosen.id,label=chosen.label}) end
      rows("team-model-"..i,"select-option",options);patch("value","team-model-"..i,team.inherit_model and "inherit" or team.model)
      local enabled=0;for _,class in ipairs(team.classes or {}) do if class.enabled then enabled=enabled+1 end end
      text("team-select-"..i,team.inherit_classes and "All" or enabled==0 and "None" or tostring(enabled))
      text("team-status-"..i,team.learner and (team.learner.device.." · "..team.learner.checkpoint.." · "..team.learner.updates.." updates") or "")
    end
    patch("visible","team-roster",next.team_expanded or false)
    list={};for i,item in ipairs(selected and selected.classes or {}) do table.insert(list,{key=i,id=item.id,label=item.label,selected=item.enabled and "selected" or "",state=item.enabled and "On" or "Off"}) end
    rows("team-classes","team-class",list);patch("visible","team-pause",selected and selected.can_pause or false);text("team-pause",selected and selected.paused and "Resume spawning" or "Pause spawning")
    local numbers,booleans={},{}
    for _,def in ipairs(view.parameters or {}) do local row=clone(def);row.label=(manifest.parameter_labels or {})[def.id] or def.label
      if def.boolean then row.state=def.value==0 and "Off" or "On";table.insert(booleans,row) else table.insert(numbers,row) end end
    rows("parameter-numbers","parameter-number",numbers);rows("parameter-bools","parameter-bool",booleans);patch("visible","session-options",#numbers+#booleans>0);patch("visible","parameter-apply",#numbers>0)
    for id,draft in pairs(next.parameter_draft) do patch("value","parameter-"..id,draft) end
  elseif next.page=="models" then
    local focused=locate(view.models,next.model_focus) or locate(view.models,view.selected_model) or view.models[1]
    next.model_focus=focused and focused.id or nil
    local list={};local needle=string.lower(next.model_search)
    for i,model in ipairs(view.models) do
      local visible=next.model_filter=="all" or next.model_filter=="visible" and model.visible or next.model_filter=="hidden" and not model.visible
      local found=needle=="" or string.contains(string.lower(model.label),needle) or string.contains(string.lower(model.summary or ""),needle) or string.contains(string.lower(model.description),needle)
      if visible and found then local row={id=model.id,label=model.label,description=model.description,key=i,selected=model.id==next.model_focus and "selected" or ""};table.insert(list,row) end
    end
    rows("models","model",list);text("model-error",view.model_error);text("model-heading",focused and focused.label or "No installed models");text("model-origin",focused and focused.origin or "")
    patch("value","model-search",next.model_search);patch("value","model-filter",next.model_filter);text("model-result-count",#list.." of "..#view.models.." models")
    text("model-family",focused and focused.family or "");text("model-summary",focused and focused.summary or "")
    patch("enabled","model-use",focused~=nil)
    local manage=false;for _,cap in ipairs(view.capabilities) do if cap=="model.edit" then manage=true end end
    patch("visible","model-manager",manage and focused~=nil and not focused.read_only)
    if focused then
      if next.model_loaded~=focused.id then next.model_loaded=focused.id;next.model_name=focused.label;next.model_notes=focused.description;next.model_visible=focused.visible;next.checkpoint=1;next.backup=1 end
      patch("value","model-name",next.model_name);patch("value","model-notes",next.model_notes);patch("value","model-copy-name",next.model_copy_name);patch("value","model-import-path",next.model_path)
      text("model-visible",next.model_visible and "Visible in model pickers" or "Hidden in model pickers")
      local checkpoint=(focused.checkpoints or {})[next.checkpoint]
      local contexts={};for index,item in ipairs(focused.checkpoints or {}) do table.insert(contexts,{id=index,label=item.label}) end
      rows("model-checkpoint-picker","select-option",contexts);patch("value","model-checkpoint-picker",tostring(next.checkpoint))
      text("model-checkpoint",checkpoint and (checkpoint.label.." · "..(checkpoint.saved and (checkpoint.modified or "").." · "..string.format("%.2f MiB",checkpoint.bytes/1048576) or "No saved checkpoint; uses seed")) or "No checkpoint contexts")
      patch("enabled","model-backup",checkpoint and checkpoint.saved or false)
      local backup_rows,backup_offset,backup_total=backup_page();local backup=backup_rows[next.backup];text("model-backup-label",backup and backup.label or "No backup selected");patch("enabled","model-restore",backup~=nil)
      local backups={};for index,item in ipairs(backup_rows) do table.insert(backups,{id=index,label=(item.modified or item.label).." · "..string.format("%.2f MiB",item.bytes/1048576)}) end
      rows("model-backup-picker","select-option",backups);patch("value","model-backup-picker",tostring(next.backup));patch("enabled","model-copy-backup",backup~=nil)
      patch("visible","model-backup-pages",backup_total>64);text("model-backup-range",backup_total>0 and tostring(backup_offset+1).."–"..tostring(backup_offset+#backup_rows).." of "..backup_total or "No backups")
      patch("enabled","model-backups-newer",backup_offset>0);patch("enabled","model-backups-older",backup_offset+#backup_rows<backup_total)
      patch("enabled","model-copy-path",checkpoint~=nil);patch("enabled","model-updates",checkpoint~=nil);patch("enabled","model-browse",not (view.model_file and view.model_file.busy))
      local update=view.model_updates;local updates=update and update.model==focused.id and update.checkpoint==next.checkpoint-1 and update.rows or {}
      rows("model-updates-rows","stat",updates);patch("visible","model-updates-rows",#updates>0)
      patch("visible","model-restore-confirm",next.confirm_restore and backup~=nil)
    end
  elseif next.page=="training" then
    text("training-lesson",view.training.lesson); text("training-phase",view.training.phase)
    text("training-pause",view.training.paused and "Resume" or "Pause")
    text("training-speed",display(view.training.speed).."x speed")
    text("training-summary",view.training.completed.." exercises completed · "..view.training.updates.." optimizer updates")
    text("training-checkpoint",view.training.checkpoint); rows("training-classes","training",view.training.classes)
    text("training-frozen",view.training.frozen)
  elseif next.page=="lobby" then
    text("lobby-state",view.lobby.status); text("lobby-members",view.lobby.members)
    text("lobby-ready",view.lobby.ready and "Not ready" or "Ready")
    patch("value","address",next.address);next.port=next.port or tostring(view.lobby.port);patch("value","lobby-port",next.port)
    local list={};for _,item in ipairs(view.sessions) do local row=clone(item);row.selected=item.id==(next.selected or view.sessions[1].id) and "selected" or "";table.insert(list,row) end;rows("lobby-sessions","lobby-session",list)
  elseif next.page=="console" then rows("console-lines","line",view.console); patch("value","command",next.command)
  elseif next.page=="chat" then rows("chat-lines","line",view.chat); patch("value","chat-text",next.chat)
  elseif next.page=="feedback" then
    patch("value","feedback-summary",next.summary); patch("value","feedback-details",next.details)
    text("feedback-screenshot",next.include_screenshot and "Screenshot: included" or "Screenshot: excluded")
    text("feedback-diagnostics",next.include_diagnostics and "Diagnostics: included" or "Diagnostics: excluded")
    table.insert(plan.patches,{op="class",id="kind-bug",name="selected",value=next.kind=="bug"})
    table.insert(plan.patches,{op="class",id="kind-suggestion",name="selected",value=next.kind=="suggestion"})
  elseif next.page=="inspector" then rows("inspection","stat",view.inspection)
  elseif next.page=="tactical" then rows("objectives","objective",view.objectives)
  end
  plan.capture_key=next.binding~=nil
  state=next
  if event.type=="refresh" and next.role=="hud" and next.page=="hud" then last_hud_view=clone(view) end
  return plan
end
