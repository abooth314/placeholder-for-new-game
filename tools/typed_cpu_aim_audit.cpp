// Separate CPU descriptive audit. No World/GPU/Learner/optimizer/model writes.
#include "typed_growth_checkpoint.hpp"
#include "typed_growth_file_identity.hpp"
#include "ai/typed_activation_dataset.hpp"
#include <array>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <map>
#include <cstring>
#include <set>
namespace ai=curved::combat_ai; namespace growth=curved::typed_growth;
namespace legacy=ai::activation_dataset; namespace fs=std::filesystem; using J=nlohmann::json;
void need(bool b,const char *s){growth::require(b,s);}
void verify(const J &p){const fs::path f=p.at("path").get<std::string>();need(fs::file_size(f)==p.at("bytes").get<std::uint64_t>()&&growth::verify_file_sha256(f,p.at("sha256").get<std::string>()),"Pinned input changed");}
void publish(const fs::path &p,const J &j){
 need(fs::is_directory(p.parent_path())&&!fs::exists(p),"Output must be new inside provisioned managed directory");
 const auto s=j.dump(2)+"\n";need(s.size()<8*1024*1024,"Summary exceeds bound");
#ifdef _WIN32
 auto *f=_wfopen(p.c_str(),L"wbx");
#else
 auto *f=std::fopen(p.c_str(),"wbx");
#endif
 need(f,"Exclusive output creation failed");const bool ok=std::fwrite(s.data(),1,s.size(),f)==s.size();const auto closed=std::fclose(f);need(ok&&closed==0,"Output write failed; preserve partial");
}
struct Stats {
 unsigned n=0; std::array<double,2> error{},model2{},teacher2{},modelabs{},teacherabs{},modelmax{},teachermax{};
 void add(std::array<float,2> m,std::array<float,2> t){++n;for(unsigned a=0;a<2;++a){need(std::isfinite(m[a])&&std::isfinite(t[a]),"Nonfinite look output/target");const double d=double(m[a])-double(t[a]);error[a]+=d*d;model2[a]+=double(m[a])*m[a];teacher2[a]+=double(t[a])*t[a];modelabs[a]+=std::abs(m[a]);teacherabs[a]+=std::abs(t[a]);modelmax[a]=std::max(modelmax[a],double(std::abs(m[a])));teachermax[a]=std::max(teachermax[a],double(std::abs(t[a])));}}
 void merge(const Stats &b){n+=b.n;for(unsigned a=0;a<2;++a){error[a]+=b.error[a];model2[a]+=b.model2[a];teacher2[a]+=b.teacher2[a];modelabs[a]+=b.modelabs[a];teacherabs[a]+=b.teacherabs[a];modelmax[a]=std::max(modelmax[a],b.modelmax[a]);teachermax[a]=std::max(teachermax[a],b.teachermax[a]);}}
 J json()const{need(n>0,"Empty score subset");J axes=J::object();for(unsigned a=0;a<2;++a)axes[a?"pitch":"yaw"]={{"MSE",error[a]/n},{"RMSE",std::sqrt(error[a]/n)},{"model_RMS",std::sqrt(model2[a]/n)},{"teacher_RMS",std::sqrt(teacher2[a]/n)},{"model_mean_absolute",modelabs[a]/n},{"teacher_mean_absolute",teacherabs[a]/n},{"model_max_absolute",modelmax[a]},{"teacher_max_absolute",teachermax[a]}};return {{"rows",n},{"axes",axes},{"mean_axis_MSE",(error[0]+error[1])/(2*n)},{"mean_axis_RMSE",std::sqrt((error[0]+error[1])/(2*n))},{"vector_MSE",(error[0]+error[1])/n},{"vector_RMSE",std::sqrt((error[0]+error[1])/n)}};}
};
using Z=std::complex<float>;
// Mirrors only graph_reference dense affine/activation and two real-head dots.
std::array<float,2> tail(std::span<const float>w,std::span<const Z>x,const ai::TypedGraph&g,const ai::TypedDenseDistributions&counts){
 const auto pair=[&](unsigned n){return Z{w[2*n],w[2*n+1]};};const auto &d=g.matrices[g.final_dense_matrix],&h=g.matrices[g.head_matrix];
 need(d.kind==ai::TypedMatrixKind::Mixed&&h.kind==ai::TypedMatrixKind::Real&&d.rows==384&&x.size()==d.columns&&h.columns==d.rows,"Tail graph unsupported");std::vector<Z> y(d.rows);
 for(unsigned r=0;r<d.rows;++r){Z sum=pair(d.weights+r*(d.columns+1)+d.columns);for(unsigned c=0;c<d.columns;++c)sum+=pair(d.weights+r*(d.columns+1)+c)*x[c];y[r]=ai::typed_activate(sum,counts[g.final_dense_matrix]->activation(r));}
 std::array<float,2> result{};for(unsigned r=0;r<2;++r){Z sum=pair(h.weights+r*(h.columns+1)+h.columns);sum.imag(0);for(unsigned c=0;c<h.columns;++c)sum+=Z{std::real(std::conj(pair(h.weights+r*(h.columns+1)+c))*y[c]),0};result[r]=sum.real();}return result;
}
int main(int argc,char **argv){try{
 need(argc==3,"Usage: CPU_AIM_AUDIT PINNED_MANIFEST NEW_OUTPUT_JSON");const fs::path manifest=fs::absolute(argv[1]);const auto sha=growth::file_sha256(manifest);const auto j=growth::read_json(manifest);
 need(j.at("schema")=="typed-cpu-aim-audit-v1"&&j.at("role")==1&&j.at("input_view")=="full","Unsupported audit contract");
 need(j.at("corpora").size()==4&&j.at("points").size()>=5&&j.at("points").size()<=7,"Audit bound exceeded");
 for(const auto &p:j.at("source_pins"))verify(p);
 const auto &graph=ai::typed_lab_graph(1);const auto core_words=2*graph.matrices[graph.final_dense_matrix].weights;
 struct Corpus{J spec;std::vector<legacy::Record> rows;};std::vector<Corpus> corpora;std::set<std::string> paths;std::set<unsigned> seeds;
 for(const auto &c:j.at("corpora")){verify(c.at("binary"));verify(c.at("metadata"));need(paths.insert(c.at("binary").at("path")).second,"Duplicate corpus");
  auto rows=legacy::read(j.at("runtime_root").get<std::string>(),c.at("binary").at("path").get<std::string>());const auto meta=growth::read_json(c.at("metadata").at("path").get<std::string>());
  need(legacy::digest(rows)==std::stoull(meta.at("records_fnv1a64").get<std::string>(),nullptr,16),"Metadata/payload FNV mismatch");
  for(unsigned ep=0;ep<legacy::train_episodes;++ep){need(seeds.insert(rows[ep*legacy::decisions].seed).second,"Duplicate TRAIN seed across pools");for(unsigned d=0;d<legacy::decisions;++d){const auto &r=rows[ep*legacy::decisions+d];need(r.role==1&&r.split==legacy::Split::Train&&r.episode==ep&&r.decision==d,"TRAIN identity mismatch");}}
  // Reader validates all bytes; only TRAIN rows are retained for forwarding/scoring.
  rows.resize(legacy::train_episodes*legacy::decisions);corpora.push_back({c,std::move(rows)});
 }
 J result{{"schema","typed-cpu-aim-audit-result-v1"},{"manifest_sha256",sha},{"role",1},{"input_view","full"},{"updates",0},{"fits",0},{"Worlds",0},{"GPU_submissions",0},{"model_writes",false},{"heldout_forward_calls",0},{"points",J::array()}};
 need(j.at("selected_cases").is_array()&&!j.at("selected_cases").empty()&&j.at("selected_cases").size()<=16,"Missing/bounded TRAIN case selection");
 std::set<std::pair<std::string,unsigned>> selected;for(const auto &c:j.at("selected_cases")){const auto ep=c.at("episode").get<unsigned>();need(ep<4&&selected.insert({c.at("corpus").get<std::string>(),ep}).second,"Duplicate/non-TRAIN selection");}
 struct Cached{ai::AutonomousInput input;decltype(ai::AutonomousInput{}.memory) output_memory;std::vector<Z> features;};
 std::map<std::pair<std::string,unsigned>,std::vector<Cached>> cache;
 std::vector<float> anchor_core,anchor_look;std::string core;std::set<std::string> ids;unsigned forwards=0,tail_calls=0,qualification_calls=0;double max_latent=0,max_physical=0;
 for(const auto &p:j.at("points")){need(ids.insert(p.at("id")).second,"Duplicate point");verify(p.at("weights"));verify(p.at("receipt"));const auto parent=growth::read_parent(p.at("weights").at("path").get<std::string>(),1,p.at("receipt").at("path").get<std::string>());
  need(parent.stages<=1&&parent.counts.at("D1")==J::array({48,592,0,128,0}),"Unexpected parent/core counts");
  need(p.at("dense_counts").at("D1")==parent.counts.at("D1"),"D1 counts changed");
  if(parent.stages)need(parent.graph==graph&&parent.counts==p.at("dense_counts")&&parent.receipt.at("provenance").at("accepted_updates")==p.at("accepted_updates"),"Snapshot identity/update mismatch");else need(p.at("accepted_updates")==0,"Direct parent must be U0");
  std::vector<float> w(2*graph.parameters);const auto transfer=growth::transfer_parent(parent,w,graph);need(ai::valid_typed_lab_weights(w,graph),"Invalid promoted weights");const auto before=growth::hash(w),ch=growth::hash(std::span(w).first(core_words));
  need(before==p.at("promoted_fnv1a64").get<std::string>(),"Promoted bank FNV mismatch");if(core.empty()){need(p.at("id")=="parent identity g1 U0"&&p.at("dense_counts").at("D4")==J::array({0,0,0,0,384})&&before=="88412221c42c5fbc","Anchor is not verified identity-linear U0");core=ch;anchor_core.assign(w.begin(),w.begin()+core_words);const auto &h=graph.matrices[graph.head_matrix];anchor_look.assign(w.begin()+2*h.weights,w.begin()+2*h.weights+4*(h.columns+1));}need(ch==core&&std::memcmp(anchor_core.data(),w.data(),core_words*sizeof(float))==0,"D1/L1 coefficient bytes differ");const auto counts=growth::parse_counts(graph,p.at("dense_counts"));
  const auto &hm=graph.matrices[graph.head_matrix];need(std::memcmp(anchor_look.data(),w.data()+2*hm.weights,anchor_look.size()*sizeof(float))==0,"Frozen LOOK coefficients changed");
  Stats total_latent,total_rate;J episodes=J::array();
  unsigned scored_cases=0;for(const auto &c:corpora)for(unsigned ep=0;ep<legacy::train_episodes;++ep){if(!selected.contains({c.spec.at("id").get<std::string>(),ep}))continue;++scored_cases;Stats latent,rate;
   const auto key=std::make_pair(c.spec.at("id").get<std::string>(),ep);auto &cached=cache[key];
   if(cached.empty()){need(p.at("id")=="parent identity g1 U0","First point must be linear identity anchor");ai::AutonomousInput in{};in.model=1;
    for(unsigned d=0;d<legacy::decisions;++d){in.observation=c.rows[ep*legacy::decisions+d].observation;std::vector<Z> nodes(graph.nodes);const auto out=ai::typed_lab_reference(w,in,graph,counts,nodes,ai::TypedInputView::Full);++forwards;const auto &dm=graph.matrices[graph.final_dense_matrix];cached.push_back({in,out.memory,{nodes.begin()+dm.input,nodes.begin()+dm.input+dm.columns}});in.memory=out.memory;}
   }
   need(cached.size()==80,"Incomplete cached episode");
   for(unsigned d=0;d<legacy::decisions;++d){const auto &r=c.rows[ep*legacy::decisions+d];const auto &cc=cached[d];const auto m=tail(w,cc.features,graph,counts);++tail_calls;const std::array<float,2> t{r.label.controls[0],r.label.controls[1]};const float limit=r.observation.self[ai::AutoLookRateLimit];need(std::isfinite(limit)&&limit>=0,"Invalid look limit");
    if(d==0||d==15||d==79){const auto out=ai::typed_lab_reference(w,cc.input,graph,counts,{},ai::TypedInputView::Full);++forwards;++qualification_calls;need(out.memory==cc.output_memory,"Exact recurrent memory differs at qualification row");const std::array<float,2> expected{out.heads[0].real(),out.heads[0].imag()};for(unsigned a=0;a<2;++a){const double ld=std::abs(double(m[a])-expected[a]),pd=std::abs(double(limit*std::tanh(m[a]))-double(limit*std::tanh(expected[a])));max_latent=std::max(max_latent,ld);max_physical=std::max(max_physical,pd);need(ld<=3e-6+3e-6*std::abs(expected[a])&&pd<=3e-6+3e-6*std::abs(limit*std::tanh(expected[a])),"Cached tail/full reference parity failed");}}
    latent.add(m,t);rate.add({limit*std::tanh(m[0]),limit*std::tanh(m[1])},{limit*std::tanh(t[0]),limit*std::tanh(t[1])});
   }
   total_latent.merge(latent);total_rate.merge(rate);episodes.push_back({{"corpus",c.spec.at("id")},{"episode",ep},{"seed",c.rows[ep*legacy::decisions].seed},{"split","TRAIN"},{"decisions",80},{"latent",latent.json()},{"decoded_rad_s",rate.json()}});
  }
  need(scored_cases==selected.size(),"Unknown selected corpus");need(before==growth::hash(w),"Observer mutated weights");verify(p.at("weights"));verify(p.at("receipt"));result["points"].push_back({{"id",p.at("id")},{"source",p},{"source_body_idle_radius",parent.controls.body_idle_radius},{"promoted_fnv1a64",before},{"core_fnv1a64",ch},{"transfer",transfer},{"latent",total_latent.json()},{"decoded_rad_s",total_rate.json()},{"episodes",episodes}});
 }
 for(const auto &c:j.at("corpora")){verify(c.at("binary"));verify(c.at("metadata"));}for(const auto &p:j.at("source_pins"))verify(p);need(growth::file_sha256(manifest)==sha,"Manifest changed");result["CPU_forward_calls"]=forwards;result["cached_tail_calls"]=tail_calls;result["full_reference_qualification_calls"]=qualification_calls;result["tail_parity_max_latent_absolute_error"]=max_latent;result["tail_parity_max_decoded_rad_s_absolute_error"]=max_physical;result["tail_parity_tolerance"]="3e-6 absolute +3e-6 relative, both latent and rad/s";result["passed"]=true;publish(fs::absolute(argv[2]),result);return 0;
}catch(const std::exception &e){std::cerr<<"CPU aim audit failed: "<<e.what()<<'\n';return 1;}}
