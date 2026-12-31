#pragma once

#include <string>
#include <vector>

namespace ntr {
// Windows main() supplies the local code page, but the launchers use UTF-8.
std::vector<std::string> win_utf8_args(int argc, char** argv);
}
