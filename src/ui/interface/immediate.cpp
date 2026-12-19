#include "immediate.hpp"
#include "immediate_table.hpp"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cfloat>
#include <cstring>
#include <set>
#include <stdexcept>
#include <vector>

namespace curved::interface_ui {
namespace {
using Nodes=std::vector<const Json *>;
Nodes nodes(const Json &plan) {
    Nodes result;
    const auto append=[&](const Json &batch) {
        if(!batch.is_array() || batch.size()>256)throw std::runtime_error("Invalid widget batch");
        for(const auto &node:batch)result.push_back(&node);
    };
    if(plan.contains("ops"))append(plan.at("ops"));
    if(plan.contains("batches")) {
        if(!plan.at("batches").is_array() || plan.at("batches").size()>16)throw std::runtime_error("Invalid widget batches");
        for(const auto &batch:plan.at("batches"))append(batch);
    }
    if(result.size()>2048)throw std::runtime_error("Widget frame exceeds its operation budget");
    return result;
}
ImVec2 pair(const Json &node,const char *key,ImVec2 fallback={}) {
    if(!node.contains(key))return fallback;
    const auto &value=node.at(key);
    if(!value.is_array() || value.size()!=2)throw std::runtime_error("Widget vector requires two components");
    for(const auto &component:value)if(!component.is_number() || std::abs(component.get<double>())>1e7)throw std::runtime_error("Widget vector is outside bounds");
    return {value[0].get<float>(),value[1].get<float>()};
}
ImVec4 color(const Json &value) {
    if(!value.is_array() || value.size()!=4)throw std::runtime_error("Widget color requires four components");
    for(const auto &component:value)if(!component.is_number() || component<0 || component>1)throw std::runtime_error("Widget color is outside bounds");
    return {value[0].get<float>(),value[1].get<float>(),value[2].get<float>(),value[3].get<float>()};
}
const std::map<std::string,int,std::less<>> window_flags{
    {"no_saved_settings",ImGuiWindowFlags_NoSavedSettings},{"no_move",ImGuiWindowFlags_NoMove},
    {"no_resize",ImGuiWindowFlags_NoResize},{"no_collapse",ImGuiWindowFlags_NoCollapse},
    {"no_title_bar",ImGuiWindowFlags_NoTitleBar},{"no_decoration",ImGuiWindowFlags_NoDecoration},
    {"no_scrollbar",ImGuiWindowFlags_NoScrollbar},{"no_scroll_with_mouse",ImGuiWindowFlags_NoScrollWithMouse},
    {"no_inputs",ImGuiWindowFlags_NoInputs},{"no_focus_on_appearing",ImGuiWindowFlags_NoFocusOnAppearing},
    {"always_auto_resize",ImGuiWindowFlags_AlwaysAutoResize},{"horizontal_scrollbar",ImGuiWindowFlags_HorizontalScrollbar},
    {"no_nav",ImGuiWindowFlags_NoNav},{"menu_bar",ImGuiWindowFlags_MenuBar},
    {"no_background",ImGuiWindowFlags_NoBackground},{"no_bring_to_front_on_focus",ImGuiWindowFlags_NoBringToFrontOnFocus}
};
const std::map<std::string,int,std::less<>> table_flags{
    {"row_bg",ImGuiTableFlags_RowBg},{"borders",ImGuiTableFlags_Borders},{"borders_inner",ImGuiTableFlags_BordersInner},
    {"sizing_stretch_same",ImGuiTableFlags_SizingStretchSame},{"sizing_stretch_prop",ImGuiTableFlags_SizingStretchProp},
    {"sizing_fixed_fit",ImGuiTableFlags_SizingFixedFit},{"resizable",ImGuiTableFlags_Resizable},
    {"scroll_y",ImGuiTableFlags_ScrollY},{"scroll_x",ImGuiTableFlags_ScrollX},{"no_saved_settings",ImGuiTableFlags_NoSavedSettings}
};
const std::map<std::string,int,std::less<>> colors{
    {"text",ImGuiCol_Text},{"text_disabled",ImGuiCol_TextDisabled},{"window_bg",ImGuiCol_WindowBg},
    {"child_bg",ImGuiCol_ChildBg},{"popup_bg",ImGuiCol_PopupBg},{"border",ImGuiCol_Border},
    {"button",ImGuiCol_Button},{"button_hovered",ImGuiCol_ButtonHovered},{"button_active",ImGuiCol_ButtonActive},
    {"frame_bg",ImGuiCol_FrameBg},{"frame_bg_hovered",ImGuiCol_FrameBgHovered},{"frame_bg_active",ImGuiCol_FrameBgActive},
    {"header",ImGuiCol_Header},{"header_hovered",ImGuiCol_HeaderHovered},{"header_active",ImGuiCol_HeaderActive},
    {"check_mark",ImGuiCol_CheckMark},{"plot_lines",ImGuiCol_PlotLines},{"plot_histogram",ImGuiCol_PlotHistogram},
    {"separator",ImGuiCol_Separator},{"nav_cursor",ImGuiCol_NavCursor},
    {"scrollbar_bg",ImGuiCol_ScrollbarBg},{"scrollbar_grab",ImGuiCol_ScrollbarGrab},{"scrollbar_grab_hovered",ImGuiCol_ScrollbarGrabHovered},
    {"scrollbar_grab_active",ImGuiCol_ScrollbarGrabActive},{"slider_grab",ImGuiCol_SliderGrab},
    {"title_bg",ImGuiCol_TitleBg},{"title_bg_active",ImGuiCol_TitleBgActive},{"title_bg_collapsed",ImGuiCol_TitleBgCollapsed},
    {"tab",ImGuiCol_Tab},{"tab_hovered",ImGuiCol_TabHovered},{"tab_selected",ImGuiCol_TabSelected},
    {"tab_selected_overline",ImGuiCol_TabSelectedOverline},{"tab_dimmed",ImGuiCol_TabDimmed},{"tab_dimmed_selected",ImGuiCol_TabDimmedSelected},
    {"tab_dimmed_selected_overline",ImGuiCol_TabDimmedSelectedOverline},{"table_header_bg",ImGuiCol_TableHeaderBg},
    {"table_border_strong",ImGuiCol_TableBorderStrong},{"table_border_light",ImGuiCol_TableBorderLight},
    {"table_row_bg",ImGuiCol_TableRowBg},{"table_row_bg_alt",ImGuiCol_TableRowBgAlt},
    {"separator_hovered",ImGuiCol_SeparatorHovered},{"separator_active",ImGuiCol_SeparatorActive}
    ,{"text_selected_bg",ImGuiCol_TextSelectedBg},{"slider_grab_active",ImGuiCol_SliderGrabActive},
    {"resize_grip",ImGuiCol_ResizeGrip},{"resize_grip_hovered",ImGuiCol_ResizeGripHovered},{"resize_grip_active",ImGuiCol_ResizeGripActive}
};
const std::map<std::string,int,std::less<>> scalar_vars{
    {"window_rounding",ImGuiStyleVar_WindowRounding},{"window_border_size",ImGuiStyleVar_WindowBorderSize},
    {"frame_rounding",ImGuiStyleVar_FrameRounding},{"frame_border_size",ImGuiStyleVar_FrameBorderSize},
    {"alpha",ImGuiStyleVar_Alpha},{"disabled_alpha",ImGuiStyleVar_DisabledAlpha},{"indent_spacing",ImGuiStyleVar_IndentSpacing}
};
const std::map<std::string,int,std::less<>> pair_vars{
    {"window_padding",ImGuiStyleVar_WindowPadding},{"frame_padding",ImGuiStyleVar_FramePadding},
    {"item_spacing",ImGuiStyleVar_ItemSpacing},{"item_inner_spacing",ImGuiStyleVar_ItemInnerSpacing},
    {"cell_padding",ImGuiStyleVar_CellPadding},{"button_text_align",ImGuiStyleVar_ButtonTextAlign}
};
int flags(const Json &node,const char *key,const std::map<std::string,int,std::less<>> &names) {
    int result=0;
    if(!node.contains(key))return result;
    if(!node.at(key).is_array())throw std::runtime_error("Widget flags must be an array");
    for(const auto &name:node.at(key)) {
        const auto found=names.find(name.get<std::string>());
        if(found==names.end())throw std::runtime_error("Unknown widget flag");
        result|=found->second;
    }
    return result;
}
std::string label(const Json &node) {
    return node.value("label",std::string{})+"###"+node.at("id").get<std::string>();
}
struct Scope { std::string kind;bool visible=false,begun=false;int colors=0,vars=0; };
void close_scope(const Scope &entry) {
    if(!entry.begun)return;
    if(entry.kind=="window")ImGui::End();else if(entry.kind=="child")ImGui::EndChild();
    else if(entry.kind=="group")ImGui::EndGroup();else if(entry.kind=="disabled")ImGui::EndDisabled();
    else if(entry.kind=="style"){ImGui::PopStyleColor(entry.colors);ImGui::PopStyleVar(entry.vars);}
    else if(entry.kind=="tree")ImGui::TreePop();else if(entry.kind=="table")ImGui::EndTable();
    else if(entry.kind=="tooltip")ImGui::EndTooltip();else if(entry.kind=="popup")ImGui::EndPopup();
    else if(entry.kind=="tab_bar")ImGui::EndTabBar();else if(entry.kind=="tab")ImGui::EndTabItem();else if(entry.kind=="combo")ImGui::EndCombo();
}
int edit_callback(ImGuiInputTextCallbackData *data) {
    const auto &callback=*static_cast<const std::function<int(ImGuiInputTextCallbackData *)> *>(data->UserData);
    try{return callback(data);}catch(...){return 0;}
}
bool number_format(std::string_view value,bool integer) {
    if(value.size()>64)return false;
    unsigned conversions=0;
    for(std::size_t i=0;i<value.size();++i)if(value[i]=='%') {
        if(i+1<value.size() && value[i+1]=='%'){++i;continue;}
        if(++conversions>1)return false;
        ++i;while(i<value.size() && (value[i]=='+' || value[i]=='-' || value[i]==' ' || value[i]=='0' || value[i]=='#'))++i;
        unsigned width=0;while(i<value.size() && value[i]>='0' && value[i]<='9'){width=width*10+value[i++]-'0';if(width>32)return false;}
        if(i<value.size() && value[i]=='.') {
            ++i;unsigned precision=0;while(i<value.size() && value[i]>='0' && value[i]<='9'){precision=precision*10+value[i++]-'0';if(precision>9)return false;}
        }
        if(i>=value.size() || (integer ? value[i]!='d' && value[i]!='i' : value[i]!='f' && value[i]!='g' && value[i]!='e'))return false;
    }
    return true;
}
}
bool valid_widget_number_format(std::string_view value,bool integer){return number_format(value,integer);}
void validate_immediate_services(const Json &plan,const Json &available) {
    const auto require=[&](std::string_view kind,const std::string &name) {
        const auto list=available.value(std::string(kind),Json::array());
        if(!list.is_array() || std::find(list.begin(),list.end(),name)==list.end())throw std::runtime_error("Widget references an unavailable native service: "+name);
    };
    for(const auto *node:nodes(plan)) {
        const auto op=node->at("op").get<std::string>();
        if(op=="data_table")require("tables",node->at("source").get<std::string>());
        else if(op=="canvas")require("canvases",node->at("service").get<std::string>());
        else if(op=="input" && node->contains("editor"))require("editors",node->at("editor").get<std::string>());
    }
}
void validate_immediate_plan(const Json &plan) {
    validate_json(plan,262144);
    if(!plan.is_object() || !plan.contains("requests") || !plan.at("requests").is_array() || plan.at("requests").size()>1)
        throw std::runtime_error("Invalid widget request inventory");
    static const std::set<std::string,std::less<>> leaf{
        "text","button","small_button","selectable","checkbox","radio","select","input","slider","drag","number_input",
        "separator","separator_text","spacing","same_line","dummy","item_width","focus_item","scroll_here","cursor","canvas",
        "table_row","table_column","table_headers","table_setup","table_background","popup_open","progress","plot","draw","hit_target","hotspots","data_table","measure","value_bar","anchor"
    };
    struct CheckedScope{std::string kind;int columns=0,setup=0;bool layout=false;};
    std::vector<CheckedScope> stack;
    std::set<std::string,std::less<>> anchors;
    for(const auto *pointer:nodes(plan)) {
        const auto &node=*pointer;
        if(!node.is_object())throw std::runtime_error("Widget operation must be an object");
        const auto op=node.at("op").get<std::string>();
        if(op.ends_with("_begin")) {
            const auto kind=op.substr(0,op.size()-6);
            if(kind!="window" && kind!="child" && kind!="group" && kind!="disabled" && kind!="style" &&
                kind!="collapsing" && kind!="tree" && kind!="table" && kind!="tooltip" && kind!="popup" && kind!="tab_bar" && kind!="tab" && kind!="combo")
                throw std::runtime_error("Unsupported widget scope");
            stack.push_back({kind,kind=="table"?node.value("columns",0):0});
            if(stack.size()>24)throw std::runtime_error("Widget scopes exceed their depth budget");
        } else if(op.ends_with("_end")) {
            const auto kind=op.substr(0,op.size()-4);
            if(stack.empty() || stack.back().kind!=kind)throw std::runtime_error("Widget scopes must be balanced");
            stack.pop_back();
        } else if(!leaf.contains(op))throw std::runtime_error("Unsupported widget operation");
        if(op=="tab_begin") {
            bool bar=false;
            for(auto i=stack.rbegin();i!=stack.rend();++i){if(i->kind=="tab_bar"){bar=true;break;}if(i->kind=="window" || i->kind=="child")break;}
            if(!bar)throw std::runtime_error("A tab requires an active tab bar");
        }
        for(const auto &[key,value]:node.items())if(value.is_string() && value.get_ref<const std::string &>().size()>16384)
            throw std::runtime_error("Widget string exceeds its byte budget");
        const auto string_field=[&](const char *key,bool required=false) {
            if((required || node.contains(key)) && (!node.contains(key) || !node.at(key).is_string()))throw std::runtime_error("Invalid widget string field");
        };
        const auto number_field=[&](const char *key,bool required=false) {
            if((required || node.contains(key)) && (!node.contains(key) || !node.at(key).is_number() || std::abs(node.at(key).get<double>())>1e30))throw std::runtime_error("Invalid widget numeric field");
        };
        for(const auto *key:{"id","action","field","label","hint","editor","format","overlay","service","relative","kind","preview","align","layer","target","feedback","if_fits_label","fit_tail","anchor","shape"})string_field(key);
        for(const auto *key:{"focus","closable","close_popups","first_size","first_pos","remaining_height","borders","default_open","modal","wrap","disabled","selected","read_only","multiline","integer","fixed","screen","filled","closed","shadow","centered","span_columns","close_popup","fit_width","single_line","align_frame","drag","clickable","text_only","no_input","center_snap","fit_vertical","round_extent","nav_flattened"})
            if(node.contains(key) && !node.at(key).is_boolean())throw std::runtime_error("Invalid widget boolean field");
        for(const auto *key:{"alpha","wrap_at","width","height","min_height","offset","spacing","speed","popup_width","inner_width"})number_field(key);
        if(node.contains("font_scale")){number_field("font_scale");if(node.at("font_scale")<.1 || node.at("font_scale")>4)throw std::runtime_error("Text scale is outside bounds");}
        if(node.contains("layer") && node.at("layer")!="window" && node.at("layer")!="background" && node.at("layer")!="foreground")throw std::runtime_error("Unknown drawing layer");
        static const std::set<std::string,std::less<>> identified{"window_begin","child_begin","collapsing_begin","tree_begin","table_begin","popup_begin","popup_open","tab_bar_begin","tab_begin","combo_begin","button","small_button","selectable","checkbox","radio","select","input","slider","drag","number_input","plot","hit_target","data_table","measure","anchor"};
        if(identified.contains(op)) {
            string_field("id",true);
            const auto &id=node.at("id").get_ref<const std::string &>();
            if(id.empty() || id.size()>128 || id.find('\0')!=std::string::npos)throw std::runtime_error("Invalid widget identity");
        }
        if(op=="text" || op=="separator_text")string_field("value",true);
        if(node.contains("fit_labels")) {
            if(!node.at("fit_labels").is_array() || node.at("fit_labels").empty() || node.at("fit_labels").size()>8)throw std::runtime_error("Invalid fitted labels");
            for(const auto &value:node.at("fit_labels"))if(!value.is_string() || value.get_ref<const std::string &>().size()>256)throw std::runtime_error("Invalid fitted label");
        }
        if(op=="measure")string_field("id",true);
        if(op=="measure" && node.contains("kind") && node.at("kind")!="window" && node.at("kind")!="item")throw std::runtime_error("Invalid widget measurement");
        if(op=="anchor") {
            anchors.insert(node.at("id").get<std::string>());if(anchors.size()>64)throw std::runtime_error("Widget anchors exceed their budget");
        }
        if((op=="cursor" || op=="draw" || op=="hit_target" || op=="hotspots") && node.contains("anchor") && !anchors.contains(node.at("anchor").get<std::string>()))throw std::runtime_error("A widget references an unavailable anchor");
        if(op=="value_bar") {
            string_field("label",true);string_field("value",true);string_field("label_reserve");string_field("value_reserve");
            number_field("fraction",true);number_field("label_width",true);
            if(!node.contains("color"))throw std::runtime_error("Value bar requires a color");
            if(node.at("label_width")<0 || node.at("label_width")>256)throw std::runtime_error("Value bar label width is outside bounds");
        }
        if(op=="checkbox" && (!node.contains("value") || !node.at("value").is_boolean()))throw std::runtime_error("Invalid checkbox value");
        if(op=="disabled_begin" && node.contains("value") && !node.at("value").is_boolean())throw std::runtime_error("Invalid disabled scope value");
        for(const auto *key:{"pos","size","pivot","p2","min_size","max_size"})if(node.contains(key))(void)pair(node,key);
        if(node.contains("min_size") || node.contains("max_size")) {
            const auto minimum=pair(node,"min_size"),maximum=pair(node,"max_size");
            if(!node.contains("min_size") || !node.contains("max_size") || minimum.x<0 || minimum.y<0 || maximum.x<minimum.x || maximum.y<minimum.y)
                throw std::runtime_error("Invalid widget window constraints");
        }
        if(node.contains("color"))(void)color(node.at("color"));
        if(node.contains("colors"))for(const auto &[key,value]:node.at("colors").items()) {
            if(!colors.contains(key))throw std::runtime_error("Unknown widget color");(void)color(value);
        }
        if(node.contains("vars"))for(const auto &[key,value]:node.at("vars").items()) {
            if(pair_vars.contains(key))(void)pair(node.at("vars"),key.c_str());
            else if(!scalar_vars.contains(key) || !value.is_number() || value<0 || value>1e4)throw std::runtime_error("Unknown widget style variable");
        }
        if(op=="window_begin" || op=="child_begin" || op=="popup_begin")(void)flags(node,"flags",window_flags);
        if(op=="table_begin") {
            (void)flags(node,"flags",table_flags);
            if(!node.at("columns").is_number_integer() || node.at("columns")<1 || node.at("columns")>32)
                throw std::runtime_error("Widget table column count is outside bounds");
        }
        if(op=="input") {
            const auto maximum=node.value("maximum",255);
            if(maximum<1 || maximum>16384 || !node.at("value").is_string() || node.at("value").get_ref<const std::string &>().size()>std::size_t(maximum))
                throw std::runtime_error("Widget editor exceeds its bounds");
            if(node.value("multiline",false) && node.contains("editor"))throw std::runtime_error("Multiline editors cannot use history callbacks");
        }
        if(op=="slider" || op=="drag" || op=="number_input") {
            if(!node.at("value").is_number() || !node.at("min").is_number() || !node.at("max").is_number() || node.at("min")>node.at("max"))
                throw std::runtime_error("Invalid numeric widget bounds");
            number_field("value",true);number_field("min",true);number_field("max",true);
            if(node.contains("format") && !number_format(node.at("format").get_ref<const std::string &>(),node.value("integer",false)))throw std::runtime_error("Unsafe widget number format");
            if(node.value("integer",false) && (node.at("min")<-2147483647 || node.at("max")>2147483647))throw std::runtime_error("Integer widget bounds overflow");
            if(op=="number_input" && (!node.at("value").is_number_integer() || !node.at("min").is_number_integer() || !node.at("max").is_number_integer() || node.at("min")<-2147483647 || node.at("max")>2147483647))throw std::runtime_error("Invalid integer input");
        }
        if(op=="select") {
            if(!node.at("options").is_array() || node.at("options").size()>128 || !node.contains("value"))throw std::runtime_error("Select options exceed their bounds");
            for(const auto &option:node.at("options"))if(!option.is_object() || !option.contains("id") || !option.at("id").is_primitive() || !option.at("label").is_string() ||
                (option.contains("description") && !option.at("description").is_string()))throw std::runtime_error("Invalid select option");
        }
        if(op=="canvas")string_field("service",true);
        if(op=="data_table")validate_immediate_table(node);
        if(op=="hit_target" && (!node.contains("size") || pair(node,"size").x<=0 || pair(node,"size").y<=0))throw std::runtime_error("A hit target requires positive size");
        if(op=="hotspots") {
            string_field("id",true);
            if(!node.contains("size") || pair(node,"size").x<=0 || pair(node,"size").y<=0 || !node.at("points").is_array() || node.at("points").size()>256)throw std::runtime_error("Invalid hotspot inventory");
            for(const auto &point:node.at("points")) {
                (void)pair(point,"pos");
                if(!point.contains("radius") || !point.at("radius").is_number() || point.at("radius")<=0 || point.at("radius")>1024 ||
                    (point.contains("hint") && (!point.at("hint").is_string() || point.at("hint").get_ref<const std::string &>().size()>4096)))throw std::runtime_error("Invalid hotspot bounds");
            }
        }
        if(node.contains("shape") && node.at("shape")!="circle" && node.at("shape")!="rect")throw std::runtime_error("Invalid hit target shape");
        if(node.value("relative",std::string{})=="anchor" && !node.contains("anchor"))throw std::runtime_error("An anchored widget requires an anchor");
        if(op=="draw") {
            static const std::set<std::string,std::less<>> kinds{"rect","gradient","line","circle","polygon","text"};
            if(!node.contains("kind") || !kinds.contains(node.at("kind").get<std::string>()))throw std::runtime_error("Unknown draw primitive");
            for(const auto *key:{"rounding","thickness","radius","font","limit"})number_field(key);
            for(const auto *key:{"rounding","thickness","radius","limit"})if(node.contains(key) && (node.at(key)<0 || node.at(key)>1e7))throw std::runtime_error("Draw primitive dimensions are outside bounds");
            if(node.contains("font") && (node.at("font")<=0 || node.at("font")>1024))throw std::runtime_error("Draw font size is outside bounds");
            if(node.contains("segments") && (!node.at("segments").is_number_integer() || node.at("segments")<3 || node.at("segments")>256))throw std::runtime_error("Circle tessellation is outside bounds");
            if(node.contains("points")) {
                if(!node.at("points").is_array())throw std::runtime_error("Draw points must be an array");
                for(const auto &point:node.at("points")){Json entry={{"p",point}};(void)pair(entry,"p");}
            }
            if(node.at("kind")=="polygon" && (!node.contains("points") || node.at("points").size()<3))throw std::runtime_error("A polygon requires three points");
            if(node.contains("inks")) {
                if(!node.at("inks").is_array() || node.at("inks").size()!=4)throw std::runtime_error("A gradient requires four colors");
                for(const auto &ink:node.at("inks"))(void)color(ink);
            }
            if(node.at("kind")=="gradient" && !node.contains("inks"))throw std::runtime_error("A gradient requires colors");
            if(node.at("kind")=="text")string_field("value",true);
            if(node.contains("background"))(void)color(node.at("background"));
            if(node.contains("background_padding")) {
                const auto &padding=node.at("background_padding");if(!padding.is_array() || padding.size()!=4)throw std::runtime_error("Invalid text background padding");
                for(const auto &value:padding)if(!value.is_number() || value<0 || value>1024)throw std::runtime_error("Invalid text background padding");
            }
        }
        if(op=="progress" || op=="item_width" || op=="scroll_here")number_field("value",op!="scroll_here");
        if(op=="focus_item" && node.contains("offset") && (!node.at("offset").is_number_integer() || node.at("offset")<-1 || node.at("offset")>1024))throw std::runtime_error("Invalid focus offset");
        if(op=="plot") {
            if(!node.at("values").is_array())throw std::runtime_error("Plot samples must be an array");
            for(const auto &value:node.at("values"))if(!value.is_number() || std::abs(value.get<double>())>1e30)throw std::runtime_error("Invalid plot sample");
            number_field("min");number_field("max");
        }
        if(op=="table_row" || op=="table_column" || op=="table_headers" || op=="table_setup" || op=="table_background") {
            CheckedScope *table=nullptr;
            for(auto i=stack.rbegin();i!=stack.rend();++i){if(i->kind=="table"){table=&*i;break;}if(i->kind=="window" || i->kind=="child")break;}
            if(!table)throw std::runtime_error("Table operation requires an active table");
            if(op=="table_setup") {
                string_field("label",true);
                if(table->layout || ++table->setup>table->columns)throw std::runtime_error("Table columns must be declared before layout");
            } else table->layout=true;
            if(node.contains("index") && (!node.at("index").is_number_integer() || node.at("index")<0 || node.at("index")>=table->columns))throw std::runtime_error("Table column index is outside bounds");
        }
    }
    if(!stack.empty())throw std::runtime_error("Widget scopes must close within their frame");
}
Json immediate_viewport() {
    const auto &io=ImGui::GetIO();const auto &style=ImGui::GetStyle();
    return {{"width",io.DisplaySize.x},{"height",io.DisplaySize.y},{"font",ImGui::GetFontSize()},
        {"item_spacing",{style.ItemSpacing.x,style.ItemSpacing.y}},{"frame_padding",{style.FramePadding.x,style.FramePadding.y}},
        {"window_padding",{style.WindowPadding.x,style.WindowPadding.y}},{"cell_padding",{style.CellPadding.x,style.CellPadding.y}},
        {"line_height",ImGui::GetTextLineHeight()},{"line_spacing",ImGui::GetTextLineHeightWithSpacing()},
        {"frame_height",ImGui::GetFrameHeight()},{"frame_spacing",ImGui::GetFrameHeightWithSpacing()},{"font_scale",style.FontScaleMain}};
}
Json draw_immediate_plan(const Json &plan,std::string_view scope,const ImmediateServices &services) {
    validate_immediate_plan(plan);
    Json event=Json::object();
    const auto emit=[&](const Json &node,std::string_view type,Json value=Json()) {
        if(!event.empty())return;
        event={{"type",type},{"id",node.value("id",std::string{})},{"action",node.value("action",node.value("id",std::string{}))},
            {"field",node.value("field",std::string{})},{"value",std::move(value)}};
    };
    std::vector<Scope> stack;
    std::map<std::string,ImVec2,std::less<>> anchors;
    const auto visible=[&]{return stack.empty() || stack.back().visible;};
    ImGui::PushID(std::string(scope).c_str());
    try {
    for(const auto *pointer:nodes(plan)) {
        const auto &node=*pointer;const auto op=node.at("op").get<std::string>();
        if(op.ends_with("_begin")) {
            Scope entry{op.substr(0,op.size()-6),visible(),false};
            if(entry.visible) {
                entry.begun=true;
                if((entry.kind=="window" || entry.kind=="popup") && node.contains("min_size") && node.contains("max_size"))
                    ImGui::SetNextWindowSizeConstraints(pair(node,"min_size"),pair(node,"max_size"));
                if(entry.kind=="window") {
                    if(node.value("close_popups",false))ImGui::ClosePopupsOverWindow(ImGui::FindWindowByName(label(node).c_str()),false);
                    if(node.contains("pos"))ImGui::SetNextWindowPos(pair(node,"pos"),node.value("first_pos",false)?ImGuiCond_FirstUseEver:ImGuiCond_Always,pair(node,"pivot"));
                    if(node.contains("size"))ImGui::SetNextWindowSize(pair(node,"size"),node.value("first_size",false)?ImGuiCond_FirstUseEver:ImGuiCond_Always);
                    if(node.contains("alpha"))ImGui::SetNextWindowBgAlpha(node.at("alpha").get<float>());
                    if(node.value("focus",false))ImGui::SetNextWindowFocus();
                    bool open=true;
                    entry.visible=ImGui::Begin(label(node).c_str(),node.value("closable",false)?&open:nullptr,flags(node,"flags",window_flags));
                    if(!open)emit(node,"close");
                } else if(entry.kind=="child") {
                    auto size=pair(node,"size");
                    if(node.value("remaining_height",false))size.y=std::max(node.value("min_height",0.f),ImGui::GetContentRegionAvail().y);
                    entry.visible=ImGui::BeginChild(node.at("id").get_ref<const std::string &>().c_str(),size,
                        (node.value("borders",false)?ImGuiChildFlags_Borders:ImGuiChildFlags_None)|(node.value("nav_flattened",false)?ImGuiChildFlags_NavFlattened:0),flags(node,"flags",window_flags));
                } else if(entry.kind=="group")ImGui::BeginGroup();
                else if(entry.kind=="disabled")ImGui::BeginDisabled(node.value("value",true));
                else if(entry.kind=="style") {
                    if(node.contains("colors"))for(const auto &[key,value]:node.at("colors").items()){ImGui::PushStyleColor(colors.at(key),color(value));++entry.colors;}
                    if(node.contains("vars"))for(const auto &[key,value]:node.at("vars").items()) {
                        if(value.is_array())ImGui::PushStyleVar(pair_vars.at(key),pair(node.at("vars"),key.c_str()));
                        else ImGui::PushStyleVar(scalar_vars.at(key),value.get<float>());
                        ++entry.vars;
                    }
                } else if(entry.kind=="collapsing")entry.visible=ImGui::CollapsingHeader(label(node).c_str(),node.value("default_open",false)?ImGuiTreeNodeFlags_DefaultOpen:0);
                else if(entry.kind=="tab_bar")entry.begun=entry.visible=ImGui::BeginTabBar(node.at("id").get_ref<const std::string &>().c_str());
                else if(entry.kind=="tab")entry.begun=entry.visible=ImGui::BeginTabItem(label(node).c_str(),nullptr,node.value("selected",false)?ImGuiTabItemFlags_SetSelected:0);
                else if(entry.kind=="combo")entry.begun=entry.visible=ImGui::BeginCombo(label(node).c_str(),node.value("preview",std::string{}).c_str());
                else if(entry.kind=="tree")entry.begun=entry.visible=ImGui::TreeNodeEx(label(node).c_str(),node.value("default_open",false)?ImGuiTreeNodeFlags_DefaultOpen:0);
                else if(entry.kind=="table")entry.begun=entry.visible=ImGui::BeginTable(node.at("id").get_ref<const std::string &>().c_str(),node.at("columns").get<int>(),flags(node,"flags",table_flags),pair(node,"size"),node.value("inner_width",0.f));
                else if(entry.kind=="tooltip") {
                    entry.begun=entry.visible=ImGui::IsItemHovered();if(entry.begun)ImGui::BeginTooltip();
                } else if(entry.kind=="popup") {
                    if(node.contains("size"))ImGui::SetNextWindowSize(pair(node,"size"));
                    if(node.contains("pos"))ImGui::SetNextWindowPos(pair(node,"pos"),ImGuiCond_Always,pair(node,"pivot"));
                    bool open=true;
                    const auto popup_id=ImGui::GetID((node.value("modal",false)?label(node):node.at("id").get<std::string>()).c_str());
                    if(services.popup)services.popup(popup_id);
                    entry.begun=entry.visible=node.value("modal",false)?ImGui::BeginPopupModal(label(node).c_str(),&open,flags(node,"flags",window_flags)):
                        ImGui::BeginPopup(node.at("id").get_ref<const std::string &>().c_str(),flags(node,"flags",window_flags));
                    if(!open)emit(node,"close");
                }
            }
            stack.push_back(entry);continue;
        }
        if(op.ends_with("_end")) {
            const auto entry=stack.back();stack.pop_back();
            close_scope(entry);
            continue;
        }
        if(!visible())continue;
        if(op=="text") {
            auto value=node.at("value").get<std::string>();
            bool fitted=false;
            if(node.contains("fit_labels"))for(const auto &candidate:node.at("fit_labels")) {
                value=candidate.get<std::string>();fitted=value!=node.at("fit_labels")[0].get_ref<const std::string &>();if(ImGui::CalcTextSize(value.c_str()).x<=ImGui::GetContentRegionAvail().x)break;
            }
            if(node.value("align_frame",false))ImGui::AlignTextToFramePadding();
            const auto old_scale=ImGui::GetCurrentWindow()->FontWindowScale;
            if(node.contains("font_scale"))ImGui::SetWindowFontScale(node.at("font_scale").get<float>());
            if(node.value("align",std::string{})=="center")ImGui::SetCursorPosX(ImGui::GetCursorPosX()+std::max(0.f,(ImGui::GetContentRegionAvail().x-ImGui::CalcTextSize(value.c_str()).x)*.5f));
            if(node.contains("color"))ImGui::PushStyleColor(ImGuiCol_Text,color(node.at("color")));
            if(node.value("wrap",false))ImGui::PushTextWrapPos(node.value("wrap_at",0.f));
            if(node.value("single_line",false)) {
                const auto at=ImGui::GetCursorScreenPos();const auto width=ImGui::GetContentRegionAvail().x;
                const auto end=value.find_first_of("\r\n");auto *draw=ImGui::GetWindowDrawList();
                draw->PushClipRect(at,{at.x+width,at.y+ImGui::GetTextLineHeight()},true);
                draw->AddText(at,ImGui::GetColorU32(ImGuiCol_Text),value.data(),value.data()+std::min(value.size(),end));draw->PopClipRect();
                ImGui::Dummy({width,ImGui::GetTextLineHeight()});
            } else if(node.value("disabled",false))ImGui::TextDisabled("%s",value.c_str());else ImGui::TextUnformatted(value.c_str());
            if(node.value("clickable",false) && ImGui::IsItemClicked())emit(node,"activate",node.value("value",Json()));
            if(fitted && node.contains("fit_tail"))ImGui::TextUnformatted(node.at("fit_tail").get_ref<const std::string &>().c_str());
            if(node.value("wrap",false))ImGui::PopTextWrapPos();
            if(node.contains("color"))ImGui::PopStyleColor();
            if(node.contains("font_scale"))ImGui::SetWindowFontScale(old_scale);
        } else if(op=="button" || op=="small_button" || op=="selectable") {
            auto adapted=node;
            if(node.contains("fit_labels"))for(const auto &candidate:node.at("fit_labels")) {
                adapted["label"]=candidate;
                if(ImGui::CalcTextSize(candidate.get_ref<const std::string &>().c_str()).x+ImGui::GetStyle().FramePadding.x*2<=ImGui::GetContentRegionAvail().x)break;
            }
            const auto name=label(adapted);
            auto size=pair(node,"size");if(node.value("fit_width",false))size.x=std::min(size.x,ImGui::GetContentRegionAvail().x);
            if(node.value("align",std::string{})=="center")ImGui::SetCursorPosX(ImGui::GetCursorPosX()+std::max(0.f,(ImGui::GetContentRegionAvail().x-size.x)*.5f));
            const bool activated=op=="button"?ImGui::Button(name.c_str(),size):op=="small_button"?ImGui::SmallButton(name.c_str()):
                ImGui::Selectable(name.c_str(),node.value("selected",false),node.value("span_columns",false)?ImGuiSelectableFlags_SpanAllColumns:0,pair(node,"size"));
            if(services.feedback && node.contains("feedback"))services.feedback(activated,node.at("feedback").get_ref<const std::string &>());
            if(activated){if(node.value("close_popup",false))ImGui::CloseCurrentPopup();emit(node,"activate",node.value("value",Json()));}
        } else if(op=="checkbox") {
            bool value=node.at("value").get<bool>();if(ImGui::Checkbox(label(node).c_str(),&value))emit(node,"change",value);
        } else if(op=="radio") {
            if(ImGui::RadioButton(label(node).c_str(),node.value("selected",false)))emit(node,"activate",node.value("value",Json()));
        } else if(op=="select") {
            if(node.contains("width"))ImGui::SetNextItemWidth(node.at("width").get<float>());
            const auto current=node.at("value");std::string preview;
            for(const auto &option:node.at("options"))if(option.at("id")==current)preview=option.at("label").get<std::string>();
            if(node.contains("preview"))preview=node.at("preview").get<std::string>();
            if(node.contains("popup_width"))ImGui::SetNextWindowSizeConstraints({std::max(1.f,node.at("popup_width").get<float>()),0},{FLT_MAX,FLT_MAX});
            if(ImGui::BeginCombo(label(node).c_str(),preview.c_str())) {
                for(const auto &option:node.at("options")) {
                    const bool selected=option.at("id")==current;
                    const auto name=option.at("label").get<std::string>()+"##"+option.at("id").dump();
                    if(ImGui::Selectable(name.c_str(),selected) && !selected)emit(node,"change",option.at("id"));
                    if(option.contains("description") && ImGui::IsItemHovered()) {
                        ImGui::BeginTooltip();ImGui::PushTextWrapPos(ImGui::GetFontSize()*30);
                        ImGui::TextUnformatted(option.at("description").get_ref<const std::string &>().c_str());ImGui::PopTextWrapPos();ImGui::EndTooltip();
                    }
                    if(selected)ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
        } else if(op=="input") {
            const auto maximum=node.value("maximum",255);std::vector<char> buffer(maximum+1);
            const auto &value=node.at("value").get_ref<const std::string &>();std::memcpy(buffer.data(),value.data(),value.size());
            int input_flags=ImGuiInputTextFlags_EnterReturnsTrue;
            if(node.value("read_only",false))input_flags|=ImGuiInputTextFlags_ReadOnly;
            const auto editor=services.editors.find(node.value("editor",std::string{}));
            if(editor!=services.editors.end())input_flags|=ImGuiInputTextFlags_CallbackCompletion|ImGuiInputTextFlags_CallbackHistory;
            const auto callback=editor==services.editors.end()?nullptr:edit_callback;
            auto *context=editor==services.editors.end()?nullptr:const_cast<std::function<int(ImGuiInputTextCallbackData *)> *>(&editor->second);
            const auto name=label(node);bool submitted;
            if(auto *state=ImGui::GetInputTextState(ImGui::GetID(name.c_str()));state && state->TextA.Data &&
                std::string_view(state->TextA.Data,static_cast<std::size_t>(state->TextLen))!=value)
                state->ReloadUserBufAndKeepSelection();
            if(node.value("multiline",false))submitted=ImGui::InputTextMultiline(name.c_str(),buffer.data(),buffer.size(),pair(node,"size"),input_flags,callback,context);
            else if(node.contains("hint"))submitted=ImGui::InputTextWithHint(name.c_str(),node.at("hint").get_ref<const std::string &>().c_str(),buffer.data(),buffer.size(),input_flags,callback,context);
            else submitted=ImGui::InputText(name.c_str(),buffer.data(),buffer.size(),input_flags,callback,context);
            if(submitted)emit(node,"submit",std::string(buffer.data()));else if(ImGui::IsItemEdited() || std::strcmp(buffer.data(),value.c_str())!=0)emit(node,"change",std::string(buffer.data()));
        } else if(op=="number_input") {
            int value=node.at("value").get<int>();if(ImGui::InputInt(label(node).c_str(),&value))emit(node,"change",std::clamp(value,node.at("min").get<int>(),node.at("max").get<int>()));
        } else if(op=="slider" || op=="drag") {
            const bool integer=node.value("integer",false);bool changed=false;
            if(integer) {
                int value=node.at("value").get<int>();const auto format=node.value("format",std::string("%d"));
                changed=op=="slider"?ImGui::SliderInt(label(node).c_str(),&value,node.at("min").get<int>(),node.at("max").get<int>(),format.c_str(),node.value("no_input",false)?ImGuiSliderFlags_NoInput:0):
                    ImGui::DragInt(label(node).c_str(),&value,node.value("speed",1.f),node.at("min").get<int>(),node.at("max").get<int>(),format.c_str());
                if(node.value("center_snap",false)) {
                    const auto lo=ImGui::GetItemRectMin(),hi=ImGui::GetItemRectMax();const auto center=std::round((lo.x+hi.x)*.5f);
                    if(ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left) && std::abs(ImGui::GetIO().MousePos.x-center)<=2){changed=value!=0 || node.at("value")!=0;value=0;}
                    if(value && hi.x-lo.x>10)ImGui::GetWindowDrawList()->AddLine({center,hi.y-4},{center,hi.y},ImGui::GetColorU32(ImGuiCol_TextDisabled));
                }
                if(changed)emit(node,"change",value);
            } else {
                float value=node.at("value").get<float>();const auto format=node.value("format",std::string("%.3f"));
                changed=op=="slider"?ImGui::SliderFloat(label(node).c_str(),&value,node.at("min").get<float>(),node.at("max").get<float>(),format.c_str()):
                    ImGui::DragFloat(label(node).c_str(),&value,node.value("speed",.1f),node.at("min").get<float>(),node.at("max").get<float>(),format.c_str());
                if(changed)emit(node,"change",value);
            }
        } else if(op=="separator")ImGui::Separator();
        else if(op=="separator_text")ImGui::SeparatorText(node.at("value").get_ref<const std::string &>().c_str());
        else if(op=="spacing")ImGui::Spacing();
        else if(op=="same_line") {
            const auto fit=node.value("if_fits_label",std::string{});
            if(fit.empty() || ImGui::GetContentRegionAvail().x-ImGui::GetItemRectSize().x>=ImGui::CalcTextSize(fit.c_str()).x+ImGui::GetStyle().FramePadding.x*2+ImGui::GetStyle().ItemSpacing.x) {
                auto offset=node.value("offset",0.f);const auto align=node.value("align",std::string{});
                const auto width=ImGui::CalcTextSize(node.value("label",std::string{}).c_str()).x+(node.value("text_only",false)?0:ImGui::GetStyle().FramePadding.x*2);
                if(align=="right")offset=ImGui::GetWindowWidth()-width-ImGui::GetStyle().WindowPadding.x;
                else if(align=="center")offset=(ImGui::GetWindowWidth()-width)*.5f;
                ImGui::SameLine(offset,node.value("spacing",-1.f));
            }
        }
        else if(op=="dummy")ImGui::Dummy(pair(node,"size"));
        else if(op=="item_width")ImGui::SetNextItemWidth(node.at("value").get<float>());
        else if(op=="focus_item")ImGui::SetKeyboardFocusHere(node.value("offset",0));
        else if(op=="scroll_here")ImGui::SetScrollHereY(node.value("value",1.f));
        else if(op=="anchor") {
            const auto id=node.at("id").get<std::string>();if(anchors.size()>=64 && !anchors.contains(id))throw std::runtime_error("Widget anchors exceed their budget");anchors[id]=ImGui::GetCursorScreenPos();
        }
        else if(op=="cursor") {
            if(node.contains("anchor")) {
                // This restores a previously measured layout position after an
                // overlay hit target; it does not introduce a new layout extent.
                ImGui::SetCursorScreenPos(anchors.at(node.at("anchor").get<std::string>()));
                ImGui::GetCurrentWindow()->DC.IsSetPos=false;
            }
            else if(node.value("screen",false))ImGui::SetCursorScreenPos(pair(node,"pos"));else ImGui::SetCursorPos(pair(node,"pos"));
        }
        else if(op=="measure") {
            if(services.measurement) {
                const bool item=node.value("kind",std::string{})=="item";
                const auto at=item?ImGui::GetItemRectMin():ImGui::GetWindowPos(),size=item?ImGui::GetItemRectSize():ImGui::GetWindowSize();
                services.measurement(node.at("id").get_ref<const std::string &>(),{{"id",item?ImGui::GetItemID():0},{"x",at.x},{"y",at.y},{"width",size.x},{"height",size.y}});
            }
        } else if(op=="value_bar") {
            const auto at=ImGui::GetCursorScreenPos();const auto width=ImGui::GetContentRegionAvail().x;const float font=ImGui::GetFontSize();
            const auto value=node.at("value").get<std::string>(),name=node.at("label").get<std::string>();
            const auto number_width=ImGui::CalcTextSize(value.c_str()).x;
            const float left=at.x+std::max(font*node.at("label_width").get<float>(),ImGui::CalcTextSize(node.value("label_reserve",name).c_str()).x+font*.55f);
            const float right=at.x+width-std::max(number_width,ImGui::CalcTextSize(node.value("value_reserve",value).c_str()).x)-font*.55f;
            const float top=at.y+font*.26f,bottom=at.y+font*.75f,radius=(bottom-top)*.5f;
            auto *draw=ImGui::GetWindowDrawList();const auto ink=color(node.at("color"));
            draw->AddText(at,IM_COL32(227,231,219,255),name.c_str());draw->AddText({at.x+width-number_width,at.y},IM_COL32(214,222,206,255),value.c_str());
            if(right>left) {
                draw->AddRectFilled({left,top},{right,bottom},IM_COL32(11,22,18,255),radius);
                draw->AddRect({left,top},{right,bottom},ImGui::GetColorU32({ink.x,ink.y,ink.z,.42f}),radius);
                const auto end=std::lerp(left,right,std::clamp(node.at("fraction").get<float>(),0.f,1.f));
                if(end>left) {
                    draw->AddRectFilled({left,top},{end,bottom},ImGui::GetColorU32(ink),radius);
                    if(end-left>radius*2)draw->AddLine({left+radius,top+1},{end-radius,top+1},IM_COL32(255,248,221,100));
                }
            }
            ImGui::Dummy({width,font});
        } else if(op=="hotspots") {
            const auto relative=node.value("relative",std::string("window"));
            const auto base=relative=="anchor"?anchors.at(node.at("anchor").get<std::string>()):relative=="cursor"?ImGui::GetCursorScreenPos():ImGui::GetWindowPos();
            const auto pos=pair(node,"pos"),size=pair(node,"size");ImGui::SetCursorScreenPos({base.x+pos.x,base.y+pos.y});
            const bool activated=ImGui::InvisibleButton(node.at("id").get_ref<const std::string &>().c_str(),size);
            const auto mouse=ImGui::GetMousePos();const Json *nearest=nullptr;float distance=FLT_MAX;
            if(ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))for(const auto &point:node.at("points")) {
                const auto at=pair(point,"pos");const auto range=std::hypot(mouse.x-base.x-pos.x-at.x*size.x,mouse.y-base.y-pos.y-at.y*size.y);
                if(range<point.at("radius").get<float>() && range<distance){nearest=&point;distance=range;}
            }
            if(nearest && nearest->contains("hint"))ImGui::SetTooltip("%s",nearest->at("hint").get_ref<const std::string &>().c_str());
            if(activated && node.value("clickable",true))emit(node,"activate",{{"target",nearest?nearest->value("value",Json()):Json()},
                {"x",(mouse.x-base.x-pos.x)/size.x},{"y",(mouse.y-base.y-pos.y)/size.y}});
        } else if(op=="hit_target") {
            const auto relative=node.value("relative",std::string("window"));
            const auto base=relative=="anchor"?anchors.at(node.at("anchor").get<std::string>()):relative=="cursor"?ImGui::GetCursorScreenPos():relative=="item"?ImGui::GetItemRectMin():ImGui::GetWindowPos();
            const auto pos=pair(node,"pos");ImGui::SetCursorScreenPos({base.x+pos.x,base.y+pos.y});
            const auto size=pair(node,"size");const bool activated=ImGui::InvisibleButton(node.at("id").get_ref<const std::string &>().c_str(),size);
            const auto mouse=ImGui::GetMousePos();const bool in_shape=node.value("shape",std::string("rect"))!="circle" ||
                std::hypot((mouse.x-base.x-pos.x)/size.x-.5f,(mouse.y-base.y-pos.y)/size.y-.5f)<=.5f;
            if(in_shape && node.contains("hint") && ImGui::IsItemHovered())ImGui::SetTooltip("%s",node.at("hint").get_ref<const std::string &>().c_str());
            if(node.value("drag",false) && ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsMousePosValid()) {
                const auto mouse=ImGui::GetMousePos();emit(node,"change",{{"x",(mouse.x-base.x-pos.x)/size.x},{"y",(mouse.y-base.y-pos.y)/size.y}});
            } else if(activated && in_shape)emit(node,"activate",node.value("value",Json()));
        } else if(op=="draw") {
            const auto layer=node.value("layer",std::string("window"));
            auto &draw=*(layer=="background"?ImGui::GetBackgroundDrawList():layer=="foreground"?ImGui::GetForegroundDrawList():ImGui::GetWindowDrawList());
            const auto relative=node.value("relative",std::string("window"));
            const auto base=relative=="screen"?ImVec2{}:relative=="anchor"?anchors.at(node.at("anchor").get<std::string>()):relative=="cursor"?ImGui::GetCursorScreenPos():ImGui::GetWindowPos();
            const auto point=[&](const char *key){const auto p=pair(node,key);return ImVec2{base.x+p.x,base.y+p.y};};
            const auto pos=point("pos"),end=point("p2");
            const auto ink=node.contains("color")?ImGui::ColorConvertFloat4ToU32(color(node.at("color"))):ImGui::GetColorU32(ImGuiCol_Text);
            const auto kind=node.at("kind").get<std::string>();const auto thickness=node.value("thickness",1.f);
            if(kind=="rect") {
                if(node.value("filled",false))draw.AddRectFilled(pos,end,ink,node.value("rounding",0.f));
                else draw.AddRect(pos,end,ink,node.value("rounding",0.f),0,thickness);
            } else if(kind=="gradient") {
                const auto &inks=node.at("inks");draw.AddRectFilledMultiColor(pos,end,ImGui::ColorConvertFloat4ToU32(color(inks[0])),
                    ImGui::ColorConvertFloat4ToU32(color(inks[1])),ImGui::ColorConvertFloat4ToU32(color(inks[2])),ImGui::ColorConvertFloat4ToU32(color(inks[3])));
            } else if(kind=="line")draw.AddLine(pos,end,ink,thickness);
            else if(kind=="circle") {
                if(node.value("filled",false))draw.AddCircleFilled(pos,node.value("radius",1.f),ink,node.value("segments",0));
                else draw.AddCircle(pos,node.value("radius",1.f),ink,node.value("segments",0),thickness);
            } else if(kind=="polygon") {
                std::vector<ImVec2> points;for(const auto &p:node.at("points"))points.push_back({base.x+p[0].get<float>(),base.y+p[1].get<float>()});
                if(node.value("filled",false))draw.AddConcavePolyFilled(points.data(),static_cast<int>(points.size()),ink);
                else draw.AddPolyline(points.data(),static_cast<int>(points.size()),ink,node.value("closed",true)?ImDrawFlags_Closed:0,thickness);
            } else if(kind=="text") {
                const auto &value=node.at("value").get_ref<const std::string &>();auto *font=ImGui::GetFont();
                float size=node.value("font",ImGui::GetFontSize());auto measured=font->CalcTextSizeA(size,FLT_MAX,0,value.c_str());
                if(node.value("round_extent",false))measured.x=std::ceil(measured.x);
                const float scale=std::min(1.f,node.value("limit",FLT_MAX)/std::max(.001f,measured.x));
                const auto alignment=node.value("align",std::string{});
                const ImVec2 at{pos.x-measured.x*scale*(alignment=="right"?1.f:node.value("centered",false) || alignment=="center"?.5f:0.f),pos.y+(node.value("fit_vertical",true)?(1-scale)*size*.5f:0)};
                if(node.contains("background")) {
                    const auto padding=node.value("background_padding",Json::array({0,0,0,0}));
                    draw.AddRectFilled({at.x-padding[0].get<float>(),at.y-padding[1].get<float>()},{at.x+measured.x*scale+padding[2].get<float>(),at.y+measured.y*scale+padding[3].get<float>()},
                        ImGui::ColorConvertFloat4ToU32(color(node.at("background"))),node.value("rounding",0.f));
                }
                if(node.value("shadow",false))draw.AddText(font,size*scale,{at.x+1,at.y+1},IM_COL32(0,0,0,220),value.c_str());
                draw.AddText(font,size*scale,at,ink,value.c_str());
            }
        }
        else if(op=="table_row")ImGui::TableNextRow(0,node.value("height",0.f));
        else if(op=="table_column") {if(node.contains("index"))ImGui::TableSetColumnIndex(node.at("index").get<int>());else ImGui::TableNextColumn();}
        else if(op=="table_headers")ImGui::TableHeadersRow();
        else if(op=="table_background")ImGui::TableSetBgColor(node.value("target",std::string("row"))=="cell"?ImGuiTableBgTarget_CellBg:ImGuiTableBgTarget_RowBg0,ImGui::ColorConvertFloat4ToU32(color(node.at("color"))));
        else if(op=="table_setup")ImGui::TableSetupColumn(node.at("label").get_ref<const std::string &>().c_str(),node.value("fixed",false)?ImGuiTableColumnFlags_WidthFixed:ImGuiTableColumnFlags_WidthStretch,node.value("width",0.f));
        else if(op=="popup_open")ImGui::OpenPopup((node.value("modal",false)?label(node):node.at("id").get<std::string>()).c_str());
        else if(op=="canvas") {
            const auto found=services.canvases.find(node.at("service").get<std::string>());
            if(found!=services.canvases.end())found->second(node);
        } else if(op=="data_table")draw_immediate_table(node,services);
        else if(op=="progress")ImGui::ProgressBar(node.at("value").get<float>(),pair(node,"size",{-1,0}),node.value("label",std::string{}).c_str());
        else if(op=="plot") {
            const auto values=node.at("values").get<std::vector<float>>();
            ImGui::PlotLines(label(node).c_str(),values.data(),static_cast<int>(values.size()),0,node.value("overlay",std::string{}).c_str(),node.value("min",FLT_MAX),node.value("max",FLT_MAX),pair(node,"size"));
        }
    }
    }
    catch(...){while(!stack.empty()){close_scope(stack.back());stack.pop_back();}ImGui::PopID();throw;}
    ImGui::PopID();return event;
}
} // namespace curved::interface_ui
