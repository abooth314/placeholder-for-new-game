return function(view,event,manifest)
  local ui=gui(view,manifest);local d=view.viewport;local u=view.unit;local fmt=string.format;local cx=d.width*.5;local cy=d.height*.5
  local ivory=rgba(248,235,195,218);local gold=rgba(255,210,114);local sky=rgba(158,202,255,245);local hostile=rgba(255,105,85)
  local function draw(value,offset,color,box)
    local x=cx;local y=cy+offset*u
    if not box then ui.add("draw",{kind="text",layer="background",relative="screen",pos={x+u,y+u},value=value,color=rgba(15,12,9,235),centered=true,round_extent=true}) end
    ui.add("draw",{kind="text",layer="background",relative="screen",pos={x,y},value=value,color=color,centered=true,round_extent=true,background=box and rgba(16,19,23,230) or nil,background_padding=box and {7*u,2*u,7*u,2*u} or nil,rounding=4*u})
  end
  if view.judgment then local j=view.judgment;draw(j.remaining>0 and fmt("Judgment  %.1f s",j.remaining) or j.need_mana and fmt("Judgment needs %.0f mana",j.mana) or j.key~="" and "Judgment ["..j.key.."]" or "Judgment",23,j.aimed and gold or ivory) end
  if view.slow then draw(fmt("Slowed  %.1f s",view.slow),45,gold) end
  if view.siege then local s=view.siege;draw(s.too_close and fmt("Too close  %.1f m / %.0f m minimum",s.range,s.minimum) or s.contact and fmt("%.1f m%s",s.range,s.progress<.999 and "" or s.held and "  Release to fire" or "  Tap to fire") or "No impact along arc",18,s.color) end
  if view.aegis then local a=view.aegis;draw(fmt("Aegis  %.0f / %.0f   %d / 2 covered",a.health,a.maximum,a.covered),27,gold) end
  if view.sneak then local s=view.sneak;draw(s.exposure==0 and "Hidden" or s.exposure==1 and "Enemy searching" or s.exposure==2 and "Near detection" or s.spotters>1 and fmt("Spotted by %u",s.spotters) or "Spotted",33,s.exposure==0 and sky or s.exposure<3 and gold or hostile,true)
  elseif view.vanish_ready then draw("Sneak to vanish",31,sky) elseif view.sneak_combat_blocked then draw("Sneak requires leaving combat",31,gold) elseif view.sneak_cooldown then draw(fmt("Sneak ready in %.1f s",math.max(.1,view.sneak_cooldown)),31,gold) end
  return ui.finish()
end
