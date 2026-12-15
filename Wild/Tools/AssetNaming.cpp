#include "Tools/AssetNaming.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace Wild
{
    namespace
    {
        // Words exporters and DCC tools use when the artist never named something
        constexpr std::string_view kGenericWords[] = {
            "node", "object", "obj", "mesh", "geometry", "geo", "primitive", "prim", "polygon", "poly", "root", "rootnode",
            "scenerootnode", "gltf", "glb", "fbx", "dae", "blend", "gles", "cleaner", "materialmerger", "sketchfab", "model",
            "scene", "default", "group", "untitled", "unnamed", "noname", "empty", "material", "materials", "mat", "shape",
            "transform", "armature", "lambert", "standardsurface", "none", "name", "new",
        };

        // Folder names that carry no information about the asset
        constexpr std::string_view kTechnicalFolders[] = {
            "gltf", "gltf-embedded", "gltf-binary", "gltf-separate", "glb", "source", "sources", "src", "export", "exports",
            "models", "model", "assets", "asset", "meshes", "mesh", "scenes", "scene", "data", "files", "output",
        };

        char Lower(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }

        // Bytes above ASCII are part of a UTF-8 letter
        bool IsSeparator(char c)
        {
            const auto byte = static_cast<unsigned char>(c);
            return byte < 0x80 && !std::isalnum(byte);
        }

        bool IsHexHash(std::string_view token)
        {
            return token.size() >= 16 &&
                   std::all_of(token.begin(), token.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
        }

        bool IsGenericToken(std::string_view token)
        {
            if (IsHexHash(token)) return true;

            // Trailing digits are numbering ("object3"), a token of only digits is noise
            while (!token.empty() && std::isdigit(static_cast<unsigned char>(token.back()))) token.remove_suffix(1);
            if (token.empty()) return true;

            return std::find(std::begin(kGenericWords), std::end(kGenericWords), token) != std::end(kGenericWords);
        }

        bool IsTechnicalFolder(const std::string& folder)
        {
            if (IsGenericName(folder)) return true;

            std::string lower(folder);
            std::transform(lower.begin(), lower.end(), lower.begin(), Lower);
            return std::find(std::begin(kTechnicalFolders), std::end(kTechnicalFolders), lower) != std::end(kTechnicalFolders);
        }
    } // namespace

    bool IsGenericName(std::string_view name)
    {
        std::string token;
        size_t i = 0;
        while (i <= name.size())
        {
            if (i == name.size() || IsSeparator(name[i]))
            {
                if (!token.empty())
                {
                    if (!IsGenericToken(token)) return false;
                    token.clear();
                }
            }
            else token.push_back(Lower(name[i]));
            ++i;
        }
        return true;
    }

    std::string AssetDisplayName(const std::filesystem::path& path)
    {
        std::string stem = path.stem().string();
        if (!IsGenericName(stem)) return stem;

        // Walk up past generic stems and technical folders, the first real folder name wins
        std::filesystem::path folder = path.parent_path();
        while (!folder.empty() && folder.has_filename())
        {
            std::string name = folder.filename().string();
            if (!IsTechnicalFolder(name)) return name;
            folder = folder.parent_path();
        }
        return stem;
    }
} // namespace Wild
