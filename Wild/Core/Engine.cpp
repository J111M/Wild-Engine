#include "Core/Engine.hpp"

#include "Tools/Log.hpp"

namespace Wild
{
    void Engine::Initialize()
    {
        WD_INFO("Wild engine initialized.");

        m_window = std::make_shared<Window>("Wild engine", 1200, 800);
        m_gfxContext = std::make_shared<GfxContext>(m_window);
        m_gfxContext->Initialize();

        m_ecs = std::make_shared<EntityComponentSystem>();
        m_imguiCore = std::make_shared<ImguiCore>(m_window);
        m_shaderTracker = std::make_shared<ShaderTracker>();
        m_profiler = std::make_shared<Profiler>();

        // The editor's Profiler panel only owns the window, the content comes
        // from the real profiler through the callback
        m_imguiCore->SetProfilerDrawCallback([this]() { m_profiler->DrawImGui(); });

        m_resourceSystems.m_meshResourceSystem = std::make_shared<ResourceSystem<Mesh>>();
        m_resourceSystems.m_textureResourceSystem = std::make_shared<ResourceSystem<Texture>>();

        m_sceneManager = std::make_shared<SceneManager>();
        m_sceneSerializer = std::make_shared<SceneSerializer>();
        m_undoSystem = std::make_shared<UndoSystem>();
        m_physicsSystem = std::make_shared<PhysicsSystem>();

        m_accelerationStructureManager = std::make_shared<AccelerationStructureManager>();

        m_renderer = std::make_shared<Renderer>();
    }

    void Engine::Run()
    {
        auto previousTime = std::chrono::high_resolution_clock::now();
        auto endTime = previousTime;

        float frameTime{};
        int frameCount = 0;

        while (!m_window->ShouldClose())
        {
            frameCount++;

            auto currentTime = std::chrono::high_resolution_clock::now();
            float deltaTime = std::chrono::duration<float, std::chrono::seconds::period>(currentTime - previousTime).count();
            previousTime = currentTime;

            m_camera.Input(*m_window.get(), m_window->GetWidth(), m_window->GetHeight(), deltaTime);
            // The editor stretches the image into the viewport panel, so project with the panel's aspect
            float aspect = m_window->AspectRatio();
#ifdef NDEBUG
            if (!m_imguiCore->IsFullScreen())
            {
                const ImVec2 panelSize = m_imguiCore->GetState().viewportSize;
                if (panelSize.x >= 1.0f && panelSize.y >= 1.0f) aspect = panelSize.x / panelSize.y;
            }
#endif
            m_camera.UpdateMatrix(glm::radians(70.0f), aspect, 0.1f, 200.0f);

            // Check if the window is resized before calling a new frame
            if (m_gfxContext->ResizeWindow()) { m_renderer->FlushResources(); }

            m_gfxContext->BeginFrame();

#ifdef NDEBUG
            m_imguiCore->Prepare();

            // Debug variables
            m_imguiCore->Watch("Frame Time (ms)", &frameTime);
            m_imguiCore->Watch("Delta Time", &deltaTime);
            m_imguiCore->Watch("FPS", &m_fps);
#endif

            // Step physics before the renderer so this frame's simulated transforms
            // (and the TLAS updates they trigger) are what gets drawn
            m_physicsSystem->Update(deltaTime);

            // Update and render all the passes
            m_renderer->Update(deltaTime);
            m_renderer->Render(*m_gfxContext->GetCommandList().get(), deltaTime);

#ifdef NDEBUG
            // Folds this frame's samples into the profiler history, the
            // Profiler panel draws it when open
            m_profiler->Update();

            m_imguiCore->DrawGizmo(m_camera.GetView(), m_camera.GetProjection());

            m_imguiCore->DrawViewport(m_renderer.get());
            m_imguiCore->Draw();
#endif
            m_gfxContext->EndFrame();

            glfwPollEvents();

            m_renderer->CacheIBLTextures();

            endTime = std::chrono::high_resolution_clock::now();
            frameTime = std::chrono::duration<float, std::milli>(endTime - currentTime).count();
            m_timer += deltaTime * 1;

            SetWindowData(frameCount, frameTime);
        }
        m_gfxContext->CachePipelineLibrary();
    }

    void Engine::Shutdown()
    {
        m_gfxContext->Flush();

        // Explicitly deleting the smart pointers
        m_accelerationStructureManager.reset();
        m_renderer.reset();
        m_physicsSystem.reset();
        m_undoSystem.reset();
        m_sceneSerializer.reset();
        m_sceneManager.reset();
        m_imguiCore.reset();
        m_ecs.reset();
        m_gfxContext->Shutdown();
        m_gfxContext.reset();
        m_window.reset();
    }

    void Engine::SetWindowData(int& frameCount, float frameTime)
    {
        if (m_timer >= 1.0f)
        {
            m_fps = static_cast<int>(frameCount / m_timer);

            std::string newWindowName =
                "Wild enigne | FPS: " + std::to_string(m_fps) + " | Frame time: " + std::to_string(frameTime) + " ms";
            glfwSetWindowTitle(m_window->GetWindow(), newWindowName.c_str());

            m_timer = 0;
            frameCount = 0;
        }
    }

    void Engine::SetSystemPath(const std::filesystem::path& path) { m_systemPath = path; }

    Engine engine = {};
} // namespace Wild
