return function(view,event,manifest)
  local ui=gui(view,manifest);local d=view.viewport;local unit=d.font/20;local fmt=string.format;ui.plan.output={names={}}
  local function draw(kind,fields) fields.kind=kind;fields.relative="screen";fields.layer="background";ui.add("draw",fields) end
  if view.prompt then
    draw("text",{value=view.prompt,pos={d.width*.5,d.height*.80},centered=true,round_extent=true,color=rgba(246,233,194),background=rgba(12,23,19,235),background_padding={13*unit,6*unit,13*unit,6*unit},rounding=5*unit})
  end
  local fills={{.36,.76,.34},{.33,.63,.90},{.22,.78,.77},{1,0,0},{1,.48,0},{1,1,0}}
  for _,row in ipairs(view.plates) do
    local opacity=row.opacity;local size=row.size;local x=row.x
    if row.name then
      table.insert(ui.plan.output.names,row.id);local at=row.name_origin;local font=row.font;local thickness=math.max(1,font*.058)
      for _,delta in ipairs({{-thickness,0},{thickness,0},{0,-thickness},{0,thickness}}) do
        draw("text",{value=row.label,pos={at[1]+delta[1],at[2]+delta[2]},font=font,color={.025,.025,.018,.91*opacity}})
      end
      draw("text",{value=row.label,pos=at,font=font,color=row.relation>0 and {.49,.98,.35,opacity} or row.relation<0 and {1,.35,.30,opacity} or {.97,.84,.53,opacity}})
    end
    if row.bar then
      local left=x-20*size;local right=x+20*size;local top=row.bar_top
      draw("rect",{pos={left,top},p2={right,top+14*size},color={.035,.055,.04,.94*opacity},rounding=size,filled=true});local y=top+size
      for _,pool in ipairs(row.pools) do
        local bottom=y+4*size;local track=pool.empty and {.10,.12,.11} or {.15,.17,.16};local fill={0,0,0};local fraction=0
        if not pool.empty and pool.maximum>0 then
          fill=fills[pool.kind+1];track={.055+.20*fill[1],.055+.20*fill[2],.055+.20*fill[3]};fraction=math.max(0,math.min(1,pool.current/pool.maximum))
        end
        local filled=left+size+(right-left-2*size)*fraction
        if fraction>0 then draw("rect",{pos={left+size,y},p2={filled,bottom},color={fill[1],fill[2],fill[3],opacity},filled=true}) end
        if fraction<1 then draw("rect",{pos={filled,y},p2={right-size,bottom},color={track[1],track[2],track[3],opacity},filled=true}) end;y=bottom
      end
      draw("rect",{pos={left,top},p2={right,top+14*size},color={row.color[1],row.color[2],row.color[3],.75*opacity},rounding=size})
    end
  end
  for _,row in ipairs(view.texts) do
    local age=row.age;local fade=math.max(0,math.min(1,(1-age)*2.5));local kind=row.kind
    local label=kind==5 and fmt("Aegis %.0f",row.amount) or kind==4 and fmt("Ward %.0f",row.amount) or kind==3 and "Timed block" or kind==2 and "Block" or fmt(kind==1 and "+%.0f" or "%.0f",row.amount)
    local ink=(kind==2 or kind==4) and {.71,.87,1} or kind==1 and {.53,1,.46} or {1,.79,.31}
    draw("text",{value=label,pos={row.pos[1]+unit,row.pos[2]+unit},font=row.font,color={.06,.04,.035,fade}})
    draw("text",{value=label,pos=row.pos,font=row.font,color={ink[1],ink[2],ink[3],fade}})
  end
  return ui.finish()
end
