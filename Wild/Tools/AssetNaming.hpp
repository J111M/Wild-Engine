#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace Wild
{
    // True for empty and exporter generated names such as "Object_4", "Node.012" or "mesh"
    bool IsGenericName(std::string_view name);

    // Readable name for an asset file, uses the folder when the file name is generic ("dragon/scene.gltf" -> "dragon")
    std::string AssetDisplayName(const std::filesystem::path& path);
} // namespace Wild
