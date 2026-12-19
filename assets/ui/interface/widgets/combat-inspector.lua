local typed_filter=""
return function(view,event,manifest)
  local ui=gui(view,manifest);local d=view.viewport;local f=d.font;local fmt=string.format
  if event.type=="activate" and event.action=="debug" then ui.request("combat.debug",{enabled=not view.drawing})
  elseif event.type=="change" and event.action=="empty" then ui.request("combat.empty",{enabled=event.value})
  elseif event.type=="change" and event.action=="filter" then typed_filter=event.value end
  local function hint(value)ui.add("tooltip_begin");ui.text(value,{wrap=true,wrap_at=f*29});ui.add("tooltip_end")end
  local function tree(id,label,help)ui.add("tree_begin",{id=id,label=label});if help then hint(help) end end
  local function collapse(id,label,open,help)ui.add("collapsing_begin",{id=id,label=label,default_open=open or false});if help then hint(help) end end
  local function finish_tree()ui.add("tree_end")end
  local function finish_collapse()ui.add("collapsing_end")end
  local states={labels={['0']="Masked",['1']="Ready",['2']="Chosen",['3']="Empty",['4']="Release",['5']="Keep"},color_map={['2']={.65,.91,.62,1},['0']={.68,.74,.66,1}},tooltip="help"}
  local function table_view(id,query,columns,options)
    options=options or {};options.id=id;options.source="decision";options.query=query;options.columns=columns;options.scroll=options.scroll or false;options.clip=options.clip or false;ui.add("data_table",options)
  end
  local function values(id,query,headers)
    table_view(id,query,{{label=headers and "Input" or "Signal",field="label",weight=headers and 1.4 or 3,wrap=true,tooltip="help"},{label="Value",field="real",imaginary_field="imaginary",polar_field="polar",format="%.5g",tooltip="help"}},{headers=headers or false})
  end
  local function scores(id,kind)
    table_view(id,{kind=kind},{{label="Slot",field="index",fixed=0,tooltip="help"},{label="Output",field="label",wrap=true,tooltip="help"},{label="Score",field="score",fixed=f*4,format="%.5g",tooltip="help"},{label="State",field="state",fixed=f*3.7,labels=states.labels,color_map=states.color_map,tooltip="help"}})
  end
  local function contacts_table(id,kind)
    table_view(id,{kind=kind},{{label="Contact",field="slot",fixed=f*3,tooltip="help"},{label="Description",field="description",wrap=true,tooltip="help"},{label="Actor",field="actor",wrap=true,tooltip="help"},{label="Score",field="score",fixed=f*7,format="%.5g",tooltip="help"},{label=kind=="retention" and "Choice" or "State",field="state",fixed=f*4.5,labels=states.labels,tooltip="help"}})
  end
  local margin=f*.7;local top=math.max(f*6.4,d.height*.18);local sandbox=view.right_inset>0
  ui.add("window_begin",{id="bot-decisions",label="Bot decisions",pos={sandbox and d.width-margin-view.right_inset or margin,top},pivot={sandbox and 1 or 0,0},first_pos=true,size={math.min(f*25,d.width*.41),math.max(125,d.height-top-(sandbox and 2*margin or f*4.5))},first_size=true,flags={"no_saved_settings","no_focus_on_appearing"}})
  ui.text(view.name.."  "..view.identity,{wrap=true});hint("Native actor name and lifetime identity currently being inspected. Neural values below are from its most recently completed saved decision.")
  ui.add("button",{id="debug",label=view.drawing and "Debug: on" or "Debug"});ui.add("same_line");ui.text(view.drawing and "Live targeting overlay" or "Draw targeting overlay",{disabled=true});hint("Draw this AI's native search volume and retained contact slots. Resets off whenever the selected actor changes.")
  if view.debug then local debug=view.debug;local r=debug.route;local e=debug.effects
    if r or e then collapse("requests","Path and effect requests",true)
      if r then local names={"None","Ready","No support","Pending","Unreachable","Busy","Out of range","Stale"};ui.text(fmt("Route: %s / %.2fs ago",r.stale and "Stale geometry" or names[r.status+1],r.age),{color=rgba(255,171,66,250)});hint("Latest native route reply and its simulation age. Pending, stale and unreachable replies are distinct from a successful supported route.")
        ui.text("Orange: full route. P1-P5: logarithmic reply samples.",{wrap=true});hint("The line traces the recorded solver route on native support surfaces. The markers are its sparse reply points, around 2, 4, 8, 16 and 32 metres. Saved model inputs may refer to an earlier reply. The endpoint diamond is the resolved route goal.")
        tree("path-details","Path request details");ui.text(fmt("Length %.2f m / travel %.2fs",r.length,r.travel));hint("Length along the actual native supported route, and its native travel-time estimate. These are not a chart straight line or screen-space distance.");ui.text(fmt("%u solver vertices / %u drawing points",r.vertices,r.drawing_points));hint("Solver vertices describe the native route; drawing points are its bounded, surface-following debug sampling.")
        if r.status==1 and not r.complete then ui.text("Full drawing unavailable or capped; no line is invented across missing segments.",{wrap=true}) end;if r.stale then ui.text("The reply belongs to older geometry.",{disabled=true}) end
        for _,p in ipairs(r.samples) do ui.text(fmt("P%u  %s %.2f m",p.index,p.endpoint and "Endpoint at" or "Around",p.distance));hint("Saved native route sample at approximately 2, 4, 8, 16 or 32 metres along the route, shortened to the endpoint when the route is shorter.") end
        ui.text("Turn and floor-change markers are separate from P1-P5.",{disabled=true});hint("The route reply also supplies its next turn and next floor-height change. These markers are additional channels, not replacements for the five logarithmic route samples.");finish_tree()
      end
      if e then ui.text("Buff/debuff request "..e.target,{color=rgba(255,115,226,250)});hint("Lifetime actor ID whose buffs and debuffs were inspected. The magenta ring locates this request's subject.");ui.text(fmt("%.2fs ago / reply %s then",e.age,e.available and "available" or "unavailable"),{disabled=true});hint("Magenta outer rings with four notches mark the latest effects-inspection target. Both buffs and debuffs are requested together. This records that request's result; it does not claim that effects or visibility are still current.") end;finish_collapse()
    end
    collapse("target-debug","Targeting debug",true);ui.text("Rings: physical actors. Small markers: last seen.",{wrap=true});hint("This debug overlay can show a retained actor's physical position even when the AI cannot currently see it. It does not feed that position into the model.")
    for i,label in ipairs({"Ally","Hostile","Neutral","Focus"}) do if i>1 then ui.add("same_line") end;ui.text(label,{color=({rgba(106,224,156,245),rgba(255,113,110,245),rgba(224,205,144,245),rgba(255,231,110,255)})[i]}) end
    ui.text("Solid: seen at latest sample. Dashed: stale.",{disabled=true});local s=debug.search
    if s then
      ui.text(fmt("Sweep #%u   %.2fs ago",s.serial,s.age));hint("Serial and simulation age of the last executed search volume. Requested controls from a later model decision can still be pending. The wireframe stays at the recorded scan origin and body heading.")
      ui.text(fmt("Radii %.2f - %.2f m",s.min_radius,s.max_radius));hint("Executed inner and outer ground-distance bounds in native metres. Native geometry can shorten a requested radius.");ui.text("Fill slots: "..(s.farthest and "farthest first" or "nearest first"));hint("Admission priority requested by ordering the near/far radius controls. Occupied retained slots do not reorder or evict themselves.")
      ui.text("Height: "..(s.highest and "higher first" or "lower first").." (up to 5 m distance bias)",{disabled=true});ui.text(fmt("Near %.1f deg   Far %.1f deg",s.near_width,s.far_width));hint("These are full angular widths. Phase zero decodes to a full 360-degree arc.");ui.text(fmt("Height %+.2f to %+.2f m | Bearing %+.1f deg",s.min_height,s.max_height,s.bearing));hint("Normal-height bounds are relative to the scan actor's feet. Bearing is relative to its body heading at that scan.")
      if s.min_height>s.max_height then ui.text("Empty height interval after native bounds.",{disabled=true}) end
      ui.text("Lower bound",{color=rgba(110,211,244,245)});ui.add("same_line");ui.text("Upper bound",{color=rgba(230,162,247,245)})
      tree("scan-details","Scan details");ui.text(fmt("Origin now %.2f m from body",s.moved));hint("Native distance the body has moved from the recorded scan origin. The wireframe and census still use that executed footprint until the next sweep.")
      ui.text(fmt("Candidates %u/%u/%u  Admitted %u/%u/%u",s.found[1],s.found[2],s.found[3],s.admitted[1],s.admitted[2],s.admitted[3]));hint("Counts are allies / hostiles / neutrals from the recorded sweep. Admission can be limited by occupied slots and sight checks.")
      ui.text(fmt("Deferred candidates %u/%u/%u",s.deferred[1],s.deferred[2],s.deferred[3]));hint("Friendly/enemy/neutral capacity flags: one means that group has no free retained slot. This does not imply a hidden actor was discovered.")
      ui.text(fmt("In shape: %u friendly / %u visible enemy / %u visible neutral",s.area_count[1],s.area_count[2],s.area_count[3]));hint("Current confirmed actors inside this executed native shape, before retained-slot caps. Friendlies need no LOS; enemies and neutrals require current sight proofs. Pending sight checks can make their counts lower bounds.");finish_tree()
    else ui.text("No executed search sweep recorded for this AI.",{disabled=true}) end
    if debug.pending then ui.text("Search update pending the next sweep.",{disabled=true}) end;if debug.observation_age then ui.text(fmt("Latest observation %.2fs ago",debug.observation_age),{disabled=true}) end
    ui.text("Current focus  "..debug.focus);if debug.outside then ui.text("Focus is outside the retained slots.",{disabled=true}) end
    if debug.snapshot then ui.text(fmt("Model snapshot: tick %u, %.2fs ago",debug.snapshot.tick,debug.snapshot.age),{disabled=true});hint("The Inputs and Target tabs describe this completed model decision. Its slot occupants can differ from the current retained list below.");if debug.snapshot.different then ui.text("Snapshot focus  "..debug.snapshot.focus,{disabled=true}) end end
    ui.text(fmt("Retained slots: %u / %u",debug.occupied,debug.slots));hint("Slots keep their identity through range, sight and relationship changes. Empty entries are available for admission. Only a policy release removes a retained contact.");ui.add("same_line");ui.add("checkbox",{id="empty",label="Empty slots",value=view.show_empty});hint("Show all native slots, including empty rows. Occupied slots keep their original labels and order in both views.")
    ui.add("child_begin",{id="retained-slots",size={0,f*9},borders=true});table_view("live-contacts",{kind="live-contacts"},{{label="Slot",field="slot",fixed=f*2.5,tooltip="help"},{label="Description",field="description",wrap=true,tooltip="help"},{label="Retained actor",field="actor",weight=1.2,wrap=true,tooltip="help",color_field="relation",color_map={["1"]=rgba(106,224,156,245),["-1"]=rgba(255,113,110,245),["0"]=rgba(224,205,144,245)}},{label="Observation",field="observation",wrap=true,tooltip="help"}});ui.add("child_end");ui.add("separator");finish_collapse()
  end
  if not view.profile then ui.text("This bot uses scripted combat.",{wrap=true})
  elseif not view.trace then ui.text("Waiting for this bot's next neural decision. Resume the battle if paused.",{wrap=true})
  elseif view.autonomous then local a=view.autonomous
    ui.text(fmt("Tick %u  |  %s",a.tick,a.field and "Field  |  Frozen on CPU" or "GPU autonomous policy"),{disabled=true})
    if a.field then ui.text(a.field.plan.."  |  "..a.field.skill) end
    ui.text(fmt("Look  %+.3f yaw  %+.3f pitch rad/s",a.look[1],a.look[2]));ui.text(fmt("Move  %+.3f forward  %+.3f right",a.move[1],a.move[2]));ui.text("Focus "..a.focus);ui.text("Goal "..a.goal..(a.goal_changed and " (changed)" or ""));ui.text("Use "..a.use);hint("Saved chosen identities and commands. Native movement, weapon and interaction rules validate their outcomes.")
    ui.add("tab_bar_begin",{id="autonomous-details"});ui.add("tab_begin",{id="controls",label="Controls"});values("direct-controls",{kind="auto-controls"})
    if a.typed then collapse("independent","Canonical independent requests",true);scores("typed-requests","auto-requests");finish_collapse()
    else collapse("weapons","Weapon choices",true);scores("weapon","auto-weapons");finish_collapse();collapse("buttons","Independent buttons",true);scores("buttons","auto-buttons");finish_collapse() end;ui.add("tab_end")
    ui.add("tab_begin",{id="objects",label="Objects"});hint("Individual actor and scene rows saved for this decision. Coordinates and velocity are native measurements in the observer's frame. Empty rows cannot be selected.")
    table_view("objects",{kind="auto-objects"},{{label="Object",field="label"},{label="Forward / right / up",field="position"},{label="Focus",field="focus",format="%.3f",enabled_field="focus_eligible",null="Masked"},{label="Goal",field="goal",format="%.3f",enabled_field="goal_eligible",null="Masked"},{label="Chosen",field="chosen"}});ui.add("tab_end")
    ui.add("tab_begin",{id="self",label="Self"});ui.text(fmt("Forward capacity %.2f m/s",a.forward_capacity));ui.text(fmt("Side capacity %.2f m/s",a.side_capacity));ui.text(fmt("Velocity %.2f forward / %.2f right / %.2f up m/s",a.velocity[1],a.velocity[2],a.velocity[3]));values("auto-self",{kind="auto-self"});ui.add("tab_end")
    ui.add("tab_begin",{id="memory",label="Memory"});for _,v in ipairs(view.vectors) do
      for _,clock in ipairs(a.clocks) do if v.id=="hidden-"..(clock.stage-1) then ui.text(fmt("LSTM %u: period %.3f decisions, openness %.3f, phase %.3f",clock.stage,clock.period,clock.openness,clock.phase)) end end
      tree(v.id,v.label.." ("..v.count..")",v.help);values("values-"..v.id,{kind="vector",id=v.id});finish_tree()
    end;ui.add("tab_end")
    if a.field then
      local f=a.field
      local probes={"None","Effects","Cover","Floor","Route","View"}
      local sweeps={"Close","Forward","Regional","Wide","None"}
      local terrain={"No reply","Ready","No support","Pending","Unreachable","Busy","Out of range","Stale"}
      ui.add("tab_begin",{id="sensing",label="Sensing"})
      ui.text("Requested this decision",{disabled=true})
      ui.text("Sweep  "..sweeps[1+f.scan])
      ui.text("Probe  "..probes[1+f.query].."  "..f.target)
      ui.text("Available before this decision",{disabled=true})
      ui.text(fmt("Last sweep  %.0f m  |  %.0f confirmed  |  %.0f admitted",f.radius,f.confirmed,f.admitted),{wrap=true})
      ui.text("Last probe  "..probes[1+f.previous])
      if f.slot>0 then
        ui.text(fmt("Reply for object %d",f.slot-1))
        if f.previous==2 then ui.text(fmt("Cover  L %.2f   Center %.2f   R %.2f",f.cover[1],f.cover[2],f.cover[3]))
        elseif f.previous==1 then ui.text(fmt("Buff present %.0f   Debuff present %.0f",f.positive,f.negative)) end
      elseif f.status~=0 then ui.text("No matching visible subject") end
      if f.terrain>0 then ui.text(probes[1+f.terrain].."  |  "..terrain[1+f.reply]) end
      if f.length>0 then ui.text(fmt("Route length  %.1f m",f.length)) end
      ui.text(f.evidence and fmt("Last known contact  %.2f s ago",f.age) or "No retained sight or sound")
      ui.add("tab_end")
      ui.add("tab_begin",{id="activations",label="Activations"})
      ui.text("Dense layers use SiLU on real features. Real gates scale each complex pair together. Radial tanh preserves the direction of a nonzero pair. Learned projections and memory updates can change that direction.",{wrap=true})
      ui.add("tab_end")
    elseif a.typed then
      ui.add("tab_begin",{id="typed",label="Typed inputs"});ui.add("input",{id="filter",label="Find typed input",value=typed_filter,maximum=255});ui.text(fmt("%u encoded columns; scalars occupy independent real columns",a.typed_columns))
      table_view("typed-inputs",{kind="typed",search=typed_filter},{{label="Feature",field="label"},{label="Type",field="type"},{label="Real",field="real",format="%+.5f"},{label="Imaginary",field="imaginary",format="%+.5f"},{label="Magnitude",field="magnitude",format="%.5f"},{label="Phase rad",field="phase",format="%+.5f"}},{scroll=true,clip=true,size={0,350}});ui.add("tab_end")
      ui.add("tab_begin",{id="activations",label="Activations"});ui.text("Typed inputs reach the first learned projection directly. Each dense stage contains parallel activation groups; real LSTM gates scale both components together.",{wrap=true})
      for i,w in ipairs({768,512,512,384}) do ui.text(fmt("• Dense %u (%u): %u radial tanh, %u split SiLU, %u CReLU, %u cardioid, %u linear",i,w,w/4,w/4,w/4,w/8,w/8),{wrap=true}) end
      ui.text("Radial tanh retains its preactivation phase. SiLU and CReLU learn component-sensitive patterns; cardioid gates magnitude by phase. Linear groups preserve an unrectified feature path. Cardioid uses a smooth origin regularization.",{wrap=true});ui.add("tab_end")
    end;ui.add("tab_bar_end")
  else local c=view.classic
    ui.text(fmt("Tick %u  |  %.2fs ago  |  %s",c.tick,c.age,c.gpu and "GPU" or "CPU"),{disabled=true});hint("The last completed decision captured for this bot. Idle bots can go without a neural decision.");ui.text("Action: "..c.action);hint("This is the action selected by the policy. Native rules still resolve it.")
    ui.text(c.mounting and fmt("Mounting  %.1f s",c.mount_remaining) or c.mounted and "Mounted" or "On foot",{color=c.mounting and {.95,.81,.46,1} or c.mounted and {.65,.91,.62,1} or {.75,.79,.83,1}});hint("Mount state saved with this decision, before the selected action is resolved.")
    if c.target_mount then local m=c.target_mount;ui.text("Target: "..(m.mounted and "Mounted" or m.mounting and "Mounting" or "On foot")..(m.visible and "" or " (last seen)"));hint("Current target's last observed native mount state. Last seen indicates retained memory rather than a live observation.") end
    local r=c.request;if r.terrain then ui.text("Request "..r.label) elseif r.target~="" then ui.text("Request: "..(r.kind==1 and "Effects" or "Cover").."  "..r.target) else ui.text("Request: "..(r.available and "Skip" or "Unavailable"),{disabled=true}) end;hint("Inspection request selected by this saved model decision. Effects inspect a contact's buffs/debuffs, Cover probes that contact, and Floor/Route/View query native geometry.")
    ui.add("tab_bar_begin",{id="decision-details"});ui.add("tab_begin",{id="outputs",label="Outputs"})
    if c.perception then collapse("search-policy","Search and slot retention",false);ui.text("Requested controls from this saved decision. The debug wireframe shows the last executed sweep.",{wrap=true});table_view("search-policy",{kind="search"},{{label="Control",field="label",tooltip="help"},{label="Mean",field="real",imaginary_field="imaginary",polar_field="polar",tooltip="help"},{label="Requested",field="requested",imaginary_field="requested_imaginary",polar_field="polar",tooltip="help"}});ui.text("Retention choices bind the actor IDs saved with this decision.",{disabled=true});contacts_table("retention","retention");finish_collapse() end
    if c.complex_aim then local a=c.complex_aim;collapse("complex-aim","Complex aim",true);ui.text(fmt("%s   %+.1f yaw, %+.1f pitch deg/s",({"Hold","Coarse","Fine"})[a.choice+1],a.yaw,a.pitch));values("complex-aim-heads",{kind="complex-aim"});finish_collapse() end
    collapse("combat-actions","Combat action scores",true,"Raw preferences from the combat head. Only unmasked actions can be chosen. Learn can explore a lower-scored action.");scores("actions","actions");finish_collapse()
    if c.independent_aim and not c.complex_aim then collapse("aim-scores","Aim scores",true);scores("aim","aim");finish_collapse() end
    collapse("sensing","Sensing request scores",false,"Scores for what to inspect next. Effects require an ally or a currently visible contact.");scores("sense","sense");finish_collapse();ui.add("tab_end")
    ui.add("tab_begin",{id="target",label="Target"});if c.current_target~="" then ui.text("Current target "..c.current_target);hint("Lifetime actor ID used by this saved decision's combat and aim inputs. It can differ from the next selected target.");ui.text(fmt("Yaw error %+.1f°, pitch error %+.1f°",c.target_yaw,c.target_pitch));hint("Positive yaw turns right, and positive pitch looks up toward the current target.") end
    if c.next_target~="" then ui.text("Selected for next decision "..c.next_target);hint("Target ID carried forward by the policy. Native live eligibility and visibility are checked again before a later decision uses it.") end;if not c.focus_available then ui.text("No target choice on this decision.",{disabled=true});hint("All target outputs are masked. Retained contacts remain visible in the table for inspection; no target switch was available.") end;contacts_table("targets","focus");ui.add("tab_end")
    ui.add("tab_begin",{id="inputs",label="Inputs"});ui.text("Saved model inputs — one channel per row",{disabled=true});hint("Values belong to the completed decision. Complex components are grouped using the actual encoder layout; independent real channels stay scalar. Retained hidden contacts use their last observed data.")
    tree("perception-inputs","Search, heading, mount and water inputs");values("perception-values",{kind="perception"},true);finish_tree()
    local names={"Self and attack timing","Current engagement","Resources, aim and footing","Incoming projectile","Objectives and contacts","Cover and abilities","Faction and inspection reply"}
    for i,range in ipairs(c.ranges) do tree("scalars-"..i,names[i]);values("scalars-values-"..i,{kind="scalars",first=range[1],['end']=range[2]});finish_tree() end
    if c.terrain_sensing then collapse("map-nav","Map and navigation",false,"Actual saved terrain encoder inputs. Each complex row preserves the model's current component pairing; native point coordinates use the documented bounded encoding.");values("terrain",{kind="terrain"},true);finish_collapse() end
    tree("ground-effects","Ground effects");values("rune",{kind="rune"});if #c.ground==0 then ui.text("No visible ground effects",{disabled=true}) end;for _,g in ipairs(c.ground) do tree("ground-"..g.index,g.name.." #"..g.id.." ("..g.faction..")");values("ground-values-"..g.index,{kind="ground",index=g.index});finish_tree() end;finish_tree();values("alignment",{kind="alignment"})
    for group,label in ipairs({"Contact slots S01-S10","Contact slots S11-S20","Contact slots S21-S25"}) do if group<3 or c.neutrals then tree("contacts-"..group,label,"These are the contact rows saved with this decision. Unused slots are padded with zeros.");local present=false
      for _,contact in ipairs(c.contacts) do local g=contact.index<10 and 1 or contact.index<20 and 2 or 3;if g==group then
        if contact.present then present=true;tree("contact-"..contact.index,contact.slot..". "..contact.description.."  "..contact.role.."  "..contact.identity.."  |  "..(contact.mounted and "Mounted" or contact.mounting and "Mounting" or "On foot")..(contact.visible and "" or " (last seen)"),"Slot and actor ID at the time of observation. Unseen hostiles and neutrals carry their last observed values.");values("contact-data-"..contact.index,{kind="contact",index=contact.index});finish_tree()
        else ui.text(contact.slot.."  "..contact.description.."  Empty",{disabled=true});hint("Unused retained slot. Every input in this contact record is zero; this reserved slot can admit a newly detected actor.") end
      end end;if not present then ui.text("Empty",{disabled=true}) end;finish_tree() end end
    for i,label in ipairs({"Own buffs","Own debuffs","Inspected buffs","Inspected debuffs"}) do tree("effects-"..i,label);if #c.effects[i]==0 then ui.text("Empty",{disabled=true}) end;for _,e in ipairs(c.effects[i]) do tree("effect-"..i.."-"..e.index,e.name.." ("..e.id..")");values("effect-values-"..i.."-"..e.index,{kind="effects",group=i-1,index=e.index});finish_tree() end;finish_tree() end;ui.add("tab_end")
    ui.add("tab_begin",{id="layers",label="Layers"});if c.gpu and c.components==1 then ui.text("Intermediate values use a CPU mirror",{disabled=true});hint("The mirror uses the exact input and weight revision submitted to the GPU. Memory and decision scores come from the live inference.") end
    local function vectors(group)for _,v in ipairs(view.vectors) do if v.group==group then tree(v.id,v.label.." ("..v.count..")",v.help);values("vector-values-"..v.id,{kind="vector",id=v.id});finish_tree() end end end
    if not c.layers_available then ui.text("Intermediate values are unavailable for this saved decision.",{disabled=true}) else
    tree("input-dense","Input dense layer");ui.text("Observations, pooled contacts and effects, and dedicated contact inputs.",{wrap=true});vectors("input");values("actor-inputs",{kind="actor-inputs"});values("water-census",{kind="water-census"});finish_tree()
    for i=0,2 do tree("lstm-"..i,fmt("LSTM block %u (%u cells)",i+1,c.lstm_width/(i==0 and 1 or 2)),"Learns what to remember across decisions. Each block receives the same dense output and its own previous state.");vectors("lstm-"..i);finish_tree() end
    tree("decision-dense","Decision dense layer");vectors("decision");finish_tree();end;ui.add("tab_end");ui.add("tab_bar_end")
  end
  ui.add("window_end");return ui.finish()
end
