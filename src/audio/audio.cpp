#include "audio/audio.hpp"
#include "audio/spatial.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace curved {
namespace {
constexpr std::size_t voice_limit = 24, reserved_sources = 4, request_limit = 512;
constexpr unsigned block_frames = 256, queue_frames = 2048;
constexpr unsigned capture_frames = audio_rate * 60;

SpatialCue centered() {
    constexpr double center = .7071067811865476;
    return {{center, center}, {0, 0}, {1, 1}};
}
nlohmann::json vector_json(h3::Vec p) { return {p.t, p.x, p.y, p.z}; }
} // namespace

struct Audio::Impl {
    struct Voice {
        std::string_view cue;
        const AudioClip *clip = nullptr;
        h3::Vec point{};
        std::uint64_t source = 0;
        double cursor = 0, start = 0, end = 0, rate = 1, rank = 0;
        float gain = 1, level = 0, range = 52, priority = 6;
        SpatialCue spatial{}, target{};
        std::array<float, 2> low{};
        double blocked = 0;
        std::uint64_t next_occlusion = 0, located_at = 0;
        std::uint64_t occlusion_geometry = 0, occlusion_at = 0;
        h3::Vec occlusion_eye{}, occlusion_point{};
        bool ambience = false, centered = false, live = true, initialized = false, finished = false, reserved = false;
    };
    struct Queued {
        AudioRequest request;
        const AudioClip *clip;
        std::uint64_t due;
    };
    struct Recent {
        std::string_view cue;
        std::uint64_t at = 0;
        h3::Vec point{};
    };
    struct Trace {
        std::string_view cue;
        std::uint64_t frame, tick, source;
        h3::Vec point, listener, right, up;
        std::array<double, 2> gain;
        double distance, blocked;
        bool centered;
        float range, priority, authored_gain;
        double rate;
    };
    std::shared_ptr<const AudioContent> content;
    std::string phase;
    std::shared_ptr<const AudioBank> bank;
    AudioBank legacy_clips, session_clips;
    std::map<std::string_view, const AudioClip *, std::less<>> clips;
    MusicPlayer score;
    std::map<std::string_view, int, std::less<>> legacy_priority;
    SDL_AudioStream *stream = nullptr;
    std::vector<Voice> voices;
    std::vector<Queued> pending;
    std::array<Recent, 32> recent{};
    std::map<std::string_view, unsigned, std::less<>> takes;
    std::size_t next_recent = 0;
    std::uint64_t clock = 0, mix_sequence = 0;
    AudioStats stats;
    bool capturing = false, was_muted = false;
    std::vector<std::int16_t> pcm;
    std::vector<Trace> trace;

