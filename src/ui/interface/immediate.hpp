#pragma once
#include "package.hpp"
#include <functional>
#include <map>
#include <string_view>

struct ImGuiInputTextCallbackData;
namespace curved::interface_ui {
struct ImmediateTableSource {
    std::function<std::size_t(const Json &)> count;
    std::function<Json(std::size_t,std::size_t,const Json &)> rows;
};
// Native services contain no screen registry or retained presentation state.
// Editor callbacks provide completion/history; canvases are passive renderers.
struct ImmediateServices {
    std::map<std::string, std::function<int(ImGuiInputTextCallbackData *)>, std::less<>> editors;
    std::map<std::string, std::function<void(const Json &)>, std::less<>> canvases;
    std::map<std::string,ImmediateTableSource,std::less<>> tables;
    std::function<void(unsigned)> popup;
    std::function<void(bool,std::string_view)> feedback;
    std::function<void(std::string_view,const Json &)> measurement;
};
void validate_immediate_plan(const Json &plan);
Json draw_immediate_plan(const Json &plan, std::string_view scope, const ImmediateServices &services);
Json immediate_viewport();
bool valid_widget_number_format(std::string_view,bool integer=false);
void validate_immediate_services(const Json &,const Json &);
} // namespace curved::interface_ui
