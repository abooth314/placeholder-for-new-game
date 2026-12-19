#pragma once

namespace curved {

enum class Detail { Low, Medium, High };

struct SceneQuality {
    int resolution_percent = 100;
    Detail scenery = Detail::High;
    Detail actors = Detail::High;
    Detail effects = Detail::High;

    bool operator==(const SceneQuality &) const = default;
};

} // namespace curved
