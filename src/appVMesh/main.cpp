// appVMesh - minimal Google Filament 3D rendering app.
// Creates a native Win32 window, drives a Filament engine on it, and renders
// a rotating colored triangle as the starter 3D scene.

#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <vector>

#include <filament/Camera.h>
#include <filament/Engine.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/RenderableManager.h>
#include <filament/Renderer.h>
#include <filament/Scene.h>
#include <filament/SwapChain.h>
#include <filament/TransformManager.h>
#include <filament/VertexBuffer.h>
#include <filament/View.h>
#include <filament/Viewport.h>

#include <utils/Entity.h>
#include <utils/EntityManager.h>

#include <math/mat4.h>
#include <math/vec2.h>
#include <math/vec3.h>
#include <math/vec4.h>

#include <Windows.h>

#include "VMesh.h"

using namespace filament;
using namespace filament::math;

namespace
{
    constexpr wchar_t kWindowClass[] = L"appVMeshWindow";
    constexpr int kInitialWidth = 1280;
    constexpr int kInitialHeight = 720;

    // A vertex carries a 2D position and a packed RGBA color (consumed via the
    // material's `color` attribute requirement).
    struct Vertex
    {
        float2 position;
        uint32_t color;
    };

    constexpr float kPi = 3.14159265358979323846f;

    const Vertex kTriangleVertices[3] = {
        {{ 1.0f, 0.0f }, 0xffff0000u},                                       // red
        {{ std::cos(kPi * 2.0f / 3.0f), std::sin(kPi * 2.0f / 3.0f) }, 0xff00ff00u}, // green
        {{ std::cos(kPi * 4.0f / 3.0f), std::sin(kPi * 4.0f / 3.0f) }, 0xff0000ffu},  // blue
    };

    const uint16_t kTriangleIndices[3] = { 0, 1, 2 };

    // Reads a binary file (used to load the compiled .filamat material package).
    std::vector<uint8_t> readFile(const std::wstring& path)
    {
        std::ifstream in(path, std::ios::binary | std::ios::ate);
        if (!in)
        {
            return {};
        }
        const std::streamsize size = in.tellg();
        in.seekg(0, std::ios::beg);
        std::vector<uint8_t> data(static_cast<size_t>(size));
        in.read(reinterpret_cast<char*>(data.data()), size);
        return data;
    }

    // Directory that holds the running executable, used to resolve the material.
    std::wstring executableDir()
    {
        wchar_t buffer[MAX_PATH] = {};
        const DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
        std::wstring path(buffer, len);
        const size_t slash = path.find_last_of(L"\\/");
        return slash == std::wstring::npos ? L"." : path.substr(0, slash);
    }
}

// Holds everything needed to render and respond to window events.
struct App
{
    Engine* engine = nullptr;
    SwapChain* swapChain = nullptr;
    Renderer* renderer = nullptr;
    View* view = nullptr;
    Scene* scene = nullptr;
    Camera* camera = nullptr;

    VertexBuffer* vb = nullptr;
    IndexBuffer* ib = nullptr;
    Material* material = nullptr;

    utils::Entity cameraEntity;
    utils::Entity renderable;

    uint32_t width = kInitialWidth;
    uint32_t height = kInitialHeight;

    void resize(uint32_t w, uint32_t h)
    {
        if (w == 0 || h == 0)
        {
            return;
        }
        width = w;
        height = h;
        view->setViewport({ 0, 0, w, h });
        const double aspect = static_cast<double>(w) / static_cast<double>(h);
        camera->setProjection(45.0, aspect, 0.1, 50.0, Camera::Fov::VERTICAL);
    }
};

