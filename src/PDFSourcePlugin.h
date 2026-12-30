#pragma once

#include <FFGLSDK.h>

#include "PdfRenderer.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

/**
 * FFGL 2.2 Source Plugin for Resolume Arena 7 (Windows 10/11 x64).
 *
 * Plays multi-page PDF documents natively inside Resolume's Sources list
 * with async page rasterization, smooth crossfade transitions, auto-play,
 * scaling/panning controls, and optional transparent background.
 */
class PDFSourcePlugin : public CFFGLPlugin
{
public:
    PDFSourcePlugin();
    ~PDFSourcePlugin() override;

    // CFFGLPlugin overrides
    FFResult InitGL(const FFGLViewportStruct* vp) override;
    FFResult DeInitGL() override;
    FFResult ProcessOpenGL(ProcessOpenGLStruct* pGL) override;

    FFResult SetFloatParameter(unsigned int dwIndex, float value) override;
    float GetFloatParameter(unsigned int dwIndex) override;

    FFResult SetTextParameter(unsigned int index, const char* value) override;
    char* GetTextParameter(unsigned int index) override;

    FFResult Resize(const FFGLViewportStruct* vp) override;

private:
    enum ParamIndex : unsigned int
    {
        PARAM_PDF_PATH = 0,     // Text: direct PDF file path
        PARAM_BROWSE,           // Event: opens Windows PDF file picker
        PARAM_RELOAD,           // Event: reloads current PDF from disk
        PARAM_PAGE,             // Float/Int-like: 1-based page number (1..500)
        PARAM_PREV_PAGE,        // Event: previous page
        PARAM_NEXT_PAGE,        // Event: next page
        PARAM_LOOP,             // Boolean: wrap page navigation
        PARAM_STATUS,           // Text: read-only status (e.g. "Page 1 / 12")
        PARAM_AUTO_PLAY,        // Boolean: automatic slideshow
        PARAM_INTERVAL,         // Standard: seconds per slide (0.5..60.0)
        PARAM_FADE_TIME,        // Standard: crossfade seconds (0.0..5.0)
        PARAM_SCALE_MODE,       // Option: 0=Fit, 1=Fill, 2=Stretch
        PARAM_ZOOM,             // Standard: zoom multiplier (0.1..5.0)
        PARAM_PAN_X,            // Standard: horizontal offset (-1..1)
        PARAM_PAN_Y,            // Standard: vertical offset (-1..1)
        PARAM_TRANSPARENT_BG,   // Boolean: render page with transparent alpha
        PARAM_BG_R,             // Red: background color R
        PARAM_BG_G,             // Green: background color G
        PARAM_BG_B,             // Blue: background color B
        PARAM_QUALITY,          // Option: 0=1080p, 1=1440p, 2=4K
        PARAM_COUNT
    };

    struct RenderRequest
    {
        bool loadFile = false;
        bool reloadFile = false;
        std::string filePath;
        int pageIndex = 0; // 0-based
        PdfRenderConfig config;
        uint64_t generation = 0;
    };

    // Background worker loop
    void StartWorker();
    void StopWorker();
    void WorkerLoop();
    void RequestLoad(const std::string& path);
    void RequestReload();
    void RequestRenderCurrentPage(bool bumpGeneration = false);

    // Page navigation helpers
    void SetTargetPage(int oneBasedPage);
    void StepPage(int delta);
    PdfRenderConfig BuildRenderConfig() const;
    void UpdateStatusText(const std::string& text);

    // OpenGL helpers
    void UploadBitmapToTexture(GLuint texId, const PdfPageBitmap& bmp);
    void SwapTexturesForTransition();
    void ResetPlaceholderTextures();

    // Parameters (normalized or real values stored safely)
    std::string m_pdfPath;
    std::string m_statusText = "No PDF loaded";

    float m_pageParam = 1.0f;       // 1-based slider value
    int m_targetPageIndex = 0;      // 0-based requested page
    int m_loadedPageCount = 0;
    bool m_loop = true;

    bool m_autoPlay = false;
    float m_intervalSec = 5.0f;
    float m_fadeTimeSec = 0.5f;

    int m_scaleMode = 0;            // 0=Fit, 1=Fill, 2=Stretch
    float m_zoom = 1.0f;
    float m_panX = 0.0f;
    float m_panY = 0.0f;

    bool m_transparentBg = false;
    float m_bgR = 1.0f;
    float m_bgG = 1.0f;
    float m_bgB = 1.0f;
    int m_qualityIndex = 0;         // 0=1080p, 1=1440p, 2=4K

    // Timing state (monotonic clock, immune to host FF_SET_TIME unit differences)
    std::chrono::steady_clock::time_point m_lastFrameTime;
    std::chrono::steady_clock::time_point m_lastAutoAdvanceTime;
    bool m_hasFrameTime = false;
    float m_fadeProgress = 1.0f;    // 0 -> 1 during crossfade

    // OpenGL resources
    ffglex::FFGLShader m_shader;
    ffglex::FFGLScreenQuad m_quad;
    GLuint m_currTex = 0;
    GLuint m_prevTex = 0;
    int m_currTexW = 0;
    int m_currTexH = 0;
    int m_prevTexW = 0;
    int m_prevTexH = 0;
    bool m_hasCurrTex = false;
    bool m_hasPrevTex = false;
    int m_viewportW = 1920;
    int m_viewportH = 1080;

    // Threading & PDF engine
    PdfRenderer m_renderer;
    std::thread m_worker;
    std::mutex m_workerMutex;
    std::condition_variable m_workerCv;
    bool m_workerRunning = false;
    bool m_hasRequest = false;
    RenderRequest m_pendingRequest;
    std::atomic<uint64_t> m_generation{0};

    std::mutex m_resultMutex;
    bool m_hasPendingBitmap = false;
    PdfPageBitmap m_pendingBitmap;
    int m_pendingPageCount = 0;
    std::string m_pendingStatus;
    bool m_hasPendingStatus = false;
    int m_displayedPageIndex = -1;
};
