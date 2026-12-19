#pragma once

#include <filesystem>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <string_view>

struct SDL_Surface;

namespace curved {
struct FeedbackDraft {
    bool bug = true, screenshot = true, snapshot = true;
    std::string title, details;
};
struct FeedbackText {
    std::string_view trimmed;
    int characters = 0;
    bool valid = true;
};
inline constexpr int feedback_summary_limit = 120, feedback_details_limit = 12000, feedback_draft_limit = 48000;
FeedbackText inspect_feedback_text(std::string_view text, bool multiline, bool trim = true);
std::string feedback_timestamp();
std::filesystem::path save_feedback_report(const std::filesystem::path &inbox, const FeedbackDraft &draft,
                                           std::string_view screen, std::string_view captured_at,
                                           SDL_Surface *frame, std::string_view capture_error,
                                           const nlohmann::json &snapshot);
} // namespace curved
