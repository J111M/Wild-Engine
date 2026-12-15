#include "Core/ImGui/ImGuiCore.hpp"

#include "Core/Engine.hpp"
#include "Core/Guid.hpp"
#include "Core/Transform.hpp"
#include "Editor/EditorIcons.hpp"
#include "Editor/EditorTheme.hpp"
#include "Editor/EditorWidgets.hpp"
#include "Editor/Panels/AssetBrowserPanel.hpp"
#include "Editor/Panels/ConsolePanel.hpp"
#include "Editor/Panels/DebugPanel.hpp"
#include "Editor/Panels/FrameResourcesPanel.hpp"
#include "Editor/Panels/HierarchyPanel.hpp"
#include "Editor/Panels/InspectorPanel.hpp"
#include "Editor/Panels/ProfilerPanel.hpp"
#include "Editor/Panels/RenderingPanel.hpp"
#include "Editor/Panels/ViewportPanel.hpp"
#include "Renderer/Passes/PbrPass.hpp"
#include "Renderer/Renderer.hpp"
#include "Renderer/Window.hpp"
#include "Tools/D3D12Common.hpp"

#include "backends/imgui_impl_dx12.h"
#include "backends/imgui_impl_glfw.h"
#include <imgui_internal.h>

#include <pix3.h>

#include <glm/gtc/type_ptr.hpp>

#include <cstdlib>
#include <filesystem>

namespace Wild
{
    namespace
    {
        // Layout file of this editor version, older layouts were saved under another name
        constexpr const char* kLayoutIniFile = "EditorLayout.ini";

        void ToolbarSeparator()
        {
            ImGui::SameLine();
            const ImVec2 pos = ImGui::GetCursorScreenPos();
            const float height = ImGui::GetFrameHeight();
            ImGui::GetWindowDrawList()->AddLine(
                ImVec2(pos.x + 3.0f, pos.y + 3.0f), ImVec2(pos.x + 3.0f, pos.y + height - 3.0f), ImGui::GetColorU32(ImGuiCol_Border));
            ImGui::Dummy(ImVec2(7.0f, height));
        }

        // Draws the 1px line that separates a docked bar from the content next to it
        void BarEdgeLine(bool atBottom)
        {
            const ImVec2 pos = ImGui::GetWindowPos();
            const ImVec2 size = ImGui::GetWindowSize();
            const float y = atBottom ? pos.y + size.y - 1.0f : pos.y;
            ImGui::GetWindowDrawList()->AddLine(
                ImVec2(pos.x, y + 0.5f), ImVec2(pos.x + size.x, y + 0.5f), ImGui::GetColorU32(ImGuiCol_Border));
        }

        void EditorGlfwDropCallback(GLFWwindow*, int count, const char** paths)
        {
            if (auto imgui = engine.GetImGui()) imgui->OnFilesDropped(paths, count);
        }
    } // namespace

    ImguiCore::ImguiCore(std::shared_ptr<Window> window) : m_window(std::move(window))
    {
        Setup(m_window);
        RegisterPanels();
    }

    ImguiCore::~ImguiCore()
    {
        ImGui_ImplDX12_Shutdown();
        ImGui_ImplGlfw_Shutdown();

        ImPlot::DestroyContext();
        ImGui::DestroyContext();
    }

