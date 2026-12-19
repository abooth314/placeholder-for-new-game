[CmdletBinding()]
param([Parameter(Mandatory=$true)][string]$Destination)
$ErrorActionPreference = 'Stop'
$prototypeRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../..'))
$destinationRoot = [IO.Path]::GetFullPath($Destination)
$allowedRoot = [IO.Path]::GetFullPath((Join-Path $prototypeRoot 'out/bot-scripting-20261120')) + [IO.Path]::DirectorySeparatorChar
if (-not ($destinationRoot + [IO.Path]::DirectorySeparatorChar).StartsWith($allowedRoot,[StringComparison]::OrdinalIgnoreCase)) { throw 'Overlay output must stay in this task output directory.' }
New-Item -ItemType Directory -Force (Join-Path $destinationRoot 'sim') | Out-Null
$overlayReceipts = @()
function Edit-Overlay([string]$Relative,[scriptblock]$Edit) {
    $sourcePath=Join-Path $prototypeRoot ('src/'+$Relative)
    $sourceText=[IO.File]::ReadAllText($sourcePath).Replace("`r`n","`n")
    $changedText=& $Edit $sourceText
    $outputPath=Join-Path $destinationRoot $Relative
    if (-not [IO.File]::Exists($outputPath) -or [IO.File]::ReadAllText($outputPath) -cne $changedText) {
        [IO.File]::WriteAllText($outputPath,$changedText,[Text.UTF8Encoding]::new($false))
    }
    $script:overlayReceipts += [pscustomobject]@{source=('src/'+$Relative);source_sha256=(Get-FileHash -LiteralPath $sourcePath).Hash;overlay=$outputPath;overlay_sha256=(Get-FileHash -LiteralPath $outputPath).Hash}
}
function Replace-One([string]$Text,[string]$Before,[string]$After) {
    if (($Text.Split([string[]]@($Before),[StringSplitOptions]::None).Count-1) -ne 1) { throw ('Overlay anchor drifted: '+$Before.Substring(0,[Math]::Min(100,$Before.Length))) }
    return $Text.Replace($Before,$After)
}
Edit-Overlay 'sim/world.hpp' {
    param($text)
    $text=Replace-One $text '#pragma once' "#pragma once`n#include `"actor_controls.hpp`""
    $text=Replace-One $text '    void step();' @'
    void step();
    void set_actor_control_source(std::shared_ptr<ActorControlSource> source);
    bool externally_controlled(Handle handle) const;
    const ActorControls *actor_controls(Handle handle) const;
    std::vector<ControllerObject> controller_objects(Handle handle) const;
    bool use_controller_object(Handle handle, std::uint64_t id);
    bool controller_ability_available(Handle handle, unsigned slot) const;
'@
    $text=Replace-One $text '    bool match_respawn_enabled_ = true;' @'
    bool match_respawn_enabled_ = true;
    void prepare_actor_controls(Actor &actor);
    void apply_actor_controls(Actor &actor);
    std::shared_ptr<ActorControlSource> control_source_;
    std::unordered_map<RefId, ActorControls> control_inputs_;
'@
    $text
}
Edit-Overlay 'sim/world.cpp' {
    param($text)
    $text=Replace-One $text '    ++stats_.ticks;' "    ++stats_.ticks;`n    control_inputs_.clear();"
    $text=Replace-One $text '        } else if (!ai || !a->ai) {' "        } else if (externally_controlled(handle)) {`n            prepare_actor_controls(*a);`n        } else if (!ai || !a->ai) {"
    $text=Replace-One $text '                               !combat_policy_owns(*a) &&' '                               !combat_policy_owns(*a) && !externally_controlled(handle) &&'
    $text=Replace-One $text '        const bool wants_sprint = (player_sprint || ai_sprint || policy_sprint)' "        const bool scripted_sprint = actor_controls(handle) && actor_controls(handle)->sprint;`n        const bool wants_sprint = (player_sprint || ai_sprint || policy_sprint || scripted_sprint)"
    $text=Replace-One $text '            } else if (policy_owned) {' "            } else if (externally_controlled(handle)) {`n                apply_actor_controls(*a);`n            } else if (policy_owned) {"
    $text=Replace-One $text '                if (combat && !a->action_disabled(time()) && combat_policy_owns(*a))' "                if (externally_controlled(handle)) apply_actor_controls(*a);`n                if (combat && !a->action_disabled(time()) && combat_policy_owns(*a))"
    $text
}
Edit-Overlay 'sim/tactics.cpp' {
    param($text)
    $text=Replace-One $text 'void World::plan_squad(Squad &s) {' @'
void World::plan_squad(Squad &s) {
    if (control_source_ && std::all_of(s.members.begin(), s.members.end(), [&](Handle h) {
            return !inspect(h) || externally_controlled(h);
        })) return;
'@
    $text=Replace-One $text 'void World::plan_actor(Actor &a) {' "void World::plan_actor(Actor &a) {`n    if (externally_controlled(a.handle)) return;"
    $text=Replace-One $text 'Handle World::nearest_target(const Actor &actor, bool support, double range, double minimum, bool adaptive_sight) {' "Handle World::nearest_target(const Actor &actor, bool support, double range, double minimum, bool adaptive_sight) {`n    if (externally_controlled(actor.handle)) return {};"
    $text=Replace-One $text '    const bool policy_aims = combat_policy_owns(a);' '    const bool policy_aims = combat_policy_owns(a) || externally_controlled(a.handle);'
    $text=Replace-One $text '    else if (player && a.facing_requested)' '    else if ((player || externally_controlled(a.handle)) && a.facing_requested)'
    $text=Replace-One $text 'void World::orient_actor(Actor &a) {' "void World::orient_actor(Actor &a) {`n    if (externally_controlled(a.handle) && !a.facing_requested) return;"
    $text=Replace-One $text '    const bool exact_goal = a.manual_intent || autonomous_policy(a.handle);' '    const bool exact_goal = a.manual_intent || autonomous_policy(a.handle) || externally_controlled(a.handle);'
    $text
}
Edit-Overlay 'sim/chat_tactics.cpp' {
    param($text)
    $text=Replace-One $text '        if (!actor || entry == chat_agents_.end())' '        if (!actor || externally_controlled(body) || entry == chat_agents_.end())'
    $text
}
Edit-Overlay 'sim/weapon_action.cpp' {
    param($text)
    $text=Replace-One $text '    else if (combat_policy_owns(a)) {' @'
    else if (externally_controlled(a.handle)) {
        const auto *input = actor_controls(a.handle);
        wants = input && input->guard;
    }
    else if (combat_policy_owns(a)) {
'@
    $text=Replace-One $text '        const bool policy_release = new_choice && (quick || autonomous_release || choice->intent == combat_ai::Intent::Release);' @'
        const auto *scripted = actor_controls(a.handle);
        const bool policy_release = (scripted && scripted->release) ||
            (new_choice && (quick || autonomous_release || choice->intent == combat_ai::Intent::Release));
'@
    $text
}
Edit-Overlay 'sim/weapon.hpp' {
    param($text)
    $text=Replace-One $text 'namespace curved {' "namespace curved {`n// Shared physical trajectory metadata, independent of controller policy.`ndouble ballistic_gravity(const AttackDef &attack);"
    $text
}
Edit-Overlay 'sim/combat.cpp' {
    param($text)
    $physical=@'
double arrow_gravity(const AttackDef &attack) {
    // Convert the authored bow arc at its reference reach into acceleration.
    const double reference_time = attack.range / attack.flight_speed;
    return 8 * std::max(.04, attack.range * attack.arc) / (reference_time * reference_time);
}
'@
    $text=Replace-One $text $physical ''
    $text=$text.Replace('arrow_gravity(', 'ballistic_gravity(')
    $text=Replace-One $text 'namespace curved {' ("namespace curved {`n"+$physical.Replace('arrow_gravity(', 'ballistic_gravity('))
    $text
}
$overlayReceipts | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $destinationRoot 'overlay-receipt.json')
Write-Output 'Prepared isolated native command hooks; live sources untouched.'
