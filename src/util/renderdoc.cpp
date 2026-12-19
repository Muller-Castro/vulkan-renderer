#include "util/renderdoc.hpp"

#include "util/log.hpp"

#include <renderdoc_app.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>

#include <fstream>
#include <string>
#endif

namespace {

using GetApiFn = pRENDERDOC_GetAPI;

GetApiFn findRenderDocGetAPI() {
#ifdef _WIN32
    HMODULE module = GetModuleHandleA("renderdoc.dll");
    if (module == nullptr) {
        module = GetModuleHandleA("librenderdoc.so");
    }
    if (module != nullptr) {
        FARPROC proc = GetProcAddress(module, "RENDERDOC_GetAPI");
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4191) // FARPROC -> function pointer is intentional and standard here
#endif
        return reinterpret_cast<GetApiFn>(reinterpret_cast<void*>(proc));
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    }
    return nullptr;
#else
    // RenderDoc's capture layer is already loaded into the process; look for its module in
    // the loaded library list instead of loading a second copy.
    std::string loadedPath;
#if defined(__linux__)
    std::ifstream maps("/proc/self/maps");
    std::string line;
    while (std::getline(maps, line)) {
        if (line.find("librenderdoc.so") != std::string::npos) {
            const size_t slash = line.find('/');
            if (slash != std::string::npos) {
                loadedPath = line.substr(slash);
                break;
            }
        }
    }
#endif
    void* module = nullptr;
    if (!loadedPath.empty()) {
        module = dlopen(loadedPath.c_str(), RTLD_NOW | RTLD_NOLOAD);
    }
    if (module == nullptr) {
        module = dlopen("librenderdoc.so", RTLD_NOW | RTLD_NOLOAD);
    }
    if (module != nullptr) {
        return reinterpret_cast<GetApiFn>(dlsym(module, "RENDERDOC_GetAPI"));
    }
    return nullptr;
#endif
}

} // namespace

bool RenderDocCapture::init() {
    if (api_ != nullptr) {
        return true;
    }
    const GetApiFn getApi = findRenderDocGetAPI();
    if (getApi == nullptr) {
        return false;
    }
    RENDERDOC_API_1_1_2* api = nullptr;
    if (getApi(eRENDERDOC_API_Version_1_1_2, reinterpret_cast<void**>(&api)) != 1 || api == nullptr) {
        return false;
    }
    api_ = reinterpret_cast<RENDERDOC_API_1_7_0*>(api);
    return true;
}

void RenderDocCapture::setCapturePathTemplate(const std::string& path) const {
    if (api_ != nullptr) {
        api_->SetCaptureFilePathTemplate(path.c_str());
    }
}

void RenderDocCapture::beginFrame() const {
    if (api_ != nullptr) {
        api_->StartFrameCapture(nullptr, nullptr);
    }
}

void RenderDocCapture::endFrame() const {
    if (api_ != nullptr) {
        api_->EndFrameCapture(nullptr, nullptr);
    }
}

std::string RenderDocCapture::lastCapturePath() const {
    if (api_ == nullptr) {
        return {};
    }
    const uint32_t count = api_->GetNumCaptures();
    if (count == 0) {
        return {};
    }
    uint32_t length = 0;
    api_->GetCapture(count - 1, nullptr, &length, nullptr);
    if (length == 0) {
        return {};
    }
    std::string path(length, '\0');
    api_->GetCapture(count - 1, path.data(), &length, nullptr);
    path.resize(length);
    while (!path.empty() && path.back() == '\0') {
        path.pop_back();
    }
    return path;
}