    bool ImguiCore::Setup(std::shared_ptr<Window> window)
    {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();

        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        // io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable; // enable here for multi-window support,
        //                                                        Draw() already handles the platform windows

        io.IniFilename = kLayoutIniFile;

        m_rebuildLayout = !std::filesystem::exists(io.IniFilename);

        const char* winDir = std::getenv("WINDIR");
        const std::string fontPath =
            (std::filesystem::path(winDir ? winDir : "C:/Windows") / "Fonts" / "segoeui.ttf").string();
        LoadEditorFont(fontPath.c_str());
        ApplyEditorTheme();

        ImGui_ImplGlfw_InitForOther(window->GetWindow(), true);

        // Route OS file drops into the Assets panel
        glfwSetDropCallback(window->GetWindow(), EditorGlfwDropCallback);

        auto gfxContext = engine.GetGfxContext();

        ImGui_ImplDX12_InitInfo initInfo = {};
        initInfo.Device = gfxContext->GetDevice().Get();
        initInfo.CommandQueue = gfxContext->GetCommandQueue(QueueType::Direct)->GetQueue().Get();
        initInfo.NumFramesInFlight = BACK_BUFFER_COUNT;
        initInfo.RTVFormat = DXGI_FORMAT_R10G10B10A2_UNORM;
        initInfo.SrvDescriptorHeap = gfxContext->GetCbvSrvUavAllocator()->GetHeap().Get();

        // Loading icons
        initInfo.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE* outCpuHandle,
                                           D3D12_GPU_DESCRIPTOR_HANDLE* outGpuHandle) {
            auto allocator = engine.GetGfxContext()->GetCbvSrvUavAllocator();
            const uint32_t handle = allocator->AllocateHandle();
            *outCpuHandle = allocator->CpuHandle(handle);
            *outGpuHandle = allocator->GpuHandle(handle);
        };
        initInfo.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo*, D3D12_CPU_DESCRIPTOR_HANDLE cpuHandle,
                                          D3D12_GPU_DESCRIPTOR_HANDLE) {
            auto allocator = engine.GetGfxContext()->GetCbvSrvUavAllocator();
            const uint32_t handle = static_cast<uint32_t>(
                (cpuHandle.ptr - allocator->GetHeap()->GetCPUDescriptorHandleForHeapStart().ptr) /
                allocator->GetIncrementSize());
            allocator->FreeHandle(handle);
        };

        ImGui_ImplDX12_Init(&initInfo);

        ImPlot::CreateContext();

        return true;
    }

    void ImguiCore::RegisterPanels()
    {
        m_panels.Register(std::make_unique<HierarchyPanel>(m_state));
        m_panels.Register(std::make_unique<InspectorPanel>(m_state));

        m_viewportPanel =
            static_cast<ViewportPanel*>(m_panels.Register(std::make_unique<ViewportPanel>(m_state, m_fullscreen)));
        m_panels.HideTabBar(m_viewportPanel->Name());
        m_assetBrowserPanel = static_cast<AssetBrowserPanel*>(m_panels.Register(std::make_unique<AssetBrowserPanel>()));
        m_panels.Register(std::make_unique<ConsolePanel>());
        m_profilerPanel = static_cast<ProfilerPanel*>(m_panels.Register(std::make_unique<ProfilerPanel>()));

        m_renderingPanel = static_cast<RenderingPanel*>(m_panels.Register(std::make_unique<RenderingPanel>()));
        m_panels.Register(std::make_unique<FrameResourcesPanel>(m_state));

        m_panels.Register(std::make_unique<DebugPanel>(m_state, m_watches));

        m_leftArea.panels = {"Scene Outliner", "Asset Browser"};
        m_bottomArea.panels = {"Output Log", "Profiler", "Frame", "Debug"};
        m_rightArea.panels = {"Properties", "Rendering"};
    }

    void ImguiCore::Prepare()
    {
        ImGui_ImplDX12_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        ImGuizmo::BeginFrame();

        if (engine.GetUndoSystem()->ProcessPending()) m_state.selectedEntity = entt::null;
        ApplyPendingSceneLoad();

        if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F)) m_fullscreen = !m_fullscreen;
        if (m_fullscreen && ImGui::IsKeyPressed(ImGuiKey_Escape)) m_fullscreen = false;

        if (!ImGui::GetIO().WantTextInput && ImGui::GetIO().KeyCtrl)
        {
            if (ImGui::IsKeyPressed(ImGuiKey_S)) engine.GetSceneSerializer()->Serialize(m_scenePathBuffer);
            if (ImGui::IsKeyPressed(ImGuiKey_N)) m_pendingSceneLoad.kind = PendingSceneLoad::Kind::NewScene;
            if (ImGui::IsKeyPressed(ImGuiKey_Z)) engine.GetUndoSystem()->RequestUndo();
            if (ImGui::IsKeyPressed(ImGuiKey_Y)) engine.GetUndoSystem()->RequestRedo();

            HandleCopyPasteShortcuts();
        }

        if (m_fullscreen) return;

        ImGuiID dockspaceId = ImGui::GetID("DockSpace");
        ImGui::DockSpaceOverViewport(dockspaceId, nullptr, ImGuiDockNodeFlags_None);

        if (m_rebuildLayout)
        {
            BuildDefaultLayout(dockspaceId);
            m_rebuildLayout = false;
        }

        DrawMenuBar();
        DrawToolbar();
        DrawStatsBar();
    }

    void ImguiCore::HandleCopyPasteShortcuts()
    {
        auto ecs = engine.GetECS();
        auto& registry = ecs->GetRegistry();

        if (ImGui::IsKeyPressed(ImGuiKey_C) && registry.valid(m_state.selectedEntity))
            m_entityClipboard = engine.GetSceneSerializer()->CopyEntitySubtree(m_state.selectedEntity);

        if (ImGui::IsKeyPressed(ImGuiKey_V) && !m_entityClipboard.empty())
        {
            // Pastes as a sibling of whatever's currently selected (same parent), not
            // as its child - so copy-then-immediately-paste duplicates in place rather
            // than nesting the copy inside the very thing that was just copied.
            Entity parent = entt::null;
            if (registry.valid(m_state.selectedEntity) && registry.any_of<Transform>(m_state.selectedEntity))
                parent = registry.get<Transform>(m_state.selectedEntity).GetParent();

            engine.GetUndoSystem()->BeginEdit();
            Entity pasted = engine.GetSceneSerializer()->PasteEntitySubtree(m_entityClipboard, parent);
            engine.GetUndoSystem()->CommitEdit();

            if (pasted != entt::null) m_state.selectedEntity = pasted;
        }
    }

    void ImguiCore::BuildDefaultLayout(ImGuiID dockspaceId)
    {
        ImGui::DockBuilderRemoveNode(dockspaceId);
        ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspaceId, ImGui::GetMainViewport()->WorkSize);

        // Docked sizes stay fixed when the window grows, so use pixels that suit a maximized window
        const ImVec2 workSize = ImGui::GetMainViewport()->WorkSize;
        const float leftWidth = ImMin(310.0f, workSize.x * 0.25f);
        const float rightWidth = ImMin(370.0f, workSize.x * 0.28f);
        const float bottomHeight = ImMin(250.0f, workSize.y * 0.30f);

        // Side columns are split off first so they run the full height, the bottom tabs only sit under the viewport
        ImGuiID dockMain = dockspaceId;
        ImGuiID dockLeft = ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Left, leftWidth / workSize.x, nullptr, &dockMain);
        ImGuiID dockRight =
            ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Right, rightWidth / (workSize.x - leftWidth), nullptr, &dockMain);
        ImGuiID dockBottom =
            ImGui::DockBuilderSplitNode(dockMain, ImGuiDir_Down, bottomHeight / workSize.y, nullptr, &dockMain);
        ImGuiID dockLeftBottom = ImGui::DockBuilderSplitNode(dockLeft, ImGuiDir_Down, 0.40f, nullptr, &dockLeft);

        ImGui::DockBuilderDockWindow("Scene Outliner", dockLeft);
        ImGui::DockBuilderDockWindow("Asset Browser", dockLeftBottom);
        ImGui::DockBuilderDockWindow("Viewport", dockMain);
        ImGui::DockBuilderDockWindow("Properties", dockRight);
        ImGui::DockBuilderDockWindow("Rendering", dockRight);
        ImGui::DockBuilderDockWindow("Output Log", dockBottom);
        ImGui::DockBuilderDockWindow("Profiler", dockBottom);
        ImGui::DockBuilderDockWindow("Frame", dockBottom);
        ImGui::DockBuilderDockWindow("Debug", dockBottom);

        // Every tab has its own close button already
        for (ImGuiID id : {dockLeft, dockLeftBottom, dockRight, dockBottom})
            ImGui::DockBuilderGetNode(id)->LocalFlags |= ImGuiDockNodeFlags_NoCloseButton;

        // ImGui derives a tab's id from its window id, which is the hash of the plain panel name
        auto selectTab = [](ImGuiID node, const char* name) {
            ImGui::DockBuilderGetNode(node)->SelectedTabId = ImHashStr("#TAB", 0, ImHashStr(name));
        };
        selectTab(dockRight, "Rendering");
        selectTab(dockBottom, "Output Log");

        ImGui::DockBuilderFinish(dockspaceId);
    }

    void ImguiCore::ResetLayout()
    {
        m_rebuildLayout = true;
        m_panels.ResetVisibility();
        m_leftArea.hiddenByToggle.clear();
        m_bottomArea.hiddenByToggle.clear();
        m_rightArea.hiddenByToggle.clear();
    }

    bool ImguiCore::IsAreaVisible(const DockArea& area)
    {
        for (const char* name : area.panels)
        {
            EditorPanel* panel = m_panels.Find(name);
            if (panel && panel->visible) return true;
        }
        return false;
    }

    void ImguiCore::ToggleArea(DockArea& area)
    {
        if (IsAreaVisible(area))
        {
            area.hiddenByToggle.clear();
            for (const char* name : area.panels)
            {
                EditorPanel* panel = m_panels.Find(name);
                if (!panel || !panel->visible) continue;
                area.hiddenByToggle.push_back(panel);
                panel->visible = false;
            }
            return;
        }

        // Nothing remembered means the panels were closed one by one, bring back the default set
        if (area.hiddenByToggle.empty())
        {
            for (const char* name : area.panels)
                if (EditorPanel* panel = m_panels.Find(name); panel && panel->defaultOpen) area.hiddenByToggle.push_back(panel);
        }
        for (EditorPanel* panel : area.hiddenByToggle) panel->visible = true;
        area.hiddenByToggle.clear();
    }

    void ImguiCore::DrawMenuBar()
    {
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 5.0f));
        if (ImGui::BeginMainMenuBar())
        {
            if (ImGui::BeginMenu("File"))
            {
                if (ImGui::MenuItem("New Scene", "Ctrl+N")) m_pendingSceneLoad.kind = PendingSceneLoad::Kind::NewScene;
                if (ImGui::BeginMenu("Open Scene")) { DrawOpenSceneMenu(); ImGui::EndMenu(); }
                if (ImGui::BeginMenu("Save Scene")) { DrawSaveSceneMenu(); ImGui::EndMenu(); }
                ImGui::Separator();
                if (ImGui::MenuItem("Exit", "Alt+F4")) glfwSetWindowShouldClose(m_window->GetWindow(), GLFW_TRUE);
                ImGui::EndMenu();
            }

            if (ImGui::BeginMenu("Edit"))
            {
                if (ImGui::MenuItem("Undo", "Ctrl+Z", false, engine.GetUndoSystem()->CanUndo())) engine.GetUndoSystem()->RequestUndo();
                if (ImGui::MenuItem("Redo", "Ctrl+Y", false, engine.GetUndoSystem()->CanRedo())) engine.GetUndoSystem()->RequestRedo();
                ImGui::Separator();
                if (ImGui::MenuItem("Delete Entity", "Del", false, m_state.selectedEntity != entt::null))
                {
                    engine.GetUndoSystem()->BeginEdit();
                    DestroyEntityRecursive(engine.GetECS()->GetRegistry(), m_state.selectedEntity);
                    m_state.selectedEntity = entt::null;
                    engine.GetUndoSystem()->CommitEdit();
                }
                ImGui::EndMenu();
            }

            if (ImGui::BeginMenu("Window"))
            {
                m_panels.RenderWindowMenu();
                ImGui::Separator();
                if (ImGui::MenuItem("Reset Layout")) ResetLayout();
                ImGui::MenuItem("Fullscreen Viewport", "Ctrl+F", &m_fullscreen);
                ImGui::EndMenu();
            }

            if (ImGui::BeginMenu("Engine"))
            {
                ImGui::SeparatorText("Gizmo Mode");
                if (ImGui::MenuItem("World Space", nullptr, m_state.gizmoMode == ImGuizmo::WORLD))
                    m_state.gizmoMode = ImGuizmo::WORLD;
                if (ImGui::MenuItem("Local Space", nullptr, m_state.gizmoMode == ImGuizmo::LOCAL))
                    m_state.gizmoMode = ImGuizmo::LOCAL;

                ImGui::SeparatorText("Scene");
                if (ImGui::MenuItem("Spawn Point Light"))
                {
                    engine.GetUndoSystem()->BeginEdit();
                    auto entity = engine.GetECS()->CreateEntity();
                    engine.GetECS()->AddComponent<Guid>(entity, GenerateGuid());
                    engine.GetECS()->AddComponent<SceneObject>(entity);
                    auto& transform = engine.GetECS()->AddComponent<Transform>(entity, entity);
                    transform.Name = "Point Light";
                    engine.GetECS()->AddComponent<PointLight>(entity);
                    engine.GetUndoSystem()->CommitEdit();
                }
                if (ImGui::MenuItem("Spawn Directional Light"))
                {
                    engine.GetUndoSystem()->BeginEdit();
                    auto entity = engine.GetECS()->CreateEntity();
                    engine.GetECS()->AddComponent<Guid>(entity, GenerateGuid());
                    engine.GetECS()->AddComponent<SceneObject>(entity);
                    auto& transform = engine.GetECS()->AddComponent<Transform>(entity, entity);
                    transform.Name = "Directional Light";
                    auto& light = engine.GetECS()->AddComponent<DirectionalLight>(entity);
                    light.colorIntensity = glm::vec4(1.0f, 1.0f, 1.0f, 3.0f);
                    light.direction = glm::vec3(0.0f, -1.0f, 0.0f);
                    engine.GetUndoSystem()->CommitEdit();
                }
                if (ImGui::MenuItem("Add Empty Entity"))
                {
                    engine.GetUndoSystem()->BeginEdit();
                    auto entity = engine.GetECS()->CreateEntity();
                    engine.GetECS()->AddComponent<Guid>(entity, GenerateGuid());
                    engine.GetECS()->AddComponent<SceneObject>(entity);
                    auto& transform = engine.GetECS()->AddComponent<Transform>(entity, entity);
                    transform.Name = "Empty Entity";
                    engine.GetUndoSystem()->CommitEdit();
                }
                ImGui::EndMenu();
            }

            if (ImGui::BeginMenu("Help"))
            {
                ImGui::TextDisabled("Wild Engine 0.2");
                ImGui::TextDisabled("Ctrl+F toggles the fullscreen viewport, Escape leaves it");
                ImGui::EndMenu();
            }

            ImGui::EndMainMenuBar();
        }
        ImGui::PopStyleVar();
    }

    void ImguiCore::DrawSaveSceneMenu()
    {
        ImGui::SetNextItemWidth(220.0f);
        ImGui::InputText("##ScenePath", m_scenePathBuffer, sizeof(m_scenePathBuffer));
        ImGui::SameLine();
        if (ImGui::Button("Save")) engine.GetSceneSerializer()->Serialize(m_scenePathBuffer);
    }

    void ImguiCore::DrawOpenSceneMenu()
    {
        for (const auto& name : engine.GetSceneManager()->GetSceneNames())
        {
            if (ImGui::MenuItem(name.c_str()))
            {
                m_pendingSceneLoad.kind = PendingSceneLoad::Kind::ProceduralScene;
                m_pendingSceneLoad.proceduralName = name;
            }
        }

        ImGui::Separator();

        std::error_code ec;
#ifdef ASSETS_SOURCE_DIR
        const std::filesystem::path scenesDir = ASSETS_SOURCE_DIR "/Scenes";
#else
        const std::filesystem::path scenesDir = "Assets/Scenes";
#endif
        if (std::filesystem::exists(scenesDir, ec))
        {
            for (const auto& entry : std::filesystem::directory_iterator(scenesDir, ec))
            {
                if (entry.path().extension() != ".json") continue;
                if (ImGui::MenuItem(entry.path().filename().string().c_str()))
                {
                    m_pendingSceneLoad.kind = PendingSceneLoad::Kind::SceneFile;
                    m_pendingSceneLoad.filePath = entry.path();
                }
            }
        }

        ImGui::Separator();

        ImGui::SetNextItemWidth(220.0f);
        ImGui::InputText("##OpenScenePath", m_scenePathBuffer, sizeof(m_scenePathBuffer));
        ImGui::SameLine();
        if (ImGui::Button("Open"))
        {
            m_pendingSceneLoad.kind = PendingSceneLoad::Kind::SceneFile;
            m_pendingSceneLoad.filePath = m_scenePathBuffer;
        }
    }

    void ImguiCore::ApplyPendingSceneLoad()
    {
        switch (m_pendingSceneLoad.kind)
        {
        case PendingSceneLoad::Kind::NewScene: engine.GetSceneSerializer()->ClearScene(); break;
        case PendingSceneLoad::Kind::ProceduralScene: engine.GetSceneManager()->LoadScene(m_pendingSceneLoad.proceduralName); break;
        case PendingSceneLoad::Kind::SceneFile: engine.GetSceneSerializer()->Deserialize(m_pendingSceneLoad.filePath); break;
        case PendingSceneLoad::Kind::None: return;
        }

        m_pendingSceneLoad.kind = PendingSceneLoad::Kind::None;
        engine.GetUndoSystem()->ClearHistory();
        m_state.selectedEntity = entt::null;
    }

    void ImguiCore::DrawToolbar()
    {
        auto undoSystem = engine.GetUndoSystem();
        const ImGuiStyle& style = ImGui::GetStyle();
        const float barHeight = ImGui::GetFrameHeight() + 8.0f;

        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 4.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, style.Colors[ImGuiCol_MenuBarBg]);

        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings;
        if (ImGui::BeginViewportSideBar("##Toolbar", ImGui::GetMainViewport(), ImGuiDir_Up, barHeight, flags))
        {
            if (EditorWidgets::IconButton(WD_ICON_SAVE, "Save", "Save scene (Ctrl+S)"))
                engine.GetSceneSerializer()->Serialize(m_scenePathBuffer);

            ToolbarSeparator();
            ImGui::SameLine();

            ImGui::BeginDisabled(!undoSystem->CanUndo());
            if (EditorWidgets::IconButton(WD_ICON_UNDO, "Undo", "Undo (Ctrl+Z)")) undoSystem->RequestUndo();
            ImGui::EndDisabled();

            ImGui::SameLine(0.0f, 2.0f);

            ImGui::BeginDisabled(!undoSystem->CanRedo());
            if (EditorWidgets::IconButton(WD_ICON_REDO, "Redo", "Redo (Ctrl+Y)")) undoSystem->RequestRedo();
            ImGui::EndDisabled();

            ToolbarSeparator();
            ImGui::SameLine();

            if (EditorWidgets::IconButton(WD_ICON_REFRESH, "Reset", "Reset layout")) ResetLayout();

            const float groupWidth = ImGui::GetFrameHeight() * 3.0f + 2.0f * 2.0f;
            ImGui::SameLine(ImGui::GetWindowWidth() - groupWidth - style.WindowPadding.x);

            // Open areas are the normal state, so they get a quiet grey instead of the accent
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::GetStyleColorVec4(ImGuiCol_Border));
            if (EditorWidgets::IconButton(WD_ICON_DOCK_LEFT, "Left", "Toggle left panels", IsAreaVisible(m_leftArea)))
                ToggleArea(m_leftArea);
            ImGui::SameLine(0.0f, 2.0f);
            if (EditorWidgets::IconButton(WD_ICON_DOCK_BOTTOM, "Bottom", "Toggle bottom panels", IsAreaVisible(m_bottomArea)))
                ToggleArea(m_bottomArea);
            ImGui::SameLine(0.0f, 2.0f);
            if (EditorWidgets::IconButton(WD_ICON_DOCK_RIGHT, "Right", "Toggle right panels", IsAreaVisible(m_rightArea)))
                ToggleArea(m_rightArea);
            ImGui::PopStyleColor();

            BarEdgeLine(true);
        }
        ImGui::End();

        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }

    void ImguiCore::DrawStatsBar()
    {
        ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;

        const float barHeight = 22.0f;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        if (ImGui::BeginViewportSideBar("##StatsBar", ImGui::GetMainViewport(), ImGuiDir_Down, barHeight, windowFlags))
        {
            if (ImGui::BeginMenuBar())
            {
                ImGui::TextUnformatted(engine.GetGfxContext()->GetAdapterName().c_str());
                ImGui::SameLine();
                ImGui::TextDisabled("|");
                ImGui::SameLine();
                ImGui::TextDisabled("Version 0.2");

                const char* api = "D3D12 x64";
                const float apiWidth = ImGui::CalcTextSize(api).x + ImGui::GetStyle().ItemSpacing.x * 2.0f;
                ImGui::SetCursorPosX(ImGui::GetWindowSize().x - apiWidth);
                ImGui::TextDisabled("%s", api);

                ImGui::EndMenuBar();
            }

            BarEdgeLine(false);
        }
        ImGui::End();
        ImGui::PopStyleVar();
    }

    void ImguiCore::DrawGizmo(const glm::mat4& view, const glm::mat4& projection)
    {
        // The texture preview replaces the scene, so there is nothing to manipulate
        if (m_state.preview.IsActive() && !m_fullscreen)
        {
            if (m_wasGizmoUsing) engine.GetUndoSystem()->CommitEdit();
            m_wasGizmoUsing = false;
            return;
        }

        if (m_state.selectedEntity == entt::null) return;
        if (!engine.GetECS()->GetRegistry().valid(m_state.selectedEntity)) return;

        auto& transform = engine.GetECS()->GetComponent<Transform>(m_state.selectedEntity);
        auto model = transform.GetWorldMatrix();

        if (!m_fullscreen && m_state.viewportSize.x > 0.0f)
            ImGuizmo::SetRect(m_state.viewportPos.x, m_state.viewportPos.y, m_state.viewportSize.x, m_state.viewportSize.y);
        else
            ImGuizmo::SetRect(0, 0, ImGui::GetIO().DisplaySize.x, ImGui::GetIO().DisplaySize.y);

        // Holding Ctrl flips the snap toggle while dragging
        const bool snap = m_state.snapEnabled != ImGui::GetIO().KeyCtrl;
        float snapStep = m_state.snapTranslation;
        if (m_state.gizmoOperation == ImGuizmo::ROTATE) snapStep = m_state.snapRotation;
        else if (m_state.gizmoOperation == ImGuizmo::SCALE) snapStep = m_state.snapScale;
        const float snapValues[3] = {snapStep, snapStep, snapStep};

        ImGuizmo::Manipulate(glm::value_ptr(view),
                             glm::value_ptr(projection),
                             m_state.gizmoOperation,
                             m_state.gizmoMode,
                             glm::value_ptr(model),
                             nullptr,
                             snap ? snapValues : nullptr);

        const bool isUsing = ImGuizmo::IsUsing();

        if (isUsing && !m_wasGizmoUsing) engine.GetUndoSystem()->BeginEdit();

        if (isUsing)
        {
            if (transform.HasParent())
            {
                auto& parentTransform = engine.GetECS()->GetRegistry().get<Transform>(transform.GetParent());
                model = glm::inverse(parentTransform.GetWorldMatrix()) * model;
            }
            transform.SetFromMatrix(model);
        }

        if (!isUsing && m_wasGizmoUsing) engine.GetUndoSystem()->CommitEdit();

        m_wasGizmoUsing = isUsing;
    }

    void ImguiCore::DrawViewport(Renderer* renderer)
    {
        ImTextureID texture{};
        if (renderer && renderer->compositeTexture)
            texture = (ImTextureID)renderer->compositeTexture->GetSrv()->GetGpuHandle().ptr;

        if (!m_fullscreen)
        {
            m_viewportPanel->SetTexture(texture);
            return;
        }

        if (!texture) return;

        ImVec2 displaySize = ImGui::GetIO().DisplaySize;
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(displaySize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::Begin("##FullscreenViewport",
                     nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus |
                         ImGuiWindowFlags_NoNavFocus);
        ImGui::Image(texture, displaySize);
        ImGui::End();
        ImGui::PopStyleVar();
    }

    void ImguiCore::Draw()
    {
        if (!m_fullscreen) m_panels.RenderPanels();
        else m_state.closePreview = true; // Fullscreen shows the scene

#ifdef DEBUG
        PIXBeginEvent(engine.GetGfxContext()->GetCommandList()->GetList().Get(), PIX_COLOR_INDEX(1), L"Imgui pass");
#endif

        ImGui::Render();

        auto list = engine.GetGfxContext()->GetCommandList()->GetList();

        ID3D12DescriptorHeap* heaps[] = {engine.GetGfxContext()->GetCbvSrvUavAllocator()->GetHeap().Get()};
        list->SetDescriptorHeaps(_countof(heaps), heaps);

        ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), list.Get());

        if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
        {
            ImGui::UpdatePlatformWindows();
            ImGui::RenderPlatformWindowsDefault();
        }

#ifdef DEBUG
        PIXEndEvent(engine.GetGfxContext()->GetCommandList()->GetList().Get());
#endif
    }

    void ImguiCore::SetRenderSettings(const std::string& name, int order, std::function<void()> drawSettings)
    { m_renderingPanel->SetSection(name, order, std::move(drawSettings)); }

    void ImguiCore::SetProfilerDrawCallback(std::function<void()> callback)
    { m_profilerPanel->SetDrawCallback(std::move(callback)); }

    void ImguiCore::OnFilesDropped(const char** paths, int count) { m_assetBrowserPanel->AddDroppedFiles(paths, count); }

    void ImguiCore::DisplayTexture(std::shared_ptr<Texture> texture, glm::vec2 imageSize)
    { EditorWidgets::TextureImage(texture, imageSize); }

    void ImguiCore::DisplayTexture(Texture* texture, glm::vec2 imageSize) { EditorWidgets::TextureImage(texture, imageSize); }
} // namespace Wild
