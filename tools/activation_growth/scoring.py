"""Floor-aware balanced selection; faults and final holdout cannot become scores."""
import math
try: from .common import ROLES, require
except ImportError: from common import ROLES, require

def rank(candidates, cases):
    required = {(role, case["id"]): case for case in cases if case.get("required", True)
                for role in case.get("roles", ROLES)}
    require(required and {role for role, _ in required} == set(ROLES), "Six-class task coverage required")
    complete, incomplete, faults = [], [], []
    for candidate in candidates:
        if candidate.get("fault"):
            faults.append({"id": candidate["id"], "fault": candidate["fault"], "is_policy_score": False}); continue
        if candidate.get("partition") != "selection":
            require(candidate.get("partition") != "final-holdout", "Final holdout cannot select distributions")
            incomplete.append({"id": candidate["id"], "reason": "Not selection evidence"}); continue
        rows = {(row["role"], row["case_id"]): row for row in candidate.get("outcomes", [])}
        require(len(rows) == len(candidate.get("outcomes", [])), "Duplicate role/task outcome identity")
        if not set(required) <= set(rows):
            incomplete.append({"id": candidate["id"], "missing": [list(key) for key in required if key not in rows]}); continue
        valid = []
        for key, definition in required.items():
            row = rows[key]
            require(row.get("qualified") is True and row.get("teacher_actions") is False and row.get("native_updates") == 0,
                    "Evaluation must be qualified, frozen and assistance-free")
            total, success, performance = row["trials"], row["successes"], row["performance"]
            require(type(total) is int and total > 0 and type(success) is int and 0 <= success <= total,
                    "Invalid physical outcome counts")
            require(type(performance) in (int, float) and math.isfinite(performance) and performance >= 0,
                    "Missing/nonfinite physical performance is invalid evidence")
            floor = definition["success_floor"]
            require(type(floor) in (int, float) and math.isfinite(floor) and 0 <= floor <= 1, "Explicit task floor required")
            rule = definition.get("role_performance", {}).get(str(key[0]), definition.get("performance", {}))
            valid.append({**row, "success_fraction": success / total, "floor": floor, "floor_margin": success / total - floor,
                          "direction": rule.get("direction", definition.get("performance_direction", "maximize"))})
        complete.append({**candidate, "task_vector": valid})
    denominators = {}
    for key, definition in required.items():
        values = [next(row["performance"] for row in candidate["task_vector"] if (row["role"], row["case_id"]) == key) for candidate in complete]
        rule = definition.get("role_performance", {}).get(str(key[0]), definition.get("performance", {}))
        direction = rule.get("direction", definition.get("performance_direction", "maximize"))
        require(direction in ("maximize", "minimize"), "Unknown performance direction")
        denominators[key] = (max(values) if direction == "maximize" else min(values)) if values else 0
    for candidate in complete:
        for row in candidate["task_vector"]:
            denominator = denominators[row["role"], row["case_id"]]
            if row["direction"] == "maximize": row["normalized_performance"] = row["performance"] / denominator if denominator else 0
            else: row["normalized_performance"] = denominator / row["performance"] if row["performance"] else 1
        role_success = [sum(row["success_fraction"] for row in candidate["task_vector"] if row["role"] == role) /
                        sum(row["role"] == role for row in candidate["task_vector"]) for role in ROLES]
        role_performance = [sum(row["normalized_performance"] for row in candidate["task_vector"] if row["role"] == role) /
                            sum(row["role"] == role for row in candidate["task_vector"]) for role in ROLES]
        candidate.update(floors_passed=all(row["floor_margin"] >= 0 for row in candidate["task_vector"]),
                         worst_floor_margin=min(row["floor_margin"] for row in candidate["task_vector"]),
                         weakest_task_success=min(row["success_fraction"] for row in candidate["task_vector"]),
                         balanced_success=sum(role_success) / 6, balanced_performance=sum(role_performance) / 6)
    complete.sort(key=lambda c: (-int(c["floors_passed"]), -c["worst_floor_margin"], -c["weakest_task_success"],
                                 -c["balanced_success"], -c["balanced_performance"], c["id"]))
    return {"schema": "growth-selection-ranking-v1", "ranking": complete, "incomplete": incomplete, "faults": faults,
            "verdict": "best tested under the pinned selection protocol; no early general policy competency claim",
            "denominators": {f"{role}/{case}": value for (role, case), value in denominators.items()}}
