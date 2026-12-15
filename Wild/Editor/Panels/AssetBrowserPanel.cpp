#include "Editor/Panels/AssetBrowserPanel.hpp"

#include "Core/Engine.hpp"
#include "Editor/EditorIcons.hpp"
#include "Editor/EditorWidgets.hpp"
#include "Renderer/Resources/Texture.hpp"
#include "Tools/Log.hpp"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <system_error>

namespace Wild
{
    namespace fs = std::filesystem;

    namespace
    {
        constexpr double RefreshInterval = 1.0;
        constexpr double SearchDelay = 0.25;
        constexpr size_t MaxEntries = 20000;
        constexpr size_t MaxChildFolders = 2000;
        constexpr size_t MaxSearchResults = 300;
        constexpr size_t MaxScanned = 50000;

        // Warm muted yellow, a type colour rather than an accent
        const ImVec4 FolderColor(0.86f, 0.70f, 0.36f, 1.0f);

        std::string ToUtf8(const fs::path& path)
        {
            auto u = path.generic_u8string();
            return std::string(u.begin(), u.end());
        }

        std::string FileNameUtf8(const fs::path& path)
        {
            auto u = path.filename().u8string();
            return std::string(u.begin(), u.end());
        }

        // Narrow ANSI form for APIs that take plain strings, falls back to utf8 when the path can't be converted
        std::string ToNarrow(const fs::path& path)
        {
            try
            {
                return path.generic_string();
            }
            catch (...)
            {
                return ToUtf8(path);
            }
        }

        fs::file_time_type LastChanged(const fs::path& folder)
        {
            std::error_code ec;
            return fs::last_write_time(folder, ec);
        }

        std::string Lower(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            return text;
        }

        std::string ExtensionLower(const fs::path& path)
        {
            auto u = path.extension().u8string();
            return Lower(std::string(u.begin(), u.end()));
        }

        bool IsInside(const fs::path& base, const fs::path& path)
        {
            fs::path rel = path.lexically_relative(base);
            return !rel.empty() && *rel.begin() != "..";
        }

        // One selectable row with an icon and clipped text
        bool DrawRow(const char* id, const char* icon, const char* fallback, const ImVec4& iconColor, const std::string& text, bool selected)
        {
            const float rowHeight = ImGui::GetFrameHeight();
            const ImVec2 start = ImGui::GetCursorScreenPos();
            const float width = ImGui::GetContentRegionAvail().x;

            const bool pressed = ImGui::Selectable(id, selected, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0.0f, rowHeight));

            ImDrawList* drawList = ImGui::GetWindowDrawList();
            const bool icons = EditorIconsLoaded();
            const float textY = start.y + (rowHeight - ImGui::GetTextLineHeight()) * 0.5f;
            const float iconX = start.x + 4.0f;
            const float textX = iconX + (icons ? ImGui::GetFontSize() * 1.3f : ImGui::CalcTextSize(fallback).x + 6.0f);

            drawList->AddText(ImVec2(iconX, textY), ImGui::GetColorU32(iconColor), icons ? icon : fallback);

            drawList->PushClipRect(ImVec2(textX, start.y), ImVec2(start.x + width - 2.0f, start.y + rowHeight), true);
            drawList->AddText(ImVec2(textX, textY), ImGui::GetColorU32(ImGuiCol_Text), text.c_str());
            drawList->PopClipRect();

            return pressed;
        }

        const char* IconFor(int kind)
        {
            switch (kind)
            {
            case 0: return WD_ICON_FOLDER;
            case 1: return WD_ICON_IMAGE;
            case 2:
            case 3: return WD_ICON_MODEL;
            default: return WD_ICON_FILE;
            }
        }

