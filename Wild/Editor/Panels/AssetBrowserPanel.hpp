#pragma once

#include "Editor/EditorIcons.hpp"
#include "Editor/EditorPanel.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Wild
{
    class Texture;

    class AssetBrowserPanel final : public EditorPanel
    {
      public:
        AssetBrowserPanel();

        const char* Name() const override { return "Asset Browser"; }
        const char* Icon() const override { return WD_ICON_FOLDER; }
        const char* Category() const override { return "Core"; }
        void OnRender() override;

        void AddDroppedFiles(const char** paths, int count);

      private:
        enum class Kind
        {
            Folder,
            Image,
            Model,
            Prefab,
            Other
        };

        struct Item
        {
            std::filesystem::path path;
            std::string name;
            std::string nameLower;
            std::string display; // name, or the path relative to the searched folder
            std::string key;     // full path as utf8, also the selection id
            Kind kind = Kind::Other;
        };

        struct FolderEntry
        {
            std::filesystem::path path;
            std::string name;
        };

        struct CachedFolder
        {
            std::filesystem::path path;
            std::filesystem::file_time_type changed;
            std::vector<FolderEntry> children;
        };

        void DrawToolbar();
        void DrawBreadcrumbs();
        void DrawPendingImports();
        void DrawFolderPane();
        void DrawFolderMatches();
        void DrawContentPane();
        void DrawTreeNode(const std::filesystem::path& path, const std::string& label);
        void DrawListView(const std::vector<Item>& items);
        void DrawGridView(const std::vector<Item>& items);
        void ItemInteraction(const Item& item);

        void Navigate(const std::filesystem::path& path, bool record = true);
        void GoBack();
        void GoForward();
        void GoUp();
        void Refresh();

        void UpdateCaches();
        void ScanCurrentFolder();
        void RunSearch();
        const std::vector<FolderEntry>& GetChildFolders(const std::filesystem::path& dir);
        Item MakeItem(const std::filesystem::path& path, bool isDirectory) const;

        std::shared_ptr<Texture> GetThumbnail(const Item& item);

        std::filesystem::path m_root;
        std::filesystem::path m_current;
        std::vector<std::filesystem::path> m_history;
        int m_historyIndex = 0;
        std::vector<std::string> m_pendingImports;

        bool m_gridView = false;
        bool m_showTree = false;
        std::string m_selected;
        char m_search[128] = {};

        // Cached listings, refreshed on navigation, on demand and when a folder changes on disk
        std::vector<Item> m_entries;
        std::vector<Item> m_searchResults;
        std::vector<Item> m_folderMatches;
        std::unordered_map<std::string, CachedFolder> m_treeCache;
        std::string m_listingError;
        bool m_listingDirty = true;
        bool m_searchDirty = false;
        bool m_searchTruncated = false;
        bool m_revealTree = true;
        double m_lastScan = 0.0;
        double m_searchEdited = 0.0;
        std::filesystem::file_time_type m_currentChanged{};

        std::unordered_map<std::string, std::shared_ptr<Texture>> m_thumbnails;
        int m_thumbnailLoadsThisFrame = 0;
    };
} // namespace Wild
