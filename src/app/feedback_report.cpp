#include "app/feedback_report.hpp"
#include "core/path.hpp"
#include <SDL3/SDL.h>
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <random>
#include <sstream>
#include <stdexcept>

namespace curved {
namespace {
bool whitespace(unsigned c) {
    return (c >= 9 && c <= 13) || c == 0x20 || c == 0x85 || c == 0xa0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 || c == 0x202f ||
           c == 0x205f || c == 0x3000 || c == 0xfeff;
}
void write_file(const std::filesystem::path &path, std::string_view data) {
    std::ofstream file(path, std::ios::binary);
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
    file.close();
    if (!file)
        throw std::runtime_error("Could not write " + utf8_path(path.filename()) + ".");
}
} // namespace

FeedbackText inspect_feedback_text(std::string_view text, bool multiline, bool trim) {
    std::size_t begin = text.size(), end = begin;
    int characters = 0, last_nonspace = 0;
    for (std::size_t i = 0; i < text.size();) {
        const auto start = i;
        unsigned c = static_cast<unsigned char>(text[i++]), trailing = 0, minimum = 0;
        if (c >= 0xf8)
            return {{}, 0, false};
        if (c >= 0xf0) {
            c &= 7; trailing = 3; minimum = 0x10000;
        } else if (c >= 0xe0) {
            c &= 15; trailing = 2; minimum = 0x800;
        } else if (c >= 0xc0) {
            c &= 31; trailing = 1; minimum = 0x80;
        } else if (c >= 0x80)
            return {{}, 0, false};
        if (i + trailing > text.size())
            return {{}, 0, false};
        for (; trailing; --trailing) {
            const auto byte = static_cast<unsigned char>(text[i++]);
            if ((byte & 0xc0) != 0x80)
                return {{}, 0, false};
            c = (c << 6) | (byte & 0x3f);
        }
        if (c < minimum || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff) ||
            (c < 0x20 && !(multiline && c == '\n')) || c == 0x7f ||
            (!multiline && (c == 0x85 || c == 0x2028 || c == 0x2029)))
            return {{}, 0, false};
        const bool space = trim && whitespace(c);
        if (space && begin == text.size())
            continue;
        ++characters;
        if (!space) {
            if (begin == text.size())
                begin = start;
            end = i;
            last_nonspace = characters;
        }
    }
    return {text.substr(begin, end - begin), last_nonspace, true};
}

std::string feedback_timestamp() {
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm time{};
#ifdef _WIN32
    gmtime_s(&time, &now);
#else
    gmtime_r(&now, &time);
#endif
    std::ostringstream text;
    text << std::put_time(&time, "%Y-%m-%dT%H:%M:%SZ");
    return text.str();
}

std::filesystem::path save_feedback_report(const std::filesystem::path &inbox, const FeedbackDraft &draft,
                                           std::string_view screen, std::string_view captured_at,
                                           SDL_Surface *frame, std::string_view capture_error,
                                           const nlohmann::json &snapshot) {
    const auto title = inspect_feedback_text(draft.title, false);
    const auto details = inspect_feedback_text(draft.details, true);
    if (!title.valid || title.characters > feedback_summary_limit || !details.valid || details.characters == 0 ||
        details.characters > feedback_details_limit)
        throw std::invalid_argument("The report text is outside the save limits.");

    namespace fs = std::filesystem;
    const auto storage = filesystem_io_path(inbox);
    fs::create_directories(storage);
    const auto stamp = std::chrono::system_clock::now().time_since_epoch();
    std::random_device random;
    const auto id = std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(stamp).count()) + "-" +
                    std::to_string(random());
    const auto final = storage / id;
    const auto pending = storage / (".pending-" + id);
    if (!fs::create_directory(pending))
        throw std::runtime_error("Could not reserve a unique report directory.");
    try {
        std::string screenshot_error(capture_error);
        bool screenshot_saved = false;
        if (draft.screenshot && frame) {
            const auto path = pending / "screenshot.png";
            screenshot_saved = SDL_SavePNG(frame, utf8_path(path).c_str());
            if (!screenshot_saved) {
                screenshot_error = SDL_GetError();
                fs::remove(path);
            }
        }
        const bool snapshot_saved = draft.snapshot && !snapshot.is_null();
        const auto kind = draft.bug ? "bug" : "suggestion";
        nlohmann::json manifest{
            {"schema", 1}, {"id", id}, {"type", kind}, {"title", title.trimmed}, {"details", details.trimmed},
            {"screen", screen}, {"captured_at", captured_at}, {"saved_at", feedback_timestamp()},
            {"build", snapshot.is_object() ? snapshot.value("build", nlohmann::json::object()) : nlohmann::json::object()},
            {"screenshot", {{"requested", draft.screenshot}, {"available", frame != nullptr},
                            {"file", screenshot_saved ? "screenshot.png" : ""},
                            {"width", frame ? frame->w : 0}, {"height", frame ? frame->h : 0},
                            {"error", screenshot_error}}},
            {"session_snapshot", {{"requested", draft.snapshot}, {"available", !snapshot.is_null()},
                                  {"file", snapshot_saved ? "diagnostics.json" : ""}}}};
        if (snapshot_saved)
            write_file(pending / "diagnostics.json", snapshot.dump(2, ' ', false, nlohmann::json::error_handler_t::replace));
        std::string markdown = draft.bug ? "# Bug report\n\n" : "# Suggestion\n\n";
        if (!title.trimmed.empty())
            markdown += std::string(title.trimmed) + "\n\n";
        markdown += "Captured " + std::string(captured_at) + " · " + std::string(screen) + "\n\n" +
                    std::string(details.trimmed) + "\n";
        if (screenshot_saved)
            markdown += "\n[Captured frame](screenshot.png)\n";
        if (snapshot_saved)
            markdown += "\n[Session snapshot](diagnostics.json)\n";
        write_file(pending / "report.md", markdown);
        write_file(pending / "report.json", manifest.dump(2, ' ', false, nlohmann::json::error_handler_t::replace));
        fs::rename(pending, final);
    } catch (...) {
        std::error_code error;
        for (const auto *name : {"report.md", "report.json", "diagnostics.json", "screenshot.png"})
            fs::remove(pending / name, error);
        fs::remove(pending, error);
        throw;
    }
    return inbox / id;
}
} // namespace curved
