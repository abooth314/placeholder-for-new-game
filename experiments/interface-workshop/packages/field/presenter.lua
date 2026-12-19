-- Owns ephemeral navigation and drafts only. World/profile/training observations
-- arrive as copies, and every outcome is requested through the native contract.
local state = { page=nil, history={}, selected=nil, seed="8147", draft={}, dirty=false,
  summary="", details="", kind="bug", include_screenshot=true, include_diagnostics=true,
  chat="", command="", address="127.0.0.1", binding=nil, notice="", settings_return="title" }

local function clone(value)
  if type(value) ~= "table" then return value end
  local result = {}; for key,item in pairs(value) do result[key] = clone(item) end; return result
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
  local next = clone(state)
  next.page = next.page or manifest.entry
  local plan = { document=next.page, patches={}, requests={}, focus=event.type=="mount" and "first" or nil }
  local function patch(op,id,value) table.insert(plan.patches,{op=op,id=id,value=value}) end
  local function text(id,value) patch("text",id,tostring(value or "")) end
  local function rows(id,template,values) table.insert(plan.patches,{op="repeat",id=id,template=template,rows=values}) end
  local function request(kind,values)
    values = values or {}; values.type=kind; values.epoch=view.epoch; values.revision=view.revision
    table.insert(plan.requests,values)
  end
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
    local previous=table.remove(next.history)
    next.page=previous and previous.page or manifest.documents[next.page].back or manifest.entry
    plan.focus=previous and previous.focus or "first"
  end
  local action=event.action or ""
  local value=event.value or ""
  if event.type=="preview" then next.history={}; go(event.document)
  elseif event.type=="back" or action=="back" then back()
  elseif event.type=="shortcut" then
    local destination=manifest.shortcuts[event.key]
    if destination==next.page then back() elseif destination then go(destination) end
  elseif event.type=="key" and next.binding then
    request("controls.bind",{action=next.binding,key=event.key}); next.binding=nil
  elseif event.type=="result" then
    next.notice=event.message or ""
    if event.accepted then
      if event.request_type=="settings.apply" then next.draft={}; next.dirty=false end
      if event.request_type=="feedback.save" then next.summary=""; next.details=""; next.notice="Preview report recorded" end
      if event.request_type=="chat.send" then next.chat="" end
      if event.request_type=="console.submit" then next.command="" end
      if event.request_type=="session.launch" then go("deployment") end
      if event.request_type=="actor.possess" or event.request_type=="session.resume" or event.request_type=="session.watch" then go("hud") end
      if event.request_type=="session.leave" then next.history={}; go("title") end
    end
  elseif action=="navigate" then go(value)
  elseif action=="select-session" then next.selected=value
  elseif action=="seed" then next.seed=value
  elseif action=="launch" then
    local seed=tonumber(next.seed)
    if not seed or seed%1~=0 then next.notice="Enter a whole-number seed" else request("session.launch",{session=next.selected or view.sessions[1].id,seed=seed}) end
  elseif action=="possess" then request("actor.possess",{actor=value})
  elseif action=="resume" then request("session.resume")
  elseif action=="watch" then request("session.watch")
  elseif action=="leave" then go("confirmation"); plan.focus="cancel-leave"
  elseif action=="confirm-leave" then request("session.leave")
  elseif action=="restart" then request("session.restart")
  elseif action=="setting-number" then
    local number=tonumber(value)
    if number then next.draft[event.field]=number; next.dirty=true end
  elseif action=="setting-cycle" then
    local def=locate(view.setting_definitions,event.field)
    local current=next.draft[def.id]; if current==nil then current=view.settings[def.id] end
    if def.kind=="bool" then next.draft[def.id]=not current
    else
      local index=1; for i,choice in ipairs(def.choices) do if choice==current then index=i%#def.choices+1 end end
      next.draft[def.id]=def.choices[index]
    end
    next.dirty=true
  elseif action=="settings-apply" then if next.dirty then request("settings.apply",{values=clone(next.draft)}) end
  elseif action=="settings-discard" then next.draft={}; next.dirty=false; next.notice="Changes discarded"
  elseif action=="bind" then next.binding=value; next.notice="Press a key · Escape cancels"
  elseif action=="team-cycle" then
    local team=locate(view.teams,value); local modes={Off="Learn",Learn="Frozen",Frozen="Off"}
    request("teams.update",{team=value,mode=modes[team.mode]})
  elseif action=="model-select" then request("model.select",{model=value})
  elseif action=="training-pause" then request("training.pause",{paused=not view.training.paused})
  elseif action=="training-speed" then request("training.speed",{speed=view.training.speed==1 and 5 or view.training.speed==5 and 20 or 1})
  elseif action=="address" then next.address=value
  elseif action=="lobby-host" then request("lobby.host")
  elseif action=="lobby-join" then request("lobby.join",{address=next.address})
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
  text("page-title",page.title)
  text("page-caption",next.page=="hud" and view.session.label or "Procedural battlefields · native curved worlds")
  text("status",next.notice)
  patch("visible","back",next.page~="title")
  if next.page=="battlefields" then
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
    text("session-name",view.session.label); rows("actors","actor",view.actors)
  elseif page.category then
    -- Each native observation has its semantic bounds; layout and widgets live here.
    local numbers,choices={},{}
    for _,def in ipairs(view.setting_definitions) do
      if def.category==page.category then
        local current=next.draft[def.id]; if current==nil then current=view.settings[def.id] end
        if def.kind=="number" then table.insert(numbers,{id=def.id,label=def.label,value=view.settings[def.id],
          display=display(view.settings[def.id]),min=def.min,max=def.max,step=def.step})
        else table.insert(choices,{id=def.id,label=def.label,display=display(view.settings[def.id])}) end
      end
    end
    rows("number-settings","setting-number",numbers); rows("choice-settings","setting-choice",choices)
    for _,def in ipairs(view.setting_definitions) do
      if def.category==page.category then
        local current=next.draft[def.id]; if current==nil then current=view.settings[def.id] end
        if def.kind=="number" then text("value-"..def.id,display(current)); patch("value","setting-"..def.id,tostring(current))
        else text("setting-"..def.id,display(current)) end
      end
    end
    patch("enabled","apply-settings",next.dirty); patch("enabled","discard-settings",next.dirty)
    if next.page=="controls" then rows("bindings","binding",view.bindings); text("bind-notice",next.binding and "Press a key · Escape cancels" or "Existing keys swap. Escape, F5 and F10 are reserved in this preview.") end
  elseif next.page=="hud" then
    text("character-name",view.hud.name); text("character-role",view.hud.role)
    for _,pool in ipairs(view.hud.pools) do
      text(pool.id.."-label",pool.label.."  "..pool.current.." / "..pool.maximum)
      patch("meter",pool.id.."-fill",pool.maximum>0 and math.min(1,math.max(0,pool.current/pool.maximum)) or 0)
    end
    rows("abilities","ability",view.hud.abilities); rows("objectives","objective",view.objectives)
    text("target-name",view.hud.target); text("match-clock",view.clock)
  elseif next.page=="scoreboard" then rows("scores","score",view.scores); text("match-result",view.result)
  elseif next.page=="teams" then rows("teams","team",view.teams)
  elseif next.page=="models" then
    local list={}; for _,model in ipairs(view.models) do
      local row=clone(model); row.selected=model.id==view.selected_model and "selected" or ""; table.insert(list,row)
    end
    rows("models","model",list)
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
    patch("value","address",next.address)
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
  return plan
end
