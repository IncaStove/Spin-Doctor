// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

using UltimateFiles = std::map<std::string, std::vector<unsigned char>>;

bool hasIso9660Volume(const std::filesystem::path& path);
UltimateFiles readUltimateDisc(const std::filesystem::path& path);
