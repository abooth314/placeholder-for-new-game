#pragma once
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <array>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace curved::typed_device {
template<class T> struct Release { void operator()(T *p) const { if(p) p->Release(); } };
template<class T> using Com=std::unique_ptr<T,Release<T>>;
inline void checked(HRESULT result,const char *message) { if(FAILED(result)) throw std::runtime_error(message); }
struct Library {
    HMODULE module;
    explicit Library(const wchar_t *name):module(LoadLibraryExW(name,nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32)) {}
    ~Library() { if(module) FreeLibrary(module); }
    template<class T> T load(const char *name) {
        auto p=module?GetProcAddress(module,name):nullptr;
        if(!p) throw std::runtime_error(std::string("Could not load ")+name);
        return reinterpret_cast<T>(p);
    }
};
struct Buffer { Com<ID3D11Buffer> data;Com<ID3D11ShaderResourceView> read;Com<ID3D11UnorderedAccessView> write; };
class Device {
    Library d3d_{L"d3d11.dll"},compiler_{L"d3dcompiler_47.dll"};
  public:
    Com<ID3D11Device> device;
    Com<ID3D11DeviceContext> context;
    std::string name;
    enum class Access { Local, Transferable };
    explicit Device(Access access = Access::Local) {
        const UINT flags = access == Access::Local ? D3D11_CREATE_DEVICE_SINGLETHREADED : 0;
        const auto create=d3d_.load<decltype(&D3D11CreateDevice)>("D3D11CreateDevice");
        ID3D11Device *rawDevice=nullptr;ID3D11DeviceContext *rawContext=nullptr;
        constexpr D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;bool created=false;
        Library dxgi(L"dxgi.dll");const auto make=dxgi.load<decltype(&CreateDXGIFactory1)>("CreateDXGIFactory1");
        IDXGIFactory6 *rawFactory=nullptr;
        if(SUCCEEDED(make(__uuidof(IDXGIFactory6),reinterpret_cast<void **>(&rawFactory)))) {
            Com<IDXGIFactory6> factory(rawFactory);
            for(unsigned i=0;!created;++i) {
                IDXGIAdapter1 *raw=nullptr;
                if(FAILED(factory->EnumAdapterByGpuPreference(i,DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                    __uuidof(IDXGIAdapter1),reinterpret_cast<void **>(&raw)))) break;
                Com<IDXGIAdapter1> adapter(raw);DXGI_ADAPTER_DESC1 info{};adapter->GetDesc1(&info);
                if((info.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)==0 && SUCCEEDED(create(adapter.get(),D3D_DRIVER_TYPE_UNKNOWN,
                    nullptr,flags,&level,1,D3D11_SDK_VERSION,&rawDevice,nullptr,&rawContext))) created=true;
            }
        }
        if(!created) checked(create(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,flags,
            &level,1,D3D11_SDK_VERSION,&rawDevice,nullptr,&rawContext),"Typed DirectCompute creation failed");
        device.reset(rawDevice);context.reset(rawContext);
        IDXGIDevice *rawDxgi=nullptr;checked(device->QueryInterface(__uuidof(IDXGIDevice),reinterpret_cast<void **>(&rawDxgi)),"Typed adapter query failed");
        Com<IDXGIDevice> dxgiDevice(rawDxgi);IDXGIAdapter *rawAdapter=nullptr;
        checked(dxgiDevice->GetAdapter(&rawAdapter),"Typed adapter unavailable");Com<IDXGIAdapter> adapter(rawAdapter);
        DXGI_ADAPTER_DESC info{};adapter->GetDesc(&info);char utf8[256]{};
        WideCharToMultiByte(CP_UTF8,0,info.Description,-1,utf8,sizeof(utf8),nullptr,nullptr);
        name=std::string("DirectCompute typed complex FP32 · ")+utf8;
    }
    Buffer buffer(unsigned count,unsigned stride,bool structured,bool srv,bool uav) {
        if(std::uint64_t(count)*stride>std::numeric_limits<UINT>::max()) throw std::runtime_error("Typed GPU buffer exceeds D3D11 limit");
        D3D11_BUFFER_DESC d{};d.ByteWidth=count*stride;d.Usage=D3D11_USAGE_DEFAULT;
        d.BindFlags=(srv?D3D11_BIND_SHADER_RESOURCE:0)|(uav?D3D11_BIND_UNORDERED_ACCESS:0);
        if(structured) { d.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;d.StructureByteStride=stride; }
        ID3D11Buffer *raw=nullptr;checked(device->CreateBuffer(&d,nullptr,&raw),"Typed GPU allocation failed");Buffer b;b.data.reset(raw);
        if(srv) {
            D3D11_SHADER_RESOURCE_VIEW_DESC v{};v.Format=structured?DXGI_FORMAT_UNKNOWN:DXGI_FORMAT_R32_FLOAT;
            v.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;v.Buffer.NumElements=count;ID3D11ShaderResourceView *view=nullptr;
            checked(device->CreateShaderResourceView(raw,&v,&view),"Typed GPU SRV failed");b.read.reset(view);
        }
        if(uav) {
            D3D11_UNORDERED_ACCESS_VIEW_DESC v{};v.Format=structured?DXGI_FORMAT_UNKNOWN:DXGI_FORMAT_R32_FLOAT;
            v.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;v.Buffer.NumElements=count;ID3D11UnorderedAccessView *view=nullptr;
            checked(device->CreateUnorderedAccessView(raw,&v,&view),"Typed GPU UAV failed");b.write.reset(view);
        }
        return b;
    }
    Com<ID3D11Buffer> staging(unsigned bytes) {
        D3D11_BUFFER_DESC d{};d.ByteWidth=bytes;d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ID3D11Buffer *raw=nullptr;checked(device->CreateBuffer(&d,nullptr,&raw),"Typed staging allocation failed");return Com<ID3D11Buffer>(raw);
    }
    Com<ID3D11Query> query() {
        D3D11_QUERY_DESC d{D3D11_QUERY_EVENT,0};ID3D11Query *raw=nullptr;
        checked(device->CreateQuery(&d,&raw),"Typed GPU fence failed");return Com<ID3D11Query>(raw);
    }
    Com<ID3D11ComputeShader> compile(const std::string &source,const char *entry) {
        static std::mutex mutex;static std::map<std::string,std::vector<std::byte>,std::less<>> cache;
        const std::lock_guard lock(mutex);const std::string key=std::string(entry)+source;
        if(!cache.contains(key)) {
            const auto compiler=compiler_.load<decltype(&D3DCompile)>("D3DCompile");ID3DBlob *rawCode=nullptr,*rawError=nullptr;
            const auto result=compiler(source.data(),source.size(),"typed-clocked-policy",nullptr,nullptr,entry,"cs_5_0",
                D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&rawCode,&rawError);
            Com<ID3DBlob> code(rawCode),error(rawError);
            if(FAILED(result)) throw std::runtime_error(std::string("Typed shader ")+entry+": "+
                (error?std::string(static_cast<const char *>(error->GetBufferPointer()),error->GetBufferSize()):"compile failed"));
            const auto bytes=std::span(static_cast<const std::byte *>(code->GetBufferPointer()),code->GetBufferSize());
            cache.emplace(key,std::vector<std::byte>(bytes.begin(),bytes.end()));
        }
        const auto &binary=cache.at(key);ID3D11ComputeShader *raw=nullptr;
        checked(device->CreateComputeShader(binary.data(),binary.size(),nullptr,&raw),"Typed shader creation failed");
        return Com<ID3D11ComputeShader>(raw);
    }
};
} // namespace curved::typed_device
#endif