static App g_app;

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_SIZE:
        if (g_app.view != nullptr)
        {
            g_app.resize(LOWORD(lParam), HIWORD(lParam));
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

int main()
{
    std::cout << "appVMesh starting (" << vmesh::version() << ")" << std::endl;

    // --- Win32 window ---------------------------------------------------------
    const HINSTANCE hInstance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClass;
    RegisterClassExW(&wc);

    RECT rect = { 0, 0, kInitialWidth, kInitialHeight };
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowExW(
        0, kWindowClass, L"appVMesh - Filament", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left, rect.bottom - rect.top,
        nullptr, nullptr, hInstance, nullptr);
    if (hwnd == nullptr)
    {
        std::cerr << "Failed to create window" << std::endl;
        return 1;
    }

    // --- Filament engine + swap chain ----------------------------------------
    g_app.engine = Engine::create();
    g_app.swapChain = g_app.engine->createSwapChain(static_cast<void*>(hwnd));
    g_app.renderer = g_app.engine->createRenderer();
    g_app.scene = g_app.engine->createScene();
    g_app.view = g_app.engine->createView();

    g_app.cameraEntity = utils::EntityManager::get().create();
    g_app.camera = g_app.engine->createCamera(g_app.cameraEntity);
    g_app.camera->lookAt({ 0.0, 0.0, 3.0 }, { 0.0, 0.0, 0.0 }, { 0.0, 1.0, 0.0 });

    g_app.view->setScene(g_app.scene);
    g_app.view->setCamera(g_app.camera);
    g_app.view->setPostProcessingEnabled(false);

    Renderer::ClearOptions clear;
    clear.clear = true;
    clear.clearColor = { 0.1f, 0.1f, 0.12f, 1.0f };
    g_app.renderer->setClearOptions(clear);

    g_app.resize(kInitialWidth, kInitialHeight);

    // --- Geometry -------------------------------------------------------------
    g_app.vb = VertexBuffer::Builder()
        .vertexCount(3)
        .bufferCount(1)
        .attribute(VertexAttribute::POSITION, 0, VertexBuffer::AttributeType::FLOAT2, 0, sizeof(Vertex))
        .attribute(VertexAttribute::COLOR, 0, VertexBuffer::AttributeType::UBYTE4, offsetof(Vertex, color), sizeof(Vertex))
        .normalized(VertexAttribute::COLOR)
        .build(*g_app.engine);
    g_app.vb->setBufferAt(*g_app.engine, 0,
        VertexBuffer::BufferDescriptor(kTriangleVertices, sizeof(kTriangleVertices), nullptr));

    g_app.ib = IndexBuffer::Builder()
        .indexCount(3)
        .bufferType(IndexBuffer::IndexType::USHORT)
        .build(*g_app.engine);
    g_app.ib->setBuffer(*g_app.engine,
        IndexBuffer::BufferDescriptor(kTriangleIndices, sizeof(kTriangleIndices), nullptr));

    // --- Material -------------------------------------------------------------
    const std::wstring matPath = executableDir() + L"\\bakedColor.filamat";
    const std::vector<uint8_t> matData = readFile(matPath);
    if (matData.empty())
    {
        std::cerr << "Failed to load material package: bakedColor.filamat (next to the executable)" << std::endl;
        return 1;
    }
    g_app.material = Material::Builder()
        .package(matData.data(), matData.size())
        .build(*g_app.engine);

    // --- Renderable -----------------------------------------------------------
    g_app.renderable = utils::EntityManager::get().create();
    RenderableManager::Builder(1)
        .boundingBox({ { -1, -1, -1 }, { 1, 1, 1 } })
        .material(0, g_app.material->getDefaultInstance())
        .geometry(0, RenderableManager::PrimitiveType::TRIANGLES, g_app.vb, g_app.ib, 0, 3)
        .culling(false)
        .receiveShadows(false)
        .castShadows(false)
        .build(*g_app.engine, g_app.renderable);
    g_app.scene->addEntity(g_app.renderable);

    ShowWindow(hwnd, SW_SHOW);

    // --- Render loop ----------------------------------------------------------
    auto& tcm = g_app.engine->getTransformManager();
    const ULONGLONG start = GetTickCount64();
    bool running = true;
    MSG msg = {};
    while (running)
    {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT)
            {
                running = false;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running)
        {
            break;
        }

        const float t = static_cast<float>(GetTickCount64() - start) / 1000.0f;
        tcm.setTransform(tcm.getInstance(g_app.renderable),
            mat4f::rotation(t, float3{ 0.0f, 1.0f, 0.0f }));

        if (g_app.renderer->beginFrame(g_app.swapChain))
        {
            g_app.renderer->render(g_app.view);
            g_app.renderer->endFrame();
        }
    }

    // --- Cleanup --------------------------------------------------------------
    Engine* engine = g_app.engine;
    engine->destroy(g_app.renderable);
    engine->destroy(g_app.material);
    engine->destroy(g_app.vb);
    engine->destroy(g_app.ib);
    engine->destroy(g_app.renderer);
    engine->destroy(g_app.view);
    engine->destroy(g_app.scene);
    engine->destroyCameraComponent(g_app.cameraEntity);
    engine->destroy(g_app.swapChain);
    Engine::destroy(&engine);

    std::cout << "appVMesh exited cleanly" << std::endl;
    return 0;
}
