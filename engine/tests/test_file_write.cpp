// Atomic file writes (engine/frontend/src/file_write.hpp).
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "file_write.hpp"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

namespace {

std::string read_all(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

void test_write_and_overwrite() {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "ntr_test_file_write";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);

    const std::filesystem::path target = dir / "sub" / "save.bin";
    const std::vector<uint8_t> first = {1, 2, 3, 4, 5};
    CHECK(ntr::write_file_atomic(target, first));
    CHECK(std::filesystem::exists(target));
    CHECK(!std::filesystem::exists(target.string() + ".tmp"));
    CHECK(std::filesystem::file_size(target) == 5);

    const std::string second = "hello=world\n";
    CHECK(ntr::write_file_atomic(target, second));
    CHECK(read_all(target) == second);
    CHECK(!std::filesystem::exists(target.string() + ".tmp"));

    // Empty write is valid and leaves no .tmp behind.
    CHECK(ntr::write_file_atomic(target, std::vector<uint8_t>{}));
    CHECK(std::filesystem::file_size(target) == 0);
    CHECK(!std::filesystem::exists(target.string() + ".tmp"));

    std::filesystem::remove_all(dir, ec);
}

}  // namespace

int main() {
    test_write_and_overwrite();
    std::printf("test_file_write: OK\n");
    return 0;
}