    Impl(const std::filesystem::path &assets, const Catalog *catalog, std::shared_ptr<const AudioBank> prepared,
         const std::filesystem::path &soundscape)
        : content(catalog ? catalog->audio_content : nullptr),
          bank(prepared ? std::move(prepared) : std::make_shared<const AudioBank>(
                   load_audio_bank(assets, catalog ? "" : "menu-"))),
          score(soundscape.empty() ? assets : soundscape,
                content ? std::shared_ptr<const MusicLibrary>(content, &content->score) : nullptr) {
        for (const auto &[id, clip] : *bank)
            clips.emplace(id, &clip);
        if (content) {
            session_clips = synthesize_audio_bank(content->bank, bank.get());
            for (const auto &[id, clip] : session_clips) clips.insert_or_assign(id, &clip);
        } else if (!soundscape.empty()) {
            session_clips = load_audio_bank(soundscape);
            for (const auto &[id, clip] : session_clips)
                if (!clips.emplace(id, &clip).second || (catalog && catalog->sounds.contains(id)))
                    throw std::runtime_error("Duplicate session audio cue " + id);
        }
        stats.music = score.stats();
        unsigned seed = 811;
        if (catalog)
            for (const auto &[id, recipe] : catalog->sounds) {
                auto samples = synthesize(recipe, seed++);
                auto clip = clips.find(id);
                if (clip == clips.end() || (content && content->legacy_overrides.contains(id))) {
                    const auto &legacy = *legacy_clips.emplace(id, AudioClip{std::move(samples)}).first;
                    clip = clips.insert_or_assign(legacy.first, &legacy.second).first;
                }
                if (!content || !content->layered_overrides.contains(id))
                    legacy_priority.emplace(clip->first, recipe.priority);
            }
        for (const auto &[id, clip] : clips) {
            if (clip->rate_spread > 0 && !clip->loop)
                takes.emplace(id, 0);
            stats.cached_bytes += clip->samples.size() * sizeof(float);
        }
        stats.cues = static_cast<unsigned>(clips.size());
        voices.reserve(voice_limit);
        pending.reserve(request_limit);
    }
    ~Impl() {
        if (stream)
            SDL_DestroyAudioStream(stream);
    }
    void queue(AudioRequest request) {
        if ((!stats.device && !capturing) || request.cue.empty())
            return;
        const auto found = clips.find(request.cue);
        if (found == clips.end())
            return;
        request.cue = found->first;
        const auto defaults = audio_policy(content.get(), request.cue);
        request.delay += defaults.delay;
        if (request.audience == AudioAudience::Automatic) request.audience = defaults.audience;
        if (!request.minimum_distance) request.minimum_distance = defaults.minimum_distance;
        if (!request.range)
            request.range = defaults.range;
        if (!request.priority)
            request.priority = defaults.priority;
        if (const auto legacy = legacy_priority.find(request.cue); legacy != legacy_priority.end()) {
            request.priority = static_cast<float>(legacy->second);
            request.range = 150;
        }
        if (pending.size() == request_limit) {
            const auto lowest = std::min_element(pending.begin(), pending.end(), [](auto &a, auto &b) {
                return a.request.priority < b.request.priority;
            });
            ++stats.dropped;
            if (lowest->request.priority >= request.priority)
                return;
            pending.erase(lowest);
        }
        pending.push_back({request, found->second, clock + static_cast<std::uint64_t>(request.delay * audio_rate)});
    }
    bool add_voice(Voice voice) {
        if (voices.size() == voice_limit) {
            const auto low = std::min_element(voices.begin(), voices.end(), [](const auto &a, const auto &b) {
                if (a.reserved != b.reserved)
                    return !a.reserved;
                return a.rank < b.rank;
            });
            if (low->reserved || (!voice.reserved && low->rank >= voice.rank)) {
                ++stats.dropped;
                return false;
            }
            voices.erase(low);
            ++stats.dropped;
        }
        voices.push_back(std::move(voice));
        ++stats.played;
        stats.peak_voices = std::max(stats.peak_voices, static_cast<unsigned>(voices.size()));
        return true;
    }
    static double rank(float priority, double distance) { return priority * 2 - distance / 18; }
    void start_requests(const h3::Space *space, const Camera &listener) {
        const double merge = space ? space->distance_limit(2.3) : 0;
        for (const auto &queued : pending) {
            if (queued.due > clock)
                continue;
            const auto &r = queued.request;
            const bool local = r.audience == AudioAudience::Listener ||
                (r.audience == AudioAudience::Automatic && queued.clip->placement == AudioPlacement::Listener &&
                 (!space || !space->valid(r.point)));
            const auto p = local ? listener.position : r.point;
            if (space ? !space->valid(p) : !local)
                continue;
            const double distance = local ? 0 : space->dist(listener.position, p);
            if (distance > r.range || distance < r.minimum_distance)
                continue;
            if (!local && distance > 2.5 && std::any_of(recent.begin(), recent.end(), [&](const auto &old) {
                    return old.cue == r.cue && old.at && clock + 1 - old.at < audio_rate * .034 &&
                           space->distance_key(old.point, p) < merge;
                })) {
                ++stats.dropped;
                continue;
            }
            const double start = r.offset * audio_rate;
            const double end = std::min<double>(queued.clip->samples.size(),
                                                 r.duration > 0 ? start + r.duration * audio_rate :
                                                                  queued.clip->samples.size());
            if (start >= end)
                continue;
            Voice voice{r.cue, queued.clip, p, 0, start, start, end, r.rate, rank(r.priority, distance)};
            voice.gain = r.gain;
            voice.range = r.range;
            voice.priority = r.priority;
            voice.ambience = r.ambience;
            voice.centered = local;
            if (add_voice(voice)) {
                // Vary only complete, admitted one-shots. Explicit rate,
                // slices, emitter loops and the first take stay exact.
                if (queued.clip->rate_spread > 0 && r.rate == 1 && r.offset == 0 && r.duration == 0 &&
                    !queued.clip->loop) {
                    constexpr std::array deviations{0.f, -.91f, .43f, -.34f, .98f, -.62f, .19f, .72f, -.48f};
                    auto &take = takes.at(r.cue);
                    voices.back().rate += deviations[take++ % deviations.size()] * queued.clip->rate_spread;
                }
                recent[next_recent++ % recent.size()] = {r.cue, clock + 1, p};
            }
        }
        std::erase_if(pending, [&](const auto &r) { return r.due <= clock; });
    }
    void sources(const h3::Space &space, const Camera &listener, std::span<const AudioEmitter> emitters) {
        for (auto &voice : voices)
            if (voice.source) {
                voice.live = false;
                voice.reserved = false;
            }
        std::size_t admitted = 0;
        for (const auto &source : emitters) {
            const auto clip = clips.find(source.cue);
            if (clip == clips.end())
                continue;
            const double distance = source.centered ? 0 : space.dist(listener.position, source.point);
            if (distance > source.range)
                continue;
            const bool reserved = admitted++ < reserved_sources;
            auto found = std::find_if(voices.begin(), voices.end(), [&](const auto &v) {
                return v.source == source.source && v.cue == source.cue;
            });
            if (found == voices.end()) {
                Voice voice{clip->first, clip->second, source.point, source.source, 0, 0,
                            static_cast<double>(clip->second->samples.size()), source.rate,
                            rank(source.priority, distance)};
                if (clip->second->loop) {
                    // A returning loop joins at the current mix time. This
                    // avoids replaying the same fragment after voice eviction.
                    const auto hash = source.source * 11400714819323198485ull;
                    const auto phase = static_cast<double>((hash >> 20) % clip->second->samples.size());
                    voice.cursor = std::fmod(phase + static_cast<double>(clock) * source.rate, voice.end);
                }
                voice.gain = source.gain;
                voice.range = source.range;
                voice.priority = source.priority;
                voice.ambience = source.ambience;
                voice.centered = source.centered;
                voice.reserved = reserved;
                add_voice(voice);
            } else {
                found->point = source.point;
                found->gain = source.gain;
                found->rate = source.rate;
                found->range = source.range;
                found->priority = source.priority;
                found->ambience = source.ambience;
                found->centered = source.centered;
                found->rank = rank(source.priority, distance);
                found->live = true;
                found->reserved = reserved;
            }
        }
    }
    SpatialCue locate(Voice &voice, const World &world, const Camera &listener) {
        if (voice.centered)
            return centered();
        const auto &space = world.terrain().space();
        const double distance = space.dist(listener.position, voice.point);
        voice.rank = rank(voice.priority, distance) - (voice.live ? 0 : 5);
        if (clock >= voice.next_occlusion) {
            voice.next_occlusion = clock + audio_rate / 8;
            if (distance > 1.5 && distance < 65) {
                const auto geometry = world.geometry_revision();
                const double tolerance = space.distance_limit(.2);
                if (voice.occlusion_geometry != geometry || clock - voice.occlusion_at >= audio_rate / 2 ||
                    space.distance_key(listener.position, voice.occlusion_eye) > tolerance ||
                    space.distance_key(voice.point, voice.occlusion_point) > tolerance) {
                    const auto end = space.interpolate(listener.position, voice.point, 1 - std::min(.18, .45 / distance));
                    voice.blocked = world.visible_at(listener.position, end) ? 0 : 1;
                    voice.occlusion_geometry = geometry;
                    voice.occlusion_at = clock;
                    voice.occlusion_eye = listener.position;
                    voice.occlusion_point = voice.point;
                }
            } else {
                voice.blocked = 0;
                voice.occlusion_geometry = 0;
            }
        }
        return spatial_cue(space, listener, voice.point, voice.range, voice.blocked);
    }
    static float sample(const Voice &voice, double index) {
        const auto &data = voice.clip->samples;
        const bool wrap = voice.source && voice.clip->loop;
        if (wrap && index < 0)
            index += data.size();
        if (index < voice.start || index >= voice.end)
            return 0;
        const auto i = static_cast<std::size_t>(index);
        const auto next = i + 1 < data.size() ? i + 1 : wrap ? 0 : i;
        return std::lerp(data[i], data[next], static_cast<float>(index - i));
    }
    void mix_voice(Voice &voice, std::span<float> out, const SpatialCue &target, float volume) {
        const auto frames = out.size() / 2;
        const bool loop = voice.source && voice.clip->loop;
        const float aim = voice.live ? voice.gain * volume : 0;
        const float smoothing = voice.live ? .0055f : .0024f;
        for (std::size_t i = 0; i < frames; ++i) {
            if (!loop && voice.cursor >= voice.end + head_delay_samples + 16) {
                voice.finished = true;
                break;
            }
            voice.level += smoothing * (aim - voice.level);
            const double blend = (i + 1.) / frames;
            const float tail = loop ? 1.f : static_cast<float>(
                std::clamp((voice.end + head_delay_samples - voice.cursor) / (audio_rate * .012), 0., 1.));
            for (unsigned ear = 0; ear < 2; ++ear) {
                const double delay = std::lerp(voice.spatial.delay[ear], target.delay[ear], blend);
                const float dry = sample(voice, voice.cursor - delay);
                voice.low[ear] += (dry - voice.low[ear]) *
                    static_cast<float>(std::lerp(voice.spatial.filter[ear], target.filter[ear], blend));
                out[i * 2 + ear] += voice.low[ear] * voice.level * tail *
                    static_cast<float>(std::lerp(voice.spatial.gain[ear], target.gain[ear], blend));
            }
            voice.cursor += voice.rate;
            if (loop && voice.cursor >= voice.end)
                voice.cursor -= voice.end;
        }
        voice.spatial = target;
    }
};

