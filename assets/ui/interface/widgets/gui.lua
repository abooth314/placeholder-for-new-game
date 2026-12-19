-- Reusable rendering vocabulary. Scripts own control identities and presentation.
local function rgba(r,g,b,a) return {r/255,g/255,b/255,(a or 255)/255} end
local function actor_action(ui,actor,interactive,secondary_key)
  local fmt=string.format;local height=ui.font*1.1
  local function progress(value,label) ui.add("progress",{value=value,size={-1,height},label=label}) end
  if actor.phase==2 then progress(actor.draw,actor.draw>=.999 and "Full draw" or interactive and actor.draw>=actor.quick_draw and "Release for a quick shot" or "Drawing bow")
  elseif actor.phase==3 then progress(actor.load,actor.load>=.999 and "Loaded" or "Loading catapult")
  elseif actor.phase==4 then progress(actor.charge,interactive and not actor.minimum_charge_met and "Hold to cast" or actor.charge>=.999 and "Fully charged" or interactive and "Release to cast" or "Charging")
  elseif actor.guard_broken then ui.text("Guard broken",{color={.99,.66,.36,1}})
  elseif actor.phase==1 then ui.text(actor.blade_recovering and "Recovering" or actor.thrust and "Thrust" or actor.overhead and "Overhead strike" or "Sword swing")
  elseif actor.aegis_active then ui.text(fmt("Aegis  %.0f / %.0f",actor.aegis_health,actor.aegis_max),{color={.95,.83,.48,1}})
  elseif actor.aegis_missing_mana then ui.text(fmt("Aegis needs %.0f mana",actor.aegis_mana),{color={.98,.80,.35,1}})
  elseif actor.guard_raised then ui.text("Shield raised")
  elseif actor.ward_active then ui.text(fmt("Ward  %.1f  /  %.1f s",actor.ward_health,actor.ward_remaining),{color={.65,.84,1,1}})
  elseif interactive then
    if actor.primary_cooldown>0 then ui.text(fmt("Ability ready in %.1f s",actor.primary_cooldown))
    elseif actor.missing_mana then ui.text(fmt("Need %.0f mana to cast",actor.mana_cost),{color={.98,.80,.35,1}})
    elseif actor.ward_aim>0 then ui.text((actor.ward_aim==1 and "Ward self" or "Ward ally").." ("..secondary_key..")",{color={.65,.84,1,1}}) end
  else ui.text(actor.phase==5 and "Recovering" or "Weapon idle",{disabled=true}) end
end
local function gui(view,manifest)
  local plan={batches={{}},requests={}}
  local api={plan=plan,font=view.viewport.font}
  function api.add(op,fields)
    fields=fields or {};fields.op=op
    local batch=plan.batches[#plan.batches]
    if #batch>=128 then batch={};table.insert(plan.batches,batch) end
    table.insert(batch,fields)
  end
  function api.text(value,fields) fields=fields or {};fields.value=tostring(value or "");api.add("text",fields) end
  function api.request(kind,fields)
    fields=fields or {};fields.type=kind;fields.epoch=view.epoch;fields.revision=view.revision
    table.insert(plan.requests,fields)
  end
  function api.finish()
    if manifest and manifest.widget_theme then api.add("style_end") end
    return plan
  end
  if manifest and manifest.widget_theme then api.add("style_begin",manifest.widget_theme) end
  return api
end
local function menu_begin(ui,view,id,heading,rows,caption)
  local d=view.viewport;local f=d.font;local margin=math.min(f*.8,math.min(d.width,d.height)*.04)
  ui.add("draw",{kind="rect",layer="background",relative="screen",pos={0,0},p2={d.width,d.height},color=rgba(6,14,9,165),filled=true})
  ui.add("style_begin",{vars={frame_border_size=1}})
  ui.add("window_begin",{id=id,label="",pos={d.width*.5,d.height*.5},pivot={.5,.5},size={math.max(1,math.min(f*36,d.width-margin*2)),math.max(1,math.min(f*(6.5+2.35*rows),d.height-margin*2))},flags={"no_title_bar","no_resize","no_collapse","no_move","no_saved_settings"}})
  ui.text("ASTERHALLOW GAMES",{align="center",color={.80,.70,.43,1}});ui.text(heading,{align="center",font_scale=1.35})
  if caption then ui.text(caption,{align="center"}) end;ui.add("spacing");ui.add("separator");ui.add("child_begin",{id="menu-content",size={0,0},nav_flattened=true});ui.add("spacing")
end
local function menu_end(ui) ui.add("child_end");ui.add("window_end");ui.add("style_end") end
local function menu_button(ui,id,label,focus)
  if focus then ui.add("focus_item") end;ui.add("button",{id=id,label=label,size={ui.font*21,ui.font*1.9},align="center",fit_width=true,feedback="confirm"})
end
