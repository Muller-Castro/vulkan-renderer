#pragma once

#include <string>

struct RENDERDOC_API_1_7_0;

// Optional in-app RenderDoc capture helper. Loading is dynamic and best-effort: when the
// renderer is not running under RenderDoc, init() returns false and every call is a no-op.
class RenderDocCapture {
public:
    RenderDocCapture() = default;
    ~RenderDocCapture() = default;

    RenderDocCapture(const RenderDocCapture&) = delete;
    RenderDocCapture& operator=(const RenderDocCapture&) = delete;

    bool init();
    bool available() const { return api_ != nullptr; }
    void setCapturePathTemplate(const std::string& path) const;
    void beginFrame() const;
    void endFrame() const;
    std::string lastCapturePath() const;

private:
    RENDERDOC_API_1_7_0* api_ = nullptr;
};
