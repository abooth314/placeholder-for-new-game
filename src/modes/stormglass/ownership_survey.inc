// Community-reported 2023 standard locations; source qualification retained in reference_layout.json.
struct StandardPlan { Site site; double bearing; unsigned source_guid; };
const LandscapeTable<std::array<StandardPlan,3>,4> standard_plans{"stormglass/ownership_survey/standard_plans"};
