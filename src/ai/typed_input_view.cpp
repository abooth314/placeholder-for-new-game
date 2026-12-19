#include "ai/typed_input_view.hpp"
#include "ai/typed_policy.hpp"
#include <algorithm>
#include <array>
#include <iterator>
#include <stdexcept>
namespace curved::combat_ai {
namespace {
bool keep(std::string_view name,bool contacts=false) {
    if(contacts&&(name=="self.velocity.fr"||name=="self.velocity.up"))return true;
    constexpr std::array self{
        "self.pitch","self.look.rate_limit","self.stamina","self.weapon.windup","self.weapon.recovery",
        "self.weapon.phase","self.weapon.elapsed","self.primary.cooldown","self.requests.eligible",
        "self.projectile.speed","self.projectile.present","self.weapon.reach"};
    for(std::string_view prefix:self)if(name==prefix || (name.starts_with(prefix)&&name.size()>prefix.size()&&name[prefix.size()]=='.'))return true;
    for(unsigned row=0;row<25;++row) {
        const auto prefix="object."+std::to_string(row)+".";
        if(!name.starts_with(prefix))continue;
        const auto field=name.substr(prefix.size());
        if(contacts&&(field=="velocity.fr"||field=="velocity.up"||field=="velocity.known"||field=="current.focus"))return true;
        constexpr std::array fields{"present","position.fr","position.up","distance.ambient","direction.known",
            "visible","observation.age","observation.age_known","relation","focus.eligible"};
        for(std::string_view wanted:fields)if(field==wanted || (field.starts_with(wanted)&&field.size()>wanted.size()&&field[wanted.size()]=='.'))return true;
    }
    return false;
}
}
std::string_view typed_input_view_name(TypedInputView view) {
    switch(view){case TypedInputView::Full:return "full";case TypedInputView::ArcherMinimal:return "archer-minimal";case TypedInputView::ArcherContacts:return "archer-contacts";}
    throw std::invalid_argument("Unknown typed input view");
}
const std::vector<unsigned> &typed_input_view_columns(TypedInputView view) {
    (void)typed_input_view_name(view);
    static const auto full=[](){std::vector<unsigned> result;for(unsigned i=0;i<typed_input_columns;++i)result.push_back(i);return result;}();
    static const auto minimal=[](){std::vector<unsigned> result;const auto &schema=typed_feature_schema();
        for(unsigned i=0;i<schema.size();++i)if(keep(schema[i].name))result.push_back(i);return result;}();
    static const auto contacts=[](){std::vector<unsigned> result;const auto &schema=typed_feature_schema();
        for(unsigned i=0;i<schema.size();++i)if(keep(schema[i].name,true))result.push_back(i);return result;}();
    return view==TypedInputView::Full?full:view==TypedInputView::ArcherMinimal?minimal:contacts;
}
TypedViewExpansion expand_typed_input_view(std::span<float> weights,const TypedGraph &graph,TypedInputView from,TypedInputView to) {
    if(from!=TypedInputView::ArcherMinimal||to!=TypedInputView::ArcherContacts||weights.size()!=2*graph.parameters||graph.matrices[0].columns!=typed_input_columns)
        throw std::invalid_argument("Input expansion requires a dense minimal-to-contacts graph");
    const auto &old_columns=typed_input_view_columns(from),&new_columns=typed_input_view_columns(to);
    std::vector<unsigned> added;
    std::set_difference(new_columns.begin(),new_columns.end(),old_columns.begin(),old_columns.end(),std::back_inserter(added));
    TypedViewExpansion result;const auto &first=graph.matrices[0];
    for(unsigned row=0;row<first.rows;++row)for(unsigned col:added){const auto at=2*(first.weights+row*(first.columns+1)+col);weights[at]=weights[at+1]=0;++result.input_complex_coefficients;}
    const auto &pointer=graph.matrices[graph.pointer_matrix];
    for(unsigned col=0;col<typed_object_columns;++col)if(std::binary_search(added.begin(),added.end(),typed_self_columns+col))
        for(unsigned h=0;h<2;++h)for(unsigned input=0;input<=pointer.columns;++input){const auto at=2*(pointer.weights+(h*(typed_object_columns+1)+col)*(pointer.columns+1)+input);weights[at]=weights[at+1]=0;++result.pointer_complex_coefficients;}
    return result;
}
void apply_typed_input_view(std::span<std::complex<float>> packet,TypedInputView view) {
    if(packet.size()!=typed_input_columns)throw std::invalid_argument("Input view needs the complete typed packet");
    if(view==TypedInputView::Full)return;
    const auto &columns=typed_input_view_columns(view);unsigned next=0;
    for(unsigned i=0;i<packet.size();++i) {if(next<columns.size()&&columns[next]==i)++next;else packet[i]={};}
}
} // namespace curved::combat_ai