        const char* FallbackFor(int kind)
        {
            return kind == 0 ? "[D]" : "[F]";
        }
    } // namespace

    AssetBrowserPanel::AssetBrowserPanel()
    {
        std::error_code ec;
#ifdef ASSETS_SOURCE_DIR
        if (std::filesystem::exists(ASSETS_SOURCE_DIR, ec)) m_root = ASSETS_SOURCE_DIR;
        else
#endif
            m_root = std::filesystem::exists("Assets", ec) ? std::filesystem::path("Assets") : std::filesystem::current_path(ec);
        m_current = m_root;
        m_history.push_back(m_root);
    }

    void AssetBrowserPanel::OnRender()
    {
        m_thumbnailLoadsThisFrame = 0;

        UpdateCaches();

        DrawToolbar();
        DrawBreadcrumbs();
        DrawPendingImports();

        if (EditorWidgets::SearchField("##AssetSearch", m_search, sizeof(m_search), "Search assets..."))
        {
            m_searchDirty = true;
            m_searchEdited = ImGui::GetTime();
        }

        // A docked side column is too narrow for both panes, the list alone can still navigate
        const float availWidth = ImGui::GetContentRegionAvail().x;
        m_showTree = availWidth > ImGui::GetFontSize() * 26.0f;
        if (m_showTree)
        {
            if (ImGui::BeginChild("##FolderPane", ImVec2(std::floor(availWidth * 0.35f), 0.0f), ImGuiChildFlags_Borders)) DrawFolderPane();
            ImGui::EndChild();
            ImGui::SameLine();
        }

        // Navigation in the tree may have changed the folder this frame
        UpdateCaches();

        if (ImGui::BeginChild("##ContentPane", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) DrawContentPane();
        ImGui::EndChild();
    }

    void AssetBrowserPanel::AddDroppedFiles(const char** paths, int count)
    {
        for (int i = 0; i < count; i++)
        {
            m_pendingImports.emplace_back(paths[i]);
            WD_INFO("Dropped file: {}", paths[i]);
        }
    }

    AssetBrowserPanel::Item AssetBrowserPanel::MakeItem(const fs::path& path, bool isDirectory) const
    {
        Item item;
        item.path = path;
        item.name = FileNameUtf8(path);
        item.nameLower = Lower(item.name);
        item.display = item.name;
        item.key = ToUtf8(path);

        if (isDirectory) item.kind = Kind::Folder;
        else
        {
            const std::string ext = ExtensionLower(path);
            if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga") item.kind = Kind::Image;
            else if (ext == ".gltf" || ext == ".glb") item.kind = Kind::Model;
            else if (ext == ".prefab") item.kind = Kind::Prefab;
        }
        return item;
    }

    void AssetBrowserPanel::Navigate(const fs::path& path, bool record)
    {
        // Leaving a folder ends any search
        m_search[0] = '\0';
        m_searchDirty = true;

        if (path == m_current) return;

        if (record)
        {
            m_history.resize((size_t)m_historyIndex + 1);
            m_history.push_back(path);
            m_historyIndex++;
        }

        m_current = path;
        m_listingDirty = true;
        m_revealTree = true;
    }

    void AssetBrowserPanel::GoBack()
    {
        if (m_historyIndex <= 0) return;
        m_historyIndex--;
        Navigate(m_history[(size_t)m_historyIndex], false);
    }

    void AssetBrowserPanel::GoForward()
    {
        if (m_historyIndex + 1 >= (int)m_history.size()) return;
        m_historyIndex++;
        Navigate(m_history[(size_t)m_historyIndex], false);
    }

    void AssetBrowserPanel::GoUp()
    {
        if (m_current == m_root || !m_current.has_parent_path()) return;
        Navigate(m_current.parent_path());
    }

    void AssetBrowserPanel::Refresh()
    {
        m_listingDirty = true;
        m_searchDirty = true;
        m_treeCache.clear();
    }

    void AssetBrowserPanel::UpdateCaches()
    {
        if (ImGui::GetTime() - m_lastScan >= RefreshInterval)
        {
            m_lastScan = ImGui::GetTime();
            if (LastChanged(m_current) != m_currentChanged) m_listingDirty = true;
            for (auto it = m_treeCache.begin(); it != m_treeCache.end();)
                it = LastChanged(it->second.path) != it->second.changed ? m_treeCache.erase(it) : std::next(it);
        }

        if (m_listingDirty) ScanCurrentFolder();

        // Walks the disk, so it waits for a pause in typing
        if (m_searchDirty && (m_search[0] == '\0' || ImGui::GetTime() - m_searchEdited >= SearchDelay)) RunSearch();
    }

    void AssetBrowserPanel::ScanCurrentFolder()
    {
        m_listingDirty = false;
        m_lastScan = ImGui::GetTime();
        m_entries.clear();
        m_listingError.clear();

        std::error_code ec;

        // The folder may have been deleted on disk, step up to the nearest one that still exists
        while (!fs::is_directory(m_current, ec))
        {
            ec.clear();
            if (m_current == m_root || !m_current.has_parent_path() || m_current.parent_path() == m_current)
            {
                m_listingError = "Folder not found";
                return;
            }
            m_current = m_current.parent_path();
            m_revealTree = true;
            m_searchDirty = true;
        }

        m_currentChanged = LastChanged(m_current);
        fs::directory_iterator it(m_current, fs::directory_options::skip_permission_denied, ec);
        const fs::directory_iterator end;
        if (ec)
        {
            m_listingError = "Cannot read folder: " + ec.message();
            return;
        }

        for (; !ec && it != end; it.increment(ec))
        {
            std::error_code entryEc;
            const bool isDirectory = it->is_directory(entryEc);
            m_entries.push_back(MakeItem(it->path(), isDirectory));
            if (m_entries.size() >= MaxEntries) break;
        }

        std::sort(m_entries.begin(), m_entries.end(), [](const Item& a, const Item& b) {
            const bool aFolder = a.kind == Kind::Folder;
            const bool bFolder = b.kind == Kind::Folder;
            if (aFolder != bFolder) return aFolder;
            return a.nameLower < b.nameLower;
        });
    }

    void AssetBrowserPanel::RunSearch()
    {
        m_searchDirty = false;
        m_searchResults.clear();
        m_folderMatches.clear();
        m_searchTruncated = false;
        if (m_search[0] == '\0') return;

        std::error_code ec;

        // Files below the current folder
        {
            fs::recursive_directory_iterator it(m_current, fs::directory_options::skip_permission_denied, ec);
            const fs::recursive_directory_iterator end;
            size_t visited = 0;
            for (; !ec && it != end && visited < MaxScanned; it.increment(ec), visited++)
            {
                std::error_code entryEc;
                if (it->is_directory(entryEc)) continue;

                if (!EditorWidgets::ContainsText(FileNameUtf8(it->path()).c_str(), m_search)) continue;

                Item item = MakeItem(it->path(), false);
                item.display = ToUtf8(it->path().lexically_relative(m_current));
                m_searchResults.push_back(std::move(item));
                if (m_searchResults.size() >= MaxSearchResults)
                {
                    m_searchTruncated = true;
                    break;
                }
            }
        }

        // Folders anywhere below the root, for the tree column
        {
            ec.clear();
            fs::recursive_directory_iterator it(m_root, fs::directory_options::skip_permission_denied, ec);
            const fs::recursive_directory_iterator end;
            size_t visited = 0;
            for (; !ec && it != end && visited < MaxScanned; it.increment(ec), visited++)
            {
                std::error_code entryEc;
                if (!it->is_directory(entryEc)) continue;

                if (!EditorWidgets::ContainsText(FileNameUtf8(it->path()).c_str(), m_search)) continue;

                Item item = MakeItem(it->path(), true);
                item.display = ToUtf8(it->path().lexically_relative(m_root));
                m_folderMatches.push_back(std::move(item));
                if (m_folderMatches.size() >= MaxSearchResults) break;
            }
        }

        auto byDisplay = [](const Item& a, const Item& b) { return Lower(a.display) < Lower(b.display); };
        std::sort(m_searchResults.begin(), m_searchResults.end(), byDisplay);
        std::sort(m_folderMatches.begin(), m_folderMatches.end(), byDisplay);
    }

    const std::vector<AssetBrowserPanel::FolderEntry>& AssetBrowserPanel::GetChildFolders(const fs::path& dir)
    {
        auto [cached, inserted] = m_treeCache.try_emplace(ToUtf8(dir));
        std::vector<FolderEntry>& folders = cached->second.children;
        if (!inserted) return folders;

        cached->second.path = dir;
        cached->second.changed = LastChanged(dir);
        std::error_code ec;
        fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
        const fs::directory_iterator end;
        for (; !ec && it != end; it.increment(ec))
        {
            std::error_code entryEc;
            if (!it->is_directory(entryEc)) continue;
            folders.push_back({it->path(), FileNameUtf8(it->path())});
            if (folders.size() >= MaxChildFolders) break;
        }

        std::sort(folders.begin(), folders.end(), [](const FolderEntry& a, const FolderEntry& b) { return Lower(a.name) < Lower(b.name); });
        return folders;
    }

    std::shared_ptr<Texture> AssetBrowserPanel::GetThumbnail(const Item& item)
    {
        const std::string key = ToNarrow(item.path);

        if (auto it = m_thumbnails.find(key); it != m_thumbnails.end()) return it->second;

        // One upload per frame keeps folder browsing from hitching
        if (m_thumbnailLoadsThisFrame >= 1) return nullptr;
        m_thumbnailLoadsThisFrame++;

        std::shared_ptr<Texture> texture;
        try
        {
            texture = engine.GetResourceSystems().m_textureResourceSystem->GetOrCreateResource(key, key, TextureType::TEXTURE_2D);
        }
        catch (...)
        {
        }
        m_thumbnails[key] = texture;
        return texture;
    }

    void AssetBrowserPanel::DrawToolbar()
    {
        const bool canBack = m_historyIndex > 0;
        const bool canForward = m_historyIndex + 1 < (int)m_history.size();
        const bool canUp = m_current != m_root;

        ImGui::BeginDisabled(!canBack);
        if (EditorWidgets::IconButton(WD_ICON_BACK, "<", "Back")) GoBack();
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 2.0f);

        ImGui::BeginDisabled(!canForward);
        if (EditorWidgets::IconButton(WD_ICON_FORWARD, ">", "Forward")) GoForward();
        ImGui::EndDisabled();
        ImGui::SameLine(0.0f, 2.0f);

        ImGui::BeginDisabled(!canUp);
        if (EditorWidgets::IconButton(WD_ICON_UP, "^", "Up one folder")) GoUp();
        ImGui::EndDisabled();

        const float rightWidth = ImGui::GetFrameHeight() * 2.0f + 2.0f;
        ImGui::SameLine();
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - rightWidth));

        if (EditorWidgets::IconButton(WD_ICON_REFRESH, "R", "Refresh")) Refresh();
        ImGui::SameLine(0.0f, 2.0f);
        if (EditorWidgets::IconButton(m_gridView ? WD_ICON_LIST : WD_ICON_GRID, m_gridView ? "L" : "G",
                                      m_gridView ? "Switch to list view" : "Switch to grid view"))
            m_gridView = !m_gridView;
    }

    void AssetBrowserPanel::DrawBreadcrumbs()
    {
        struct Crumb
        {
            std::string label;
            fs::path path;
        };

        std::vector<Crumb> crumbs;
        crumbs.push_back({"Assets", m_root});

        fs::path accumulated = m_root;
        const fs::path rel = m_current.lexically_relative(m_root);
        if (!rel.empty() && rel != ".")
        {
            for (const auto& part : rel)
            {
                if (part == "..")
                {
                    crumbs.resize(1);
                    break;
                }
                accumulated /= part;
                auto u = part.u8string();
                crumbs.push_back({std::string(u.begin(), u.end()), accumulated});
            }
        }

        const ImGuiStyle& style = ImGui::GetStyle();
        const bool icons = EditorIconsLoaded();
        const char* separator = icons ? WD_ICON_CHEVRON_RIGHT : ">";
        const float separatorWidth = ImGui::CalcTextSize(separator).x + 4.0f;
        const float ellipsisWidth = ImGui::CalcTextSize("...").x + style.FramePadding.x * 2.0f + separatorWidth;
        auto crumbWidth = [&](size_t i) { return ImGui::CalcTextSize(crumbs[i].label.c_str()).x + style.FramePadding.x * 2.0f; };

        // Show as many trailing crumbs as fit, the rest go into a popup behind "..."
        const float available = ImGui::GetContentRegionAvail().x;
        size_t first = crumbs.size() - 1;
        float used = crumbWidth(first);
        while (first > 0)
        {
            const float add = crumbWidth(first - 1) + separatorWidth;
            const float reserve = (first - 1 > 0) ? ellipsisWidth : 0.0f;
            if (used + add + reserve > available) break;
            used += add;
            first--;
        }

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        bool needSeparator = false;

        if (first > 0)
        {
            if (ImGui::SmallButton("...")) ImGui::OpenPopup("##HiddenCrumbs");
            needSeparator = true;

            if (ImGui::BeginPopup("##HiddenCrumbs"))
            {
                for (size_t i = 0; i < first; i++)
                {
                    ImGui::PushID((int)i);
                    if (ImGui::MenuItem(crumbs[i].label.c_str())) Navigate(crumbs[i].path);
                    ImGui::PopID();
                }
                ImGui::EndPopup();
            }
        }

        for (size_t i = first; i < crumbs.size(); i++)
        {
            if (needSeparator)
            {
                ImGui::SameLine(0.0f, 2.0f);
                ImGui::TextDisabled("%s", separator);
                ImGui::SameLine(0.0f, 2.0f);
            }
            needSeparator = true;

            ImGui::PushID((int)i);
            if (ImGui::SmallButton(crumbs[i].label.c_str())) Navigate(crumbs[i].path);
            ImGui::PopID();
        }

        ImGui::PopStyleColor();
    }

    void AssetBrowserPanel::DrawPendingImports()
    {
        if (m_pendingImports.empty()) return;

        if (EditorWidgets::SectionHeader("Pending Imports", ImGuiTreeNodeFlags_DefaultOpen))
        {
            for (const auto& path : m_pendingImports)
                ImGui::BulletText("%s", path.c_str());

            if (ImGui::Button("Import All"))
            {
                // TODO: import - route these into the resource systems
                WD_WARN("Asset import is not implemented yet ({} file(s) pending)", m_pendingImports.size());
            }
            ImGui::SameLine();
            if (ImGui::Button("Discard")) m_pendingImports.clear();
        }
    }

    void AssetBrowserPanel::DrawFolderPane()
    {
        if (m_search[0] == '\0') DrawTreeNode(m_root, "Assets");
        else if (m_folderMatches.empty()) ImGui::TextDisabled(m_searchDirty ? "Searching..." : "No folders match");
        else DrawFolderMatches();

        m_revealTree = false;
    }

    void AssetBrowserPanel::DrawFolderMatches()
    {
        const Item* clicked = nullptr;

        ImGuiListClipper clipper;
        clipper.Begin((int)m_folderMatches.size(), ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y);
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
            {
                const Item& item = m_folderMatches[(size_t)i];
                ImGui::PushID(i);
                if (DrawRow("##folder", WD_ICON_FOLDER, "[D]", FolderColor, item.display, item.path == m_current)) clicked = &item;
                if (ImGui::IsItemHovered()) ImGui::SetItemTooltip("%s", item.key.c_str());
                ImGui::PopID();
            }
        }

        if (clicked) Navigate(clicked->path);
    }

    void AssetBrowserPanel::DrawTreeNode(const fs::path& path, const std::string& label)
    {
        const std::vector<FolderEntry>& children = GetChildFolders(path);
        const std::string key = ToUtf8(path);

        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
        if (children.empty()) flags |= ImGuiTreeNodeFlags_Leaf;
        if (path == m_current) flags |= ImGuiTreeNodeFlags_Selected;
        if (path == m_root) flags |= ImGuiTreeNodeFlags_DefaultOpen;

        // Open the ancestors of a folder reached by other means
        if (m_revealTree && !children.empty() && (path == m_current || IsInside(path, m_current))) ImGui::SetNextItemOpen(true);

        ImGui::PushID(key.c_str());
        const bool open = ImGui::TreeNodeEx("##node", flags);

        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left) && !ImGui::IsItemToggledOpen()) Navigate(path);
        if (ImGui::IsItemHovered()) ImGui::SetItemTooltip("%s", key.c_str());

        // Icon and label are drawn by hand so the icon can carry its own colour
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const bool icons = EditorIconsLoaded();
        float x = min.x + ImGui::GetTreeNodeToLabelSpacing();
        const float y = min.y + (max.y - min.y - ImGui::GetTextLineHeight()) * 0.5f;
        drawList->PushClipRect(ImVec2(x, min.y), max, true);
        if (icons)
        {
            drawList->AddText(ImVec2(x, y), ImGui::GetColorU32(FolderColor), WD_ICON_FOLDER);
            x += ImGui::GetFontSize() * 1.3f;
        }
        drawList->AddText(ImVec2(x, y), ImGui::GetColorU32(ImGuiCol_Text), label.c_str());
        drawList->PopClipRect();

        if (open)
        {
            for (const FolderEntry& child : children)
                DrawTreeNode(child.path, child.name);
            ImGui::TreePop();
        }
        ImGui::PopID();
    }

    void AssetBrowserPanel::DrawContentPane()
    {
        const bool searching = m_search[0] != '\0';

        if (!searching && !m_listingError.empty())
        {
            ImGui::TextDisabled("%s", m_listingError.c_str());
            return;
        }

        const bool showFolders = searching && !m_showTree && !m_folderMatches.empty();
        if (showFolders) DrawFolderMatches();

        const std::vector<Item>& items = searching ? m_searchResults : m_entries;
        if (items.empty())
        {
            if (showFolders) return;
            if (searching && m_searchDirty) ImGui::TextDisabled("Searching...");
            else if (searching) ImGui::TextDisabled("No files match \"%s\"", m_search);
            else ImGui::TextDisabled("Folder is empty");
            return;
        }

        if (searching && m_searchTruncated) ImGui::TextDisabled("Showing the first %d results", (int)MaxSearchResults);

        if (m_gridView) DrawGridView(items);
        else DrawListView(items);
    }

    void AssetBrowserPanel::ItemInteraction(const Item& item)
    {
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) m_selected = item.key;

        const bool isPrefab = item.kind == Kind::Prefab;
        if ((item.kind == Kind::Model || isPrefab) && ImGui::BeginDragDropSource())
        {
            const std::string payloadPath = ToNarrow(item.path);
            const char* payloadType = isPrefab ? "WILD_PREFAB_ASSET" : "WILD_MODEL_ASSET";
            ImGui::SetDragDropPayload(payloadType, payloadPath.c_str(), payloadPath.size() + 1);

            if (EditorIconsLoaded())
            {
                ImGui::TextUnformatted(WD_ICON_MODEL);
                ImGui::SameLine();
            }
            ImGui::TextUnformatted(item.name.c_str());

            ImGui::EndDragDropSource();
        }

        if (ImGui::IsItemHovered())
        {
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                if (item.kind == Kind::Folder) Navigate(item.path);
                else if (m_search[0] != '\0' && item.path.has_parent_path()) Navigate(item.path.parent_path());
            }
            else ImGui::SetItemTooltip("%s", item.key.c_str());
        }
    }

    void AssetBrowserPanel::DrawListView(const std::vector<Item>& items)
    {
        ImGuiListClipper clipper;
        clipper.Begin((int)items.size(), ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y);
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
            {
                const Item& item = items[(size_t)i];
                const int kind = (int)item.kind;
                ImGui::PushID(i);
                DrawRow("##row", IconFor(kind), FallbackFor(kind), item.kind == Kind::Folder ? FolderColor : ImGui::GetStyleColorVec4(ImGuiCol_Text),
                        item.display, item.key == m_selected);
                ItemInteraction(item);
                ImGui::PopID();
            }
        }
    }

    void AssetBrowserPanel::DrawGridView(const std::vector<Item>& items)
    {
        const ImGuiStyle& style = ImGui::GetStyle();
        const float thumbSize = 64.0f;
        const float cellPad = 6.0f;
        const float cellWidth = thumbSize + cellPad * 2.0f;
        const float cellHeight = thumbSize + cellPad * 2.0f + ImGui::GetTextLineHeight();

        const int columns = std::max(1, (int)((ImGui::GetContentRegionAvail().x + style.ItemSpacing.x) / (cellWidth + style.ItemSpacing.x)));
        const int rows = ((int)items.size() + columns - 1) / columns;

        ImGuiListClipper clipper;
        clipper.Begin(rows, cellHeight + style.ItemSpacing.y);
        while (clipper.Step())
        {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; row++)
            {
                for (int column = 0; column < columns; column++)
                {
                    const int index = row * columns + column;
                    if (index >= (int)items.size()) break;
                    if (column > 0) ImGui::SameLine();

                    const Item& item = items[(size_t)index];
                    ImGui::PushID(index);

                    const ImVec2 origin = ImGui::GetCursorScreenPos();
                    ImGui::Selectable("##cell", item.key == m_selected, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(cellWidth, cellHeight));
                    ItemInteraction(item);

                    ImDrawList* drawList = ImGui::GetWindowDrawList();
                    const ImVec2 boxMin(origin.x + cellPad, origin.y + cellPad);

                    std::shared_ptr<Texture> thumbnail;
                    if (item.kind == Kind::Image) thumbnail = GetThumbnail(item);

                    bool drewImage = false;
                    if (thumbnail && thumbnail->GetSrv())
                    {
                        const TextureDesc desc = thumbnail->GetDesc();
                        if (desc.width > 0 && desc.height > 0)
                        {
                            // Fit inside the square box without stretching
                            const float scale = std::min(thumbSize / (float)desc.width, thumbSize / (float)desc.height);
                            const ImVec2 size((float)desc.width * scale, (float)desc.height * scale);
                            const ImVec2 min(boxMin.x + (thumbSize - size.x) * 0.5f, boxMin.y + (thumbSize - size.y) * 0.5f);
                            drawList->AddImage((ImTextureID)thumbnail->GetSrv()->GetGpuHandle().ptr, min, ImVec2(min.x + size.x, min.y + size.y));
                            drewImage = true;
                        }
                    }

                    if (!drewImage)
                    {
                        const int kind = (int)item.kind;
                        const ImU32 color =
                            ImGui::GetColorU32(item.kind == Kind::Folder ? FolderColor : ImGui::GetStyleColorVec4(ImGuiCol_Text));
                        if (EditorIconsLoaded())
                        {
                            ImFont* font = ImGui::GetFont();
                            const float iconSize = 30.0f;
                            const ImVec2 iconExtent = font->CalcTextSizeA(iconSize, FLT_MAX, 0.0f, IconFor(kind));
                            drawList->AddText(font, iconSize,
                                              ImVec2(boxMin.x + (thumbSize - iconExtent.x) * 0.5f, boxMin.y + (thumbSize - iconExtent.y) * 0.5f),
                                              color, IconFor(kind));
                        }
                        else drawList->AddText(ImVec2(boxMin.x + 4.0f, boxMin.y + thumbSize * 0.5f - 8.0f), color, FallbackFor(kind));
                    }

                    // Centre the label when it fits, otherwise clip it
                    const float labelWidth = ImGui::CalcTextSize(item.display.c_str()).x;
                    const float labelX = origin.x + std::max(2.0f, (cellWidth - labelWidth) * 0.5f);
                    const float labelY = origin.y + cellPad * 2.0f + thumbSize - 2.0f;
                    drawList->PushClipRect(ImVec2(origin.x + 2.0f, labelY), ImVec2(origin.x + cellWidth - 2.0f, labelY + ImGui::GetTextLineHeight()), true);
                    drawList->AddText(ImVec2(labelX, labelY), ImGui::GetColorU32(ImGuiCol_Text), item.display.c_str());
                    drawList->PopClipRect();

                    ImGui::PopID();
                }
            }
        }
    }
} // namespace Wild
