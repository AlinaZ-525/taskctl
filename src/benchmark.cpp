#include <iostream>
#include <chrono>
#include <random>
#include <string>
#include <vector>
#include <cstdio>
#include "JobCore.h"

int main() {
    const int N = 100000;
    std::remove("benchmark_data.json");
    JobCore fresh("benchmark_data.json");
    fresh.disable_save();

    std::mt19937 rng(42);
    std::uniform_int_distribution<int> prio_dist(0, 100);

    auto start = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < N; ++i) {
        fresh.create_job("bench", prio_dist(rng), "payload_" + std::to_string(i));
    }
    auto end = std::chrono::high_resolution_clock::now();
    auto add_ms = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();

    std::vector<std::string> ids;
    for (size_t i = 0; i < fresh.get_all_jobs().size(); ++i) {
        ids.push_back(fresh.get_all_jobs().get(i)->id);
    }
    start = std::chrono::high_resolution_clock::now();
    for (const auto& id : ids) fresh.get_job(id);
    end = std::chrono::high_resolution_clock::now();
    auto get_ms = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();

    start = std::chrono::high_resolution_clock::now();
    for (int i = 0; i < N; ++i) fresh.start_next();
    end = std::chrono::high_resolution_clock::now();
    auto extract_ms = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();

    std::cout << "=== Benchmark Results ===\n";
    std::cout << "Tasks: " << N << "\n";
    std::cout << "Add time: " << add_ms << " ms\n";
    std::cout << "Get time: " << get_ms << " ms\n";
    std::cout << "Extract time: " << extract_ms << " ms\n";
    std::cout << "HashTable resizes: " << fresh.get_index().get_resize_count() << "\n";
    std::cout << "Max load factor: " << fresh.get_index().get_max_load_factor() << "\n";
    return 0;
}
