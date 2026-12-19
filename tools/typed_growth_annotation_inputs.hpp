#pragma once
#include "typed_growth_checkpoint.hpp"
#include "typed_growth_file_identity.hpp"
#include "typed_microarena.hpp"
#include <map>
#include <tuple>

namespace curved::typed_growth {
// A shared native boundary for collection and subsequent TRAIN reads. Files are
// really SHA256-checked here; an orchestration assertion is not a verifier.
class AnnotationInputVerifier {
public:
    static constexpr std::string_view route="complete-native-observations-unassisted-frozen";
    void pin(const Json &value) {
        const fs::path path=value.at("path").get<std::string>();
        const auto expected=value.at("sha256").get<std::string>();
        const auto key=std::pair{fs::weakly_canonical(path).string(),expected};
        if(verified_.contains(key))return;
        require(verify_file_sha256(path,expected),"Annotated input SHA256 pin differs");
        verified_.emplace(key,value);
    }
    static Json teacher_case(const Json &episode) {
        const auto &physical=episode.at("physical_recipe");
        return {{"passed",episode.at("passed")},{"role_index",episode.at("role_index")},
            {"seed",episode.at("seed")},{"layout",episode.at("layout")},{"scenario",episode.at("scenario")},
            {"horizon_seconds",episode.at("seconds")},{"frames",episode.at("frames")},{"ticks",episode.at("ticks")},
            {"oracle_revision",episode.at("oracle_revision")},
            {"requested_geometry_fnv1a64",physical.at("requested_geometry_fnv1a64")},
            {"admitted_geometry_fnv1a64",physical.at("admitted_geometry_fnv1a64")}};
    }
    bool provenance(const Json &value) {
        const auto &source=value.at("source_policy");
        pin(source.at("weights"));pin(source.at("runtime"));
        pin(value.at("seed_registry"));pin(value.at("disjoint_train_seed_audit"));
        const auto &proof=value.at("ordinary_teacher_qualification");pin(proof);
        require(source.at("route_identity")==route,"Annotations use a different native observation/behavior route");
        const auto registry=read_json(value.at("seed_registry").at("path").get<std::string>());
        require(registry.at("schema")=="typed-growth-annotation-seed-registry-v1"&&registry.at("partition")=="train",
            "Annotations require an explicit TRAIN seed registry");
        const auto &requested=proof.at("case");bool registered=false;
        for(const auto &row:registry.at("cases"))if(row.at("role_index")==requested.at("role_index")&&
            row.at("scenario")==requested.at("scenario")&&row.at("seed")==requested.at("seed")&&row.at("layout")==requested.at("layout")&&
            row.at("horizon_seconds")==requested.at("horizon_seconds"))registered=true;
        require(registered,"Annotation case is absent from its pinned TRAIN seed registry");
        const auto audit=read_json(value.at("disjoint_train_seed_audit").at("path").get<std::string>());
        require(audit.at("schema")=="typed-growth-annotation-seed-audit-v1"&&audit.at("passed")==true&&
            audit.at("seed_registry")==value.at("seed_registry")&&audit.at("selection_and_final_overlap_count")==0&&
            audit.at("original_training_overlap_count")==0,"Annotation TRAIN seed disjointness audit differs");
        const auto report=read_json(proof.at("path").get<std::string>());
        require(report.at("completed")==true&&report.at("role")==requested.at("role_index")&&
            (report.at("mode")=="qualify"||report.at("mode")=="collect"),"Annotation proof is not an ordinary completed Teacher job");
        bool qualified=false;
        for(const auto &episode:report.at("teacher_episodes"))if(teacher_case(episode)==requested) {
            require(episode.at("split")=="train"&&episode.at("teacher_actions_executed")==true&&episode.at("passed")==true&&
                episode.at("competency_qualification")==false,"Annotation proof is not an executed passed TRAIN Teacher case");
            qualified=true;
        }
        require(qualified,"Annotation case differs from its actual ordinary Teacher qualification receipt");
        return true;
    }
    void recheck_all()const {for(const auto &[key,value]:verified_)require(verify_file_sha256(value.at("path").get<std::string>(),key.second),"Annotated input changed while the native job ran");}
private:
    std::map<std::pair<std::string,std::string>,Json> verified_;
};
} // namespace curved::typed_growth
