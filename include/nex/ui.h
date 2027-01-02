#pragma once
#include <filesystem>
#include <string>

namespace nex {
int generateUI(const std::filesystem::path &kit, const std::string &source,
               const std::filesystem::path &output, bool report);
}
