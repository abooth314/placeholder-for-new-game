#include "ui/interface_models.hpp"
#include "core/path.hpp"
#include <chrono>
#include <ctime>
#include <stdexcept>

namespace curved {
using Json=nlohmann::json;
namespace {
std::string modified_time(std::filesystem::file_time_type value) {
    const auto wall=std::filesystem::file_time_type::clock::to_sys(value);
    const auto timestamp=std::chrono::system_clock::to_time_t(std::chrono::time_point_cast<std::chrono::system_clock::duration>(wall));
    std::tm local{};
#ifdef _WIN32
    if(localtime_s(&local,&timestamp)!=0)return {};
#else
    if(!localtime_r(&timestamp,&local))return {};
#endif
    char text[32]{};std::strftime(text,sizeof(text),"%Y-%m-%d %H:%M",&local);return text;
}
unsigned checkpoint_index(const Json &request,std::size_t size) {
    const auto &value=request.at("checkpoint");
    if(!value.is_number_integer() || value<0 || value>=size)throw std::runtime_error("Checkpoint selection is unavailable");
    return value.get<unsigned>();
}
std::filesystem::path import_path(std::string_view value) {
    if(value.size()>4096 || value.find('\0')!=value.npos)throw std::runtime_error("Invalid checkpoint path");
    const auto first=value.find_first_not_of(" \t\r\n");if(first==value.npos)return {};
    value=value.substr(first,value.find_last_not_of(" \t\r\n")-first+1);
    if(value.size()>=2 && value.front()=='"' && value.back()=='"')value=value.substr(1,value.size()-2);
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(value.data()),value.size()));
}
}
std::string interface_model_key(const CombatModelId &id) {
    if(id.field)return "field@bundled";
    return std::string(combat_ai::weight_set_name(id.weights))+"@"+id.copy;
}
const CombatModelEntry &interface_model(const CombatModelLibrary &library,std::string_view key) {
    for(const auto &entry:library.entries()) if(interface_model_key(entry.id)==key) return entry;
    throw std::runtime_error("This model identity is unavailable");
}
Json observe_interface_models(const CombatModelLibrary &library,const CombatModelId &selected,bool details) {
    Json result={{"selected_model",interface_model_key(selected)},{"models",Json::array()},{"model_error",library.error()}};
    for(const auto &entry:library.entries()) {
        Json model={{"id",interface_model_key(entry.id)},{"label",entry.name},{"description",entry.notes},
            {"visible",entry.visible},{"origin",entry.origin},{"family",combat_model_name(entry.id.weights)},
            {"summary",combat_model_description(entry.id.weights)},{"checkpoints",Json::array()}};
        if(entry.id.field) {
            model["read_only"]=true;
            model["family"]="Field";
            model["summary"]=field_model_description;
        }
        if(details) {
            unsigned index=0;
            for(const auto &checkpoint:library.checkpoints(entry.id)) {
                Json file={{"index",index++},{"label",checkpoint.label},{"path",checkpoint.destination.string()},
                    {"saved",checkpoint.saved.has_value()},{"bytes",checkpoint.saved?checkpoint.saved->bytes:0},
                    {"modified",checkpoint.saved?modified_time(checkpoint.saved->modified):std::string{}},{"backups",Json::array()}};
                const auto backups=library.backups(checkpoint);file["backup_count"]=backups.size();unsigned backup=0;
                for(const auto &item:backups) {
                    if(backup>=64)break;
                    file["backups"].push_back({{"index",backup++},{"label",item.path.filename().string()},{"bytes",item.bytes},{"modified",modified_time(item.modified)}});
                }
                model["checkpoints"].push_back(std::move(file));
            }
        }
        result["models"].push_back(std::move(model));
    }
    return result;
}
Json observe_interface_model_backups(const CombatModelLibrary &library,const Json &request) {
    const auto &entry=interface_model(library,request.at("model").get<std::string>());
    const auto checkpoints=library.checkpoints(entry.id);const auto index=checkpoint_index(request,checkpoints.size());
    const auto backups=library.backups(checkpoints[index]);const auto &offset=request.at("offset");
    if(!offset.is_number_integer() || offset<0 || offset>backups.size())throw std::runtime_error("Backup page is unavailable");
    const auto first=offset.get<std::size_t>();Json rows=Json::array();
    for(auto i=first;i<std::min(backups.size(),first+64);++i)rows.push_back({{"index",i},{"label",backups[i].path.filename().string()},{"bytes",backups[i].bytes},{"modified",modified_time(backups[i].modified)}});
    return {{"model",interface_model_key(entry.id)},{"checkpoint",index},{"offset",first},{"total",backups.size()},{"rows",std::move(rows)}};
}
Json observe_interface_model_updates(const CombatModelLibrary &library,const Json &request) {
    const auto &entry=interface_model(library,request.at("model").get<std::string>());
    const auto checkpoints=library.checkpoints(entry.id);const auto index=checkpoint_index(request,checkpoints.size());
    Json rows=Json::array();for(const auto &role:library.training_updates(entry.id,checkpoints[index]))rows.push_back({{"label",role.name},{"value",std::to_string(role.updates)}});
    return {{"model",interface_model_key(entry.id)},{"checkpoint",index},{"rows",std::move(rows)}};
}
std::string interface_model_checkpoint_path(const CombatModelLibrary &library,const Json &request) {
    const auto &entry=interface_model(library,request.at("model").get<std::string>());
    const auto checkpoints=library.checkpoints(entry.id);const auto &checkpoint=checkpoints[checkpoint_index(request,checkpoints.size())];
    return utf8_path(checkpoint.saved?checkpoint.saved->path:checkpoint.destination);
}
void apply_interface_model(const Json &request,CombatModelLibrary &library,CombatModelId &selection) {
    const auto type=request.at("type").get<std::string>();
    const auto selected=interface_model(library,request.at("model").get<std::string>()).id;
    if(type=="model.select") {selection=selected;return;}
    if(selected.field)throw std::runtime_error("The bundled Field roster is read-only.");
    if(type=="model.edit") {library.edit(selected,request.at("name"),request.value("notes",std::string{}),request.value("visible",true));return;}
    if(type=="model.import") {
        selection=library.import(selected.weights,import_path(request.at("path").get<std::string>()),request.at("name").get<std::string>());return;
    }
    const auto checkpoints=library.checkpoints(selected);
    if(!request.at("checkpoint").is_number_integer() || request.at("checkpoint")<0 || request.at("checkpoint")>=checkpoints.size())
        throw std::runtime_error("Invalid checkpoint index");
    const auto index=request.at("checkpoint").get<unsigned>();
    if(index>=checkpoints.size())throw std::runtime_error("Checkpoint selection is unavailable");
    const auto &checkpoint=checkpoints[index];
    if(type=="model.copy") selection=library.duplicate(selected,checkpoint,request.at("name").get<std::string>());
    else if(type=="model.backup") library.back_up(selected,checkpoint);
    else if(type=="model.restore" || type=="model.copy_backup") {
        const auto backups=library.backups(checkpoint);
        if(!request.at("backup").is_number_integer() || request.at("backup")<0 || request.at("backup")>=backups.size())
            throw std::runtime_error("Invalid backup index");
        const auto backup=request.at("backup").get<unsigned>();
        if(backup>=backups.size())throw std::runtime_error("Checkpoint backup is unavailable");
        if(type=="model.copy_backup")selection=library.import(selected.weights,backups[backup].path,request.at("name").get<std::string>());
        else library.restore(selected,checkpoint,backups[backup]);
    } else throw std::runtime_error("Unknown model operation");
}
} // namespace curved
