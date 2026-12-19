#include "immediate_table.hpp"
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <utility>
#include <stdexcept>
namespace curved::interface_ui {
void validate_immediate_table(const Json &node) {
    if(!node.at("source").is_string() || node.at("source").get_ref<const std::string &>().size()>128 ||
        !node.at("columns").is_array() || node.at("columns").empty() || node.at("columns").size()>12)throw std::runtime_error("Invalid virtual table descriptor");
    for(const auto *key:{"scroll","row_bg","borders","resizable","headers","clip"})if(node.contains(key) && !node.at(key).is_boolean())throw std::runtime_error("Invalid virtual table flag");
    if(node.contains("empty") && !node.at("empty").is_string())throw std::runtime_error("Invalid table empty-state text");
    for(const auto &column:node.at("columns")) {
        if(!column.is_object() || !column.at("label").is_string() || column.at("label").get_ref<const std::string &>().size()>120 || !column.at("field").is_string() ||
            column.at("field").get_ref<const std::string &>().size()>80)throw std::runtime_error("Invalid virtual table column");
        for(const auto *key:{"tooltip","enabled_field","null","imaginary_field","polar_field","color_field"})if(column.contains(key) && !column.at(key).is_string())throw std::runtime_error("Invalid virtual table field");
        if(column.contains("wrap") && !column.at("wrap").is_boolean())throw std::runtime_error("Invalid table wrapping");
        if(column.contains("fixed") && (!column.at("fixed").is_number() || column.at("fixed")<0 || column.at("fixed")>100000))throw std::runtime_error("Invalid fixed table width");
        for(const auto *key:{"labels","color_map"})if(column.contains(key) && (!column.at(key).is_object() || column.at(key).size()>32))throw std::runtime_error("Invalid table display map");
        if(column.contains("labels"))for(const auto &value:column.at("labels"))if(!value.is_string() || value.get_ref<const std::string &>().size()>256)throw std::runtime_error("Invalid table display label");
        if(column.contains("color_map"))for(const auto &value:column.at("color_map")) {
            if(!value.is_array() || value.size()!=4)throw std::runtime_error("Invalid table display color");
            for(const auto &component:value)if(!component.is_number() || component<0 || component>1)throw std::runtime_error("Invalid table color component");
        }
        if(column.contains("weight") && (!column.at("weight").is_number() || column.at("weight")<=0 || column.at("weight")>1000))throw std::runtime_error("Invalid virtual table column weight");
        if(column.contains("format") && (!column.at("format").is_string() || !valid_widget_number_format(column.at("format").get_ref<const std::string &>())))throw std::runtime_error("Invalid virtual table number format");
    }
}
void draw_immediate_table(const Json &node,const ImmediateServices &services) {
    const auto source=services.tables.find(node.at("source").get<std::string>());
    if(source==services.tables.end() || !source->second.count || !source->second.rows)throw std::runtime_error("A widget data source is unavailable");
    const auto query=node.value("query",Json::object());validate_json(query,32768);
    const auto count=source->second.count(query);if(count>65536)throw std::runtime_error("Virtual table row inventory exceeds its budget");
    if(!count) {if(node.contains("empty"))ImGui::TextDisabled("%s",node.at("empty").get_ref<const std::string &>().c_str());return;}
    ImVec2 size{};if(node.contains("size"))size={node.at("size")[0].get<float>(),node.at("size")[1].get<float>()};
    ImGuiTableFlags flags=ImGuiTableFlags_SizingStretchProp;
    if(node.value("scroll",true))flags|=ImGuiTableFlags_ScrollY;
    if(node.value("row_bg",true))flags|=ImGuiTableFlags_RowBg;
    if(node.value("borders",false))flags|=ImGuiTableFlags_Borders;
    if(node.value("resizable",false))flags|=ImGuiTableFlags_Resizable;
    if(!ImGui::BeginTable(node.at("id").get_ref<const std::string &>().c_str(),static_cast<int>(node.at("columns").size()),flags,size))return;
    try {
        for(const auto &column:node.at("columns"))ImGui::TableSetupColumn(column.at("label").get_ref<const std::string &>().c_str(),column.contains("fixed")?ImGuiTableColumnFlags_WidthFixed:ImGuiTableColumnFlags_WidthStretch,column.value("fixed",column.value("weight",1.f)));
        if(node.value("headers",true))ImGui::TableHeadersRow();ImGuiListClipper clipper;
        const bool clipped=node.value("clip",true);if(clipped)clipper.Begin(static_cast<int>(count));bool complete=false;
        while(clipped?clipper.Step():!std::exchange(complete,true))for(int first=clipped?clipper.DisplayStart:0,limit=clipped?clipper.DisplayEnd:static_cast<int>(count);first<limit;) {
            const auto length=std::min(128,limit-first);
            const auto rows=source->second.rows(static_cast<std::size_t>(first),static_cast<std::size_t>(length),query);
            validate_json(rows,131072);
            if(!rows.is_array() || rows.size()!=static_cast<std::size_t>(length))throw std::runtime_error("A widget data source returned an invalid row range");
            for(const auto &row:rows) {
                if(!row.is_object())throw std::runtime_error("Invalid virtual table row");ImGui::TableNextRow();
                for(const auto &column:node.at("columns")) {
                    ImGui::TableNextColumn();const auto field=column.at("field").get<std::string>();
                    const auto value=row.value(field,Json());std::string text;
                    const auto enabled=column.value("enabled_field",std::string{});
                    const bool disabled=!enabled.empty() && !row.value(enabled,false);
                    const auto imaginary=column.value("imaginary_field",std::string{}),polar=column.value("polar_field",std::string{});
                    const bool paired=!imaginary.empty() && row.contains(imaginary) && row.at(imaginary).is_number() && value.is_number();
                    const bool angular=paired && !polar.empty() && row.value(polar,false);
                    double degrees=0;std::string radius,phase;
                    if(disabled || value.is_null())text=column.value("null",std::string("--"));
                    else if(paired) {
                        const double real=value.get<double>(),imag=row.at(imaginary).get<double>();char buffer[192]{};
                        if(angular) {
                            const double magnitude=std::hypot(real,imag);degrees=magnitude>1e-12?std::atan2(imag,real)*180./std::numbers::pi:0.;if(std::abs(degrees)<.05)degrees=0;
                            std::snprintf(buffer,sizeof(buffer),"%.5g",magnitude);radius=buffer;std::snprintf(buffer,sizeof(buffer),"%+.1f°",degrees);phase=buffer;text=radius+"    "+phase;
                        } else {std::snprintf(buffer,sizeof(buffer),"%.5g %c %.5gi",real==0?0:real,imag<0?'-':'+',std::abs(imag));text=buffer;}
                    }
                    else if(value.is_string())text=value.get<std::string>();
                    else if(value.is_number() && column.contains("format")) {
                        char buffer[192]{};std::snprintf(buffer,sizeof(buffer),column.at("format").get_ref<const std::string &>().c_str(),value.get<double>());text=buffer;
                    } else text=value.dump();
                    const auto key=value.is_string()?value.get<std::string>():value.dump();
                    if(column.contains("labels"))text=column.at("labels").value(key,text);
                    const auto color_field=column.value("color_field",std::string{});const auto color_value=color_field.empty()?value:row.value(color_field,Json());const auto color_key=color_value.is_string()?color_value.get<std::string>():color_value.dump();
                    bool tinted=column.contains("color_map") && column.at("color_map").contains(color_key);
                    if(tinted){const auto &c=column.at("color_map").at(color_key);ImGui::PushStyleColor(ImGuiCol_Text,ImVec4(c[0],c[1],c[2],c[3]));}
                    const auto at=ImGui::GetCursorScreenPos();
                    if(disabled)ImGui::TextDisabled("%s",text.c_str());else if(column.value("wrap",false))ImGui::TextWrapped("%s",text.c_str());else ImGui::TextUnformatted(text.c_str());
                    if(angular && !disabled){const auto h=ImGui::GetFontSize(),x=at.x+ImGui::CalcTextSize(radius.c_str()).x+.12f*h,y=at.y+.78f*h;auto *draw=ImGui::GetWindowDrawList();const auto ink=ImGui::GetColorU32(ImGuiCol_Text);draw->AddLine({x,y},{x+.48f*h,y},ink);draw->AddLine({x,y},{x+.42f*h,y-.52f*h},ink);}
                    if(tinted)ImGui::PopStyleColor();
                    const auto tooltip=column.value("tooltip",std::string{});
                    if(!tooltip.empty() && row.contains(tooltip) && row.at(tooltip).is_string() && ImGui::IsItemHovered()) {
                        ImGui::BeginTooltip();ImGui::PushTextWrapPos(ImGui::GetFontSize()*30);
                        ImGui::TextUnformatted(row.at(tooltip).get_ref<const std::string &>().c_str());ImGui::PopTextWrapPos();ImGui::EndTooltip();
                    }
                }
            }
            first+=length;
        }
    } catch(...){ImGui::EndTable();throw;}
    ImGui::EndTable();
}
}
