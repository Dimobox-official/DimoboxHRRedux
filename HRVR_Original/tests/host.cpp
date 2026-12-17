// Standalone DXGI test surface. The popup is never made visible.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>

namespace {
using Microsoft::WRL::ComPtr;
constexpr UINT width = 960, height = 540;
constexpr UINT columns = 96, rows = 54, frames = 180;

// Two clockwise triangles per tile. The moving ridge covers a range of
// positive eye distances, with conventional D3D near=0.1 and far=100.
constexpr char shader[] = R"(
cbuffer Grid : register(b0) { float2 grid; float phase; float pad; };
struct Vertex { float4 position : SV_Position; float3 color : COLOR0; };
Vertex vs(uint id : SV_VertexID) {
    uint tile = id / 6, k = id % 6;
    float2 corner = float2(k == 1 || k >= 4 ? 1 : 0, k == 2 || k == 3 || k == 5 ? 1 : 0);
    uint x = tile % (uint)grid.x, y = tile / (uint)grid.x;
    float2 uv = (float2(x,y) + corner) / grid;
    float2 xy = uv * float2(2,-2) + float2(-1,1);
    float z = 0.45 + 8.0 * (1.0 - uv.y) + 2.8 * abs(xy.x - sin(phase) * 0.55);
    Vertex v;
    v.position = float4(xy * z, (z - 0.1) * (100.0 / 99.9), z);
    v.color = float3(uv, 0.25 + 0.55 * ((x+y) & 1));
    return v;
}
float4 ps(Vertex v) : SV_Target { return float4(v.color, 1); }
)";

bool ok(HRESULT result, const char* operation) {
    if (SUCCEEDED(result)) return true;
    std::printf("[host] %s failed 0x%08lx\n", operation, static_cast<unsigned long>(result));
    return false;
}

bool compile(const char* entry, const char* profile, ComPtr<ID3DBlob>& code) {
    ComPtr<ID3DBlob> errors;
    const HRESULT hr = D3DCompile(shader, sizeof shader - 1, nullptr, nullptr, nullptr,
                                  entry, profile, D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errors);
    if (errors) std::fwrite(errors->GetBufferPointer(), 1, errors->GetBufferSize(), stdout);
    return ok(hr, entry);
}

int render(HWND window) {
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferDesc.Width = width;
    desc.BufferDesc.Height = height;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 1;
    desc.OutputWindow = window;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL level{};
    auto create = [&](D3D_DRIVER_TYPE type) {
        return D3D11CreateDeviceAndSwapChain(nullptr, type, nullptr, 0, nullptr, 0,
            D3D11_SDK_VERSION, &desc, &swap, &device, &level, &context);
    };
    bool warp = !ok(create(D3D_DRIVER_TYPE_HARDWARE), "hardware");
    if (warp && !ok(create(D3D_DRIVER_TYPE_WARP), "WARP")) return 2;
    std::printf("[host] %s feature=0x%x %ux%u D24S8 triangles=%u\n",
                warp ? "WARP" : "hardware", unsigned(level), width, height, rows*columns*2);

    ComPtr<ID3D11Texture2D> back, depth;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11DepthStencilView> dsv;
    if (!ok(swap->GetBuffer(0, IID_PPV_ARGS(&back)), "GetBuffer") ||
        !ok(device->CreateRenderTargetView(back.Get(), nullptr, &rtv), "RTV")) return 3;
    D3D11_TEXTURE2D_DESC ds{};
    ds.Width = width;
    ds.Height = height;
    ds.MipLevels = ds.ArraySize = ds.SampleDesc.Count = 1;
    ds.Format = DXGI_FORMAT_R24G8_TYPELESS;
    ds.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    D3D11_DEPTH_STENCIL_VIEW_DESC view{};
    view.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    view.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    if (!ok(device->CreateTexture2D(&ds, nullptr, &depth), "depth") ||
        !ok(device->CreateDepthStencilView(depth.Get(), &view, &dsv), "DSV")) return 4;

    ComPtr<ID3DBlob> vert, pixel;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Buffer> constants;
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = 16;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (!compile("vs", "vs_4_0", vert) || !compile("ps", "ps_4_0", pixel) ||
        !ok(device->CreateVertexShader(vert->GetBufferPointer(), vert->GetBufferSize(), nullptr, &vs), "VS") ||
        !ok(device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr, &ps), "PS") ||
        !ok(device->CreateBuffer(&cb, nullptr, &constants), "constants")) return 5;

    const D3D11_VIEWPORT viewport{0,0,float(width),float(height),0,1};
    constexpr float clear[4]{0.02f,0.02f,0.05f,1.f};
    unsigned occluded = 0;
    for (UINT frame = 0; frame < frames; ++frame) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        const float grid[4]{float(columns),float(rows),frame*0.035f,0};
        context->UpdateSubresource(constants.Get(), 0, nullptr, grid, 0, 0);
        context->OMSetRenderTargets(1, rtv.GetAddressOf(), dsv.Get());
        context->ClearRenderTargetView(rtv.Get(), clear);
        context->ClearDepthStencilView(dsv.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
        context->RSSetViewports(1, &viewport);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vs.Get(), nullptr, 0);
        context->VSSetConstantBuffers(0, 1, constants.GetAddressOf());
        context->PSSetShader(ps.Get(), nullptr, 0);
        for (UINT y = 0; y < rows; ++y) context->Draw(columns*6, y*columns*6);
        const HRESULT result = swap->Present(0, 0);
        if (!ok(result, "Present")) return 6;
        if (result == DXGI_STATUS_OCCLUDED) ++occluded;
        if (!frame || (frame+1)%30 == 0)
            std::printf("[host] frame=%u present=0x%08lx occluded=%u\n", frame+1,
                        static_cast<unsigned long>(result), occluded);
        Sleep(10);
    }
    context->ClearState();
    context->Flush();
    return 0;
}
} // namespace

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::puts("[host] starting hidden D3D11 test");
    WNDCLASSW cls{};
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"HRVR_HiddenTest";
    cls.lpfnWndProc = DefWindowProcW;
    if (!RegisterClassW(&cls)) return 1;
    HWND window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName,
        L"HRVR D3D11 test", WS_POPUP, 0, 0, width, height, nullptr, nullptr, cls.hInstance, nullptr);
    if (!window) return 1;
    const int result = render(window);
    DestroyWindow(window);
    UnregisterClassW(cls.lpszClassName, cls.hInstance);
    std::printf("[host] exit=%d\n", result);
    return result;
}
