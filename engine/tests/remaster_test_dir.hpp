#pragma once
// A temporary path of this run's own for a remaster test: the Suite's and each game's build have a copy of these tests,
// and with one shared name two copies running at once deleted each other's files.
#include <filesystem>
#include <random>
#include <string>

inline std::filesystem::path remaster_test_path(const std::string& name) {
    std::random_device rd;
    return std::filesystem::temp_directory_path() / (name + "-" + std::to_string(rd()) + "-" + std::to_string(rd()));
}
