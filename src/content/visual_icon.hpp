#pragma once
#include <map>
#include <string>
#include <string_view>
namespace curved {
std::map<std::string, std::string, std::less<>> prepare_icon_book(std::string_view source, std::string_view frame);
}