Audio::Audio(const std::filesystem::path &assets) : Audio(assets, nullptr, {}, {}) {}
Audio::Audio(const Catalog &catalog, const std::filesystem::path &assets, std::shared_ptr<const AudioBank> bank,
             const std::filesystem::path &soundscape)
    : Audio(assets, &catalog, std::move(bank), soundscape) {}
Audio::Audio(const std::filesystem::path &assets, const Catalog *catalog, std::shared_ptr<const AudioBank> bank,
             const std::filesystem::path &soundscape)
    : impl_(std::make_unique<Impl>(assets, catalog, std::move(bank), soundscape)) {
    auto &a = *impl_;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, audio_rate};
    auto open = [&]() {
        a.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        return a.stream && SDL_ResumeAudioStreamDevice(a.stream);
    };
    a.stats.device = open();
#ifdef _WIN32
    if (!a.stats.device && !SDL_getenv("SDL_AUDIO_DRIVER")) {
        if (a.stream) {
            SDL_DestroyAudioStream(a.stream);
            a.stream = nullptr;
        }
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "directsound");
        if (SDL_InitSubSystem(SDL_INIT_AUDIO))
            a.stats.device = open();
    }
#endif
    if (a.stats.device) {
        const char *driver = SDL_GetCurrentAudioDriver();
        a.stats.driver = driver ? driver : "unknown";
    } else
        a.stats.error = SDL_GetError();
}
Audio::~Audio() = default;
void Audio::emit(AudioRequest request) { impl_->queue(request); }
void Audio::phase(std::string_view value) { impl_->phase = value; }
void Audio::emit_bound(std::string_view id, h3::Vec point, bool alternate, bool own_team, float gain, float rate) {
    const auto *binding = audio_binding(impl_->content.get(), id);
    if (!binding || (binding->own_team_only && !own_team)) return;
    if (!binding->phase.empty()) phase(binding->phase);
    const auto &b = *binding;
    emit({alternate && !b.alternate.empty() ? b.alternate : b.cue, point, b.gain * gain, b.delay,
          b.offset, b.duration, b.range, b.priority, b.rate * rate, b.ambience, b.audience});
}
void Audio::emit_mode(std::string_view mode, std::size_t event, h3::Vec point, bool alternate, bool own_team) {
    emit_bound(std::string(mode) + ":notice:" + std::to_string(event), point, alternate, own_team);
}
std::optional<AudioEmitter> Audio::bound_emitter(std::string_view id, h3::Vec point, std::uint64_t source,
                                               float gain, float rate) const {
    const auto *b = audio_binding(impl_->content.get(), id);
    if (!b || b->cue.empty()) return {};
    const auto policy = audio_policy(impl_->content.get(), b->cue);
    const auto audience = b->audience == AudioAudience::Automatic ? policy.audience : b->audience;
    return AudioEmitter{b->cue, point, source, b->gain * gain, b->range ? b->range : policy.range,
                        b->priority ? b->priority : policy.priority, b->rate * rate, b->ambience,
                        audience == AudioAudience::Listener};
}
void Audio::events(std::span<const BattleEvent> events) {
    for (const auto &event : events) {
        const auto cue = impl_->clips.contains(event.cue) ? event.cue : std::string_view(event.sound);
        emit({cue, event.position});
        if (impl_->content) {
            const auto found = impl_->content->feedback.find(static_cast<int>(event.kind));
            if (found != impl_->content->feedback.end())
                for (const auto &binding : found->second) emit_bound(binding, event.position);
        }
    }
}
void Audio::sounds(std::span<const WorldSound> sounds) {
    for (const auto &event : sounds)
        emit({event.cue, event.position, event.gain, event.delay, event.offset, event.duration});
}
void Audio::clear_world() {
    auto &a = *impl_;
    a.voices.clear();
    a.pending.clear();
    a.recent = {};
    for (auto &[id, take] : a.takes) {
        (void)id;
        take = 0;
    }
    a.stats.active_sources = a.stats.voices = 0;
    if (a.stream)
        SDL_ClearAudioStream(a.stream);
}
void Audio::suspend(bool suspended) {
    auto &a = *impl_;
    if (suspended) {
        if (a.stats.device)
            SDL_PauseAudioStreamDevice(a.stream);
        clear_world();
    } else if (a.stats.device) {
        SDL_ResumeAudioStreamDevice(a.stream);
    }
}
void Audio::capture(bool enabled) {
    impl_->capturing = enabled;
}
void Audio::pump(const World &world, const Camera &listener, std::span<const AudioEmitter> emitters,
                 unsigned fixed_frames) {
    pump(world.terrain().recipe().id, &world, listener, emitters, fixed_frames);
}
void Audio::pump_title(unsigned fixed_frames) {
    pump(title_music_playlist, nullptr, {}, {}, fixed_frames);
}
void Audio::pump(std::string_view playlist, const World *world, const Camera &listener,
                 std::span<const AudioEmitter> emitters, unsigned fixed_frames) {
    auto &a = *impl_;
    if (!a.stats.device && !a.capturing)
        return;
    a.score.select(music_playlist(a.content.get(), playlist, a.phase));
    if (muted && !a.was_muted)
        clear_world();
    a.was_muted = muted;
    if (muted)
        a.pending.clear();
    const int queued = a.stats.device ? SDL_GetAudioStreamQueued(a.stream) : 0;
    if (queued < 0)
        a.stats.error = SDL_GetError();
    constexpr int frame_bytes = 2 * sizeof(float);
    int missing = fixed_frames ? static_cast<int>(fixed_frames) :
                                std::max(0, static_cast<int>(queue_frames) - std::max(0, queued) / frame_bytes);
    if (!missing)
        return;
    const auto *space = world ? &world->terrain().space() : nullptr;
    if (space && !muted)
        a.sources(*space, listener, emitters);
    bool first = true;
    ++a.mix_sequence;
    for (; missing > 0;) {
        const auto frames = std::min(missing, static_cast<int>(block_frames));
        std::array<float, block_frames * 2> mix{};
        const std::span<float> out(mix.data(), frames * 2);
        a.start_requests(space, listener);
        for (auto &voice : a.voices) {
            if (voice.finished)
                continue;
            if (voice.located_at != a.mix_sequence) {
                voice.target = world ? a.locate(voice, *world, listener) : centered();
                voice.located_at = a.mix_sequence;
            }
            const auto &target = voice.target;
            const bool started = !voice.initialized;
            if (started) {
                voice.initialized = true;
                voice.spatial = target;
                if (!voice.source)
                    voice.level = (voice.ambience ? ambience : effects) * voice.gain;
            }
            if (a.capturing && a.trace.size() < 24000 && (started || (first && voice.source && voice.live))) {
                a.trace.push_back({voice.cue, a.clock, world ? world->stats().ticks : 0, voice.source, voice.point,
                                   listener.position, listener.right, listener.up, target.gain,
                                   !space || voice.centered ? 0 : space->dist(listener.position, voice.point), voice.blocked,
                                   voice.centered, voice.range, voice.priority, voice.gain, voice.rate});
            }
            a.mix_voice(voice, out, target, voice.ambience ? ambience : effects);
        }
        std::erase_if(a.voices, [](const auto &voice) {
            return (!voice.source && voice.finished) || (!voice.live && (voice.finished || voice.level < .0001f));
        });
        a.score.mix(out, muted ? 0.f : music);
        for (auto &x : out)
            x = muted ? 0.f : std::tanh(x * master);
        if (a.capturing && a.pcm.size() + out.size() <= 2 * capture_frames)
            for (const auto x : out)
                a.pcm.push_back(static_cast<std::int16_t>(std::lround(x * 32767)));
        if (a.stats.device && queued >= 0 && queued < audio_rate * frame_bytes / 5 &&
            !SDL_PutAudioStreamData(a.stream, out.data(), static_cast<int>(out.size_bytes())))
            a.stats.error = SDL_GetError();
        a.clock += frames;
        a.stats.samples += frames;
        missing -= frames;
        first = false;
    }
    a.stats.voices = static_cast<unsigned>(a.voices.size());
    a.stats.music = a.score.stats();
    a.stats.active_sources = static_cast<unsigned>(std::count_if(a.voices.begin(), a.voices.end(),
        [](const auto &voice) { return voice.source && voice.live && !voice.finished; }));
}
void Audio::write_capture(const std::filesystem::path &directory) const {
    const auto &a = *impl_;
    if (!a.capturing)
        return;
    write_pcm16_wave(directory / "mixed-audio.wav", a.pcm, 2);
    if (std::any_of(a.trace.begin(), a.trace.end(), [](const auto &row) { return row.cue == "arrow-hit-plate"; })) {
        std::vector<std::int16_t> clip;
        for (const auto x : a.clips.at("arrow-hit-plate")->samples)
            clip.push_back(static_cast<std::int16_t>(std::lround(x * 32767)));
        write_pcm16_wave(directory / "arrow-hits-plate.wav", clip, 1);
    }
    nlohmann::json rows = nlohmann::json::array();
    for (const auto &event : a.trace)
        rows.push_back({{"cue", event.cue}, {"frame", event.frame}, {"tick", event.tick}, {"source", event.source},
                        {"point", vector_json(event.point)}, {"listener", vector_json(event.listener)},
                        {"right", vector_json(event.right)}, {"up", vector_json(event.up)}, {"gain", event.gain},
                        {"distance", event.distance}, {"occlusion", event.blocked}, {"centered", event.centered},
                        {"range", event.range}, {"priority", event.priority}, {"authored_gain", event.authored_gain},
                        {"rate", event.rate}});
    std::ofstream out(directory / "audio-emitters.json");
    const auto &score = a.stats.music;
    out << nlohmann::json{
        {"sample_rate", audio_rate}, {"records", std::move(rows)}, {"driver", a.stats.driver}, {"phase", a.phase},
        {"music", {{"track", score.track}, {"title", score.title}, {"tracks", score.tracks},
                   {"period_frames", score.period_frames}, {"position_frames", score.position_frames},
                   {"rendered_frames", score.rendered_frames}, {"changes", score.changes}, {"error", score.error},
                   {"playlist", score.playlist}}}
    }.dump(2) << '\n';
    if (!out)
        throw std::runtime_error("Audio emitter trace write failed");
}
const AudioStats &Audio::stats() const { return impl_->stats; }
} // namespace curved
