local response=""
return function(observed,event,package)
  if event.type=="result" then response=event.message or "" end
  local requests={}
  if event.action=="attenuate" then requests[1]={type="settings.apply",values={master=0.25},epoch=observed.epoch,revision=observed.revision} end
  return {document="station",patches={{op="text",id="native-session",value=(observed.session and observed.session.label~="" and observed.session.label or observed.loading and observed.loading.label or "Session hub")},{op="text",id="native-volume",value=string.format("Master volume %.0f%%",(observed.settings and observed.settings.master or 0)*100)},{op="text",id="response",value=response}},requests=requests}
end
