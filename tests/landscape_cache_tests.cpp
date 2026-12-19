#include "world/landscape_data.hpp"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <new>
#include <stdexcept>
#include <thread>

namespace {
thread_local bool count_allocations = false;
thread_local std::size_t allocations = 0;
void check(bool okay, const char *message) {
    if (!okay) throw std::runtime_error(message);
}
const int &cached(std::string_view id, int value) {
    return curved::landscape_cached(id, [=] { return value; });
}
}

void *operator new(std::size_t size) {
    if (count_allocations) ++allocations;
    if (auto *memory = std::malloc(size ? size : 1)) return memory;
    throw std::bad_alloc();
}
void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }

int main() {
    try {
        using namespace curved;
        constexpr std::string_view key = "landscape/cache-test/long-hot-loop-identity";
        auto first = std::make_shared<LandscapeContent>();
        auto second = std::make_shared<LandscapeContent>();
        {
            LandscapeEvaluation scope(first);
            check(cached(key, 11) == 11, "First content cache was not initialized");
            check(cached("landscape/cache-test/another-identity", 23) == 23,
                  "A shared evaluator confused two cache identities");
            check(cached(key, 99) == 11, "Warm lookup rebuilt immutable content");
            {
                LandscapeEvaluation nested(second);
                check(cached(key, 37) == 37, "Nested content reused another catalog's cache");
            }
            check(cached(key, 99) == 11, "Nested evaluation did not restore the first cache");
            const auto &other_type = landscape_cached(key, [] { return std::string("typed"); });
            check(other_type == "typed", "Cache confused values of different native types");

            const auto start = std::chrono::steady_clock::now();
            allocations = 0;
            count_allocations = true;
            std::size_t sum = 0;
            for (unsigned i = 0; i < 1000000; ++i) sum += cached(key, 99);
            count_allocations = false;
            const auto elapsed = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - start).count();
            std::cout << "One million warm landscape lookups: " << elapsed << " ms, "
                      << allocations << " allocations\n";
            check(sum == 11000000, "Warm lookup returned unstable data");
            check(allocations == 0, "Warm landscape lookups allocate in the terrain sampling loop");
        }
        std::atomic<bool> isolated = true;
        const auto run = [&](const auto &content, int value) {
            LandscapeEvaluation scope(content);
            for (unsigned i = 0; i < 10000; ++i)
                if (cached(key, value) != value) isolated = false;
        };
        std::thread a(run, first, 11), b(run, second, 37);
        a.join(); b.join();
        check(isolated, "Concurrent landscape evaluations crossed content boundaries");
        std::weak_ptr<const LandscapeContent> lifetime = first;
        first.reset();
        check(lifetime.expired(), "Lookup memoization retained a retired catalog");
        // Allocators may reuse a retired catalog's address while its weak
        // control block survives in a thread-local memo.
        alignas(LandscapeContent) std::byte storage[sizeof(LandscapeContent)];
        for (const int value : {41, 73}) {
            auto reused = std::shared_ptr<LandscapeContent>(new (storage) LandscapeContent,
                [](LandscapeContent *content) { std::destroy_at(content); });
            LandscapeEvaluation scope(reused);
            check(cached(key, value) == value, "A reused catalog address returned retired data");
        }
        {
            LandscapeEvaluation scope(second);
            check(cached(key, 99) == 37, "Retiring another catalog invalidated live content");
        }
        std::cout << "Landscape cache identity, nesting, concurrency and lifetime checks passed\n";
    } catch (const std::exception &error) {
        count_allocations = false;
        std::cerr << error.what() << '\n';
        return 1;
    }
}
