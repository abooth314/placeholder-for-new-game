local page="desk"
local response=""
return function(observed,event,package)
  if event.type=="preview" then page=event.document
  elseif event.action=="desk" or event.type=="back" then page="desk"
  elseif event.action=="telemetry" then page="telemetry"
  elseif event.type=="result" then response=event.message end
  local requests={}
  if event.action=="hold" then requests[1]={type="training.pause",paused=not observed.training.paused,epoch=observed.epoch,revision=observed.revision} end
  local cards={
    {label="Completed exercises",value=observed.training.completed,description="Native observation copied into the presenter"},
    {label="Optimizer updates",value=observed.training.updates,description=observed.training.paused and "Held by the preview host" or "Active fixture"}
  }
  local patches={{op="repeat",id="dispatch-cards",template="card",rows=cards},{op="text",id="response",value=response}}
  if page=="desk" then patches[#patches+1]={op="property",id="hold-training",name="background-color",value=observed.training.paused and "#bbcdb8" or "#f7f4e7"} end
  if page=="telemetry" then patches[#patches+1]={op="text",id="ledger",value=observed.session.label.." / snapshot "..observed.revision} end
  return {document=page,patches=patches,requests=requests,focus=event.type=="preview" and "first" or nil}
end
