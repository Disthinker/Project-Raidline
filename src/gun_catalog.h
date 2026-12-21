#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gun39 {
bool isExpansion(std::string_view itemId);
bool missingMount(std::string_view gunId,std::string_view partId,const std::vector<std::string>& ids);
struct Appearance {
    std::vector<std::string> layers;
    bool valid{};
    std::vector<std::string> keys;
};
Appearance resolve(std::string_view gunId,const std::vector<std::string>& partIds);
std::vector<std::pair<std::string,std::string>> conflicts(std::string_view gunId,const std::vector<std::string>& partIds);
}
