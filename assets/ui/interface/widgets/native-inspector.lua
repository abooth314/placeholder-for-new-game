local fmt=string.format
local draft=nil
return function(view,event,manifest)
  local ui=gui(view,manifest);if draft==nil then draft=view.reference end
  if event.type=="change" and event.action=="reference" then draft=event.value
  elseif event.type=="submit" and event.action=="reference" then draft=event.value;ui.request("inspect.reference",{value=draft})
  elseif event.type=="change" and event.action=="paths" then ui.request("inspect.paths",{value=event.value})
  elseif event.type=="close" then ui.request("inspect.close")
  elseif event.type=="activate" then
    local actions={route="inspect.route",possess="inspect.possess",console="inspect.console",select="inspect.select"}
    if actions[event.action] then ui.request(actions[event.action],{value=event.value}) end
  end
  local function text(value) ui.text(value,{wrap=true}) end
  local function button(id,label) ui.add("button",{id=id,label=label,action=id,size={-1,0}}) end
  local d=view.viewport;local font=d.font;local margin=font*.7;local width=math.min(font*25,d.width-margin*2)
  ui.add("window_begin",{id="native-inspector",label="Native inspector",closable=true,pos={d.width-width-margin,view.top},size={width,math.max(font*3,d.height-view.top-margin)},flags={"no_saved_settings","no_resize","no_move"}})
  text("Click a character, castle or tree to inspect its native identity.");ui.text("RefId");ui.add("item_width",{value=-1});ui.add("input",{id="reference",action="reference",value=draft,maximum=63})
  local object=view.object
  if object then
    ui.add("separator_text",{value="Selected object"});text(object.name);text("BaseId "..object.base);ui.text("RefId "..object.ref)
    ui.text(fmt("Generation %d / epoch %d",object.generation,object.epoch))
    text(fmt("Kind: %s  |  Faction %d",object.kind==0 and "character" or object.kind==1 and "castle" or "scenery",object.faction))
    local p=object.position;text(fmt("P (%.4f, %.4f, %.4f, %.4f)",p[1],p[2],p[3],p[4]))
    text(fmt("Radius %.2f m  |  Height %.2f m",object.radius,object.height));ui.text(fmt("Camera geodesic %.2f m",object.distance))
    if object.max_health>0 then ui.text(fmt("Health %.0f / %.0f",object.health,object.max_health)) end
    if object.actor then
      local actor=object.actor;text(fmt("Controller: %s  |  Squad %d",actor.human and "player" or "native AI",actor.squad))
      if actor.valid_faction then button("route","Measure surface route to home") end
      if view.nav_length>=0 then ui.text(fmt("Sampled surface route %.2f m",view.nav_length)) end
      for _,value in ipairs(actor.values) do text(value.writable and fmt("%s: %.3f (base %.3f)",value.name,value.effective,value.base) or fmt("%s: %.3f",value.name,value.effective)) end
      for _,value in ipairs(actor.modifiers) do text(fmt("%s: %s +%.2f x%.2f until %d",value.source,value.name,value.additive,value.multiplier,value.expires)) end
      button("possess",(view.possessed and "Release" or "Possess").." ("..view.bindings.possess..")")
    end
  else text("No live object selected.") end
  ui.add("collapsing_begin",{id="diagnostics",label="World diagnostics"})
  local s=view.diagnostics;text(fmt("%s  |  K %.6f m^-2",s.geometry,s.curvature));text(fmt("20 m circle perimeter %.2f m",s.perimeter))
  text(fmt("Camera height %.2f m  |  %s",s.camera_height,s.free and "free flight" or "ground/orbit"));ui.text(fmt("Navigation %d nodes",s.nodes))
  text(fmt("Population %d / %d  |  Projectiles %d",s.population,s.population_limit,s.projectiles));ui.text(fmt("Tick %.3f ms  |  Frame %.2f ms",s.tick_ms,s.frame_ms))
  ui.text(fmt("Draws %d  |  Triangles %d",s.draw_calls,s.triangles));text(fmt("Meshes %d  |  Buffers %d  |  Textures %d",s.meshes,s.buffers,s.textures))
  text(fmt("Lua calls %d / errors %d",s.lua_calls,s.lua_errors));text("GPU: "..s.gpu);ui.add("checkbox",{id="paths",label="Show company routes",action="paths",value=view.show_paths});ui.add("collapsing_end")
  ui.add("collapsing_begin",{id="scenery",label=view.scenery and "Castles and scenery" or "Scenery"})
  for batch,values in ipairs(view.objects) do for index,value in ipairs(values) do ui.add("selectable",{id="object-"..batch.."-"..index,label=value.name,selected=value.selected,action="select",value=value.id}) end end
  ui.add("collapsing_end");ui.add("separator_text",{value="Native console"});button("console","Open console ("..view.bindings.console..")")
  for _,error in ipairs(view.errors) do text(error) end;for _,pack in ipairs(view.packs) do text("Enabled pack: "..pack) end
  ui.add("window_end");return ui.finish()
end
