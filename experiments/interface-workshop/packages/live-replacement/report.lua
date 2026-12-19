return function(view,event,bindings)
  local commands={};local role=event.role or ""
  if event.type=="change" and bindings.attachments[role] then
    commands[1]={type=bindings.attachments[role],enabled=event.checked}
  elseif event.type=="activate" then
    if bindings.actions[role] then commands[1]=bindings.actions[role]
    elseif string.sub(role,1,13)=="feedback-key-" or string.sub(role,1,16)=="feedback-letter-" then commands[1]={type="key",key=role} end
  end
  return {requests=commands}
end
