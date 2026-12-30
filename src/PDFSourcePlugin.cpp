#include "PDFSourcePlugin.h"

#include <algorithm>
#include <cmath>
#include <sstream>

using namespace ffglex;

static CFFGLPluginInfo PluginInfo(
    PluginFactory<PDFSourcePlugin>, // Factory method
    "PDFS",                         // Unique 4-char ID
    "PDF Player",                   // Display name (max 16 chars)
    2,                              // FFGL API major version
    2,                              // FFGL API minor version
    1,                              // Plugin major version
    0,                              // Plugin minor version
    FF_SOURCE,                      // Plugin type: Source / Generator
    "Play multi-page PDF files directly inside Resolume Arena",
    "Resolume PDF Player FFGL 2.2 Plugin (Windows.Data.Pdf)"
);

namespace
{
    constexpr const char* kVertexShader = R"(
#version 410 core
layout(location = 0) in vec4 vPosition;
layout(location = 1) in vec2 vUV;
out vec2 uv;
void main()
{
    gl_Position = vPosition;
    uv = vUV;
}
)";

    constexpr const char* kFragmentShader = R"(
#version 410 core
uniform sampler2D uCurrTex;
uniform sampler2D uPrevTex;
uniform float uHasCurr;
uniform float uHasPrev;
uniform float uCurrAspect;
uniform float uPrevAspect;
uniform float uViewportAspect;
uniform float uScaleMode;      // 0 = Fit, 1 = Fill, 2 = Stretch
uniform float uZoom;
uniform vec2 uPan;
uniform float uFade;           // 0 = prev, 1 = curr
uniform float uTransparentBG;  // 0 = solid BG, 1 = transparent
uniform vec3 uBgColor;

in vec2 uv;
out vec4 fragColor;

vec2 computePageUV(vec2 screenUV, float pageAspect, float viewAspect, float mode, float zoom, vec2 pan)
{
    vec2 p = screenUV - 0.5;
    p -= pan * 0.5;

    if (mode < 0.5)
    {
        // Fit: preserve aspect ratio, show entire page
        if (viewAspect > pageAspect)
            p.x *= (viewAspect / pageAspect);
        else
            p.y *= (pageAspect / viewAspect);
    }
    else if (mode < 1.5)
    {
        // Fill: preserve aspect ratio, cover viewport
        if (viewAspect > pageAspect)
            p.y *= (pageAspect / viewAspect);
        else
            p.x *= (viewAspect / pageAspect);
    }
    // mode >= 1.5: Stretch (keep normalized coords)

    p /= max(zoom, 0.05);
    return p + 0.5;
}

vec4 samplePage(sampler2D tex, vec2 pageUV, vec4 bgColor)
{
    if (pageUV.x < 0.0 || pageUV.x > 1.0 || pageUV.y < 0.0 || pageUV.y > 1.0)
        return bgColor;
    vec4 texCol = texture(tex, pageUV);
    if (uTransparentBG < 0.5)
    {
        return vec4(mix(bgColor.rgb, texCol.rgb, texCol.a), 1.0);
    }
    return texCol;
}

void main()
{
    vec4 bgColor = (uTransparentBG > 0.5) ? vec4(0.0, 0.0, 0.0, 0.0) : vec4(uBgColor, 1.0);

    vec4 currCol = bgColor;
    if (uHasCurr > 0.5)
    {
        vec2 cUV = computePageUV(uv, uCurrAspect, uViewportAspect, uScaleMode, uZoom, uPan);
        currCol = samplePage(uCurrTex, cUV, bgColor);
    }

    vec4 prevCol = bgColor;
    if (uHasPrev > 0.5 && uFade < 0.999)
    {
        vec2 pUV = computePageUV(uv, uPrevAspect, uViewportAspect, uScaleMode, uZoom, uPan);
        prevCol = samplePage(uPrevTex, pUV, bgColor);
        fragColor = mix(prevCol, currCol, clamp(uFade, 0.0, 1.0));
    }
    else
    {
        fragColor = currCol;
    }
}
)";

    std::string FormatStatus(int oneBasedPage, int pageCount)
    {
        if (pageCount <= 0)
            return "No PDF loaded";
        std::ostringstream oss;
        oss << "Page " << oneBasedPage << " / " << pageCount;
        return oss.str();
    }

    int QualityIndexToMaxDim(int qualityIndex)
    {
        switch (qualityIndex)
        {
        case 1:  return 2560; // 1440p
        case 2:  return 3840; // 4K
        default: return 1920; // 1080p
        }
    }
} // namespace

PDFSourcePlugin::PDFSourcePlugin()
    : CFFGLPlugin()
{
    SetMinInputs(0);
    SetMaxInputs(0);

    // File controls
    SetParamInfo(PARAM_PDF_PATH, "PDF Path", FF_TYPE_TEXT, "");
    SetParamInfof(PARAM_BROWSE, "Browse PDF", FF_TYPE_EVENT, 0.0f);
    SetParamInfof(PARAM_RELOAD, "Reload", FF_TYPE_EVENT, 0.0f);

    // Page navigation
    SetParamInfof(PARAM_PAGE, "Page", FF_TYPE_INTEGER, 1.0f);
    SetParamRange(PARAM_PAGE, 1.0f, 500.0f);
    SetParamInfof(PARAM_PREV_PAGE, "Prev Page", FF_TYPE_EVENT, 0.0f);
    SetParamInfof(PARAM_NEXT_PAGE, "Next Page", FF_TYPE_EVENT, 0.0f);
    SetParamInfof(PARAM_LOOP, "Loop", FF_TYPE_BOOLEAN, 1.0f);
    SetParamInfo(PARAM_STATUS, "Status", FF_TYPE_TEXT, "No PDF loaded");

    // Auto-play & transitions
    SetParamInfof(PARAM_AUTO_PLAY, "Auto Play", FF_TYPE_BOOLEAN, 0.0f);
    SetParamInfof(PARAM_INTERVAL, "Interval (s)", FF_TYPE_STANDARD, 0.075f);
    SetParamRange(PARAM_INTERVAL, 0.5f, 60.0f);
    SetParamInfof(PARAM_FADE_TIME, "Fade Time (s)", FF_TYPE_STANDARD, 0.1f);
    SetParamRange(PARAM_FADE_TIME, 0.0f, 5.0f);

    // Layout & scaling
    SetOptionParamInfo(PARAM_SCALE_MODE, "Scale Mode", 3, 0.0f);
    SetParamElementInfo(PARAM_SCALE_MODE, 0, "Fit", 0.0f);
    SetParamElementInfo(PARAM_SCALE_MODE, 1, "Fill", 1.0f);
    SetParamElementInfo(PARAM_SCALE_MODE, 2, "Stretch", 2.0f);

    SetParamInfof(PARAM_ZOOM, "Zoom", FF_TYPE_STANDARD, 0.18f);
    SetParamRange(PARAM_ZOOM, 0.1f, 5.0f);
    SetParamInfof(PARAM_PAN_X, "Pan X", FF_TYPE_STANDARD, 0.5f);
    SetParamRange(PARAM_PAN_X, -1.0f, 1.0f);
    SetParamInfof(PARAM_PAN_Y, "Pan Y", FF_TYPE_STANDARD, 0.5f);
    SetParamRange(PARAM_PAN_Y, -1.0f, 1.0f);

    // Background & quality
    SetParamInfof(PARAM_TRANSPARENT_BG, "Transparent BG", FF_TYPE_BOOLEAN, 0.0f);
    SetParamInfof(PARAM_BG_R, "BG Red", FF_TYPE_RED, 1.0f);
    SetParamInfof(PARAM_BG_G, "BG Green", FF_TYPE_GREEN, 1.0f);
    SetParamInfof(PARAM_BG_B, "BG Blue", FF_TYPE_BLUE, 1.0f);

    SetOptionParamInfo(PARAM_QUALITY, "Quality", 3, 0.0f);
    SetParamElementInfo(PARAM_QUALITY, 0, "1080p", 0.0f);
    SetParamElementInfo(PARAM_QUALITY, 1, "1440p", 1.0f);
    SetParamElementInfo(PARAM_QUALITY, 2, "4K", 2.0f);

    // Parameter groups for clean UI inside Resolume Arena
    SetParamGroup(PARAM_PDF_PATH, "File");
    SetParamGroup(PARAM_BROWSE, "File");
    SetParamGroup(PARAM_RELOAD, "File");

    SetParamGroup(PARAM_PAGE, "Pages");
    SetParamGroup(PARAM_PREV_PAGE, "Pages");
    SetParamGroup(PARAM_NEXT_PAGE, "Pages");
    SetParamGroup(PARAM_LOOP, "Pages");
    SetParamGroup(PARAM_STATUS, "Pages");

    SetParamGroup(PARAM_AUTO_PLAY, "Playback");
    SetParamGroup(PARAM_INTERVAL, "Playback");
    SetParamGroup(PARAM_FADE_TIME, "Playback");

    SetParamGroup(PARAM_SCALE_MODE, "Layout");
    SetParamGroup(PARAM_ZOOM, "Layout");
    SetParamGroup(PARAM_PAN_X, "Layout");
    SetParamGroup(PARAM_PAN_Y, "Layout");

    SetParamGroup(PARAM_TRANSPARENT_BG, "Background");
    SetParamGroup(PARAM_BG_R, "Background");
    SetParamGroup(PARAM_BG_G, "Background");
    SetParamGroup(PARAM_BG_B, "Background");
    SetParamGroup(PARAM_QUALITY, "Background");

    // Note: Keep our own real-unit defaults because FFGL SetParamInfof clamps defaults to 0..1.
    m_intervalSec = 5.0f;
    m_fadeTimeSec = 0.5f;
    m_zoom = 1.0f;
    m_panX = 0.0f;
    m_panY = 0.0f;
    m_pageParam = 1.0f;
}

PDFSourcePlugin::~PDFSourcePlugin()
{
    StopWorker();
}

FFResult PDFSourcePlugin::InitGL(const FFGLViewportStruct* vp)
{
    if (vp)
    {
        m_viewportW = static_cast<int>(vp->width);
        m_viewportH = static_cast<int>(vp->height);
    }

    if (!m_shader.Compile(kVertexShader, kFragmentShader))
    {
        DeInitGL();
        return FF_FAIL;
    }

    if (!m_quad.Initialise())
    {
        DeInitGL();
        return FF_FAIL;
    }

    glGenTextures(1, &m_currTex);
    glGenTextures(1, &m_prevTex);
    ResetPlaceholderTextures();

    m_lastFrameTime = std::chrono::steady_clock::now();
    m_lastAutoAdvanceTime = m_lastFrameTime;
    m_hasFrameTime = true;

    StartWorker();

    // If a path was restored from a saved Resolume composition before InitGL, load it now.
    if (!m_pdfPath.empty())
    {
        RequestLoad(m_pdfPath);
    }

    return CFFGLPlugin::InitGL(vp);
}

FFResult PDFSourcePlugin::DeInitGL()
{
    StopWorker();

    if (m_currTex != 0)
    {
        glDeleteTextures(1, &m_currTex);
        m_currTex = 0;
    }
    if (m_prevTex != 0)
    {
        glDeleteTextures(1, &m_prevTex);
        m_prevTex = 0;
    }
    m_hasCurrTex = false;
    m_hasPrevTex = false;

    m_shader.FreeGLResources();
    m_quad.Release();

    return CFFGLPlugin::DeInitGL();
}

FFResult PDFSourcePlugin::Resize(const FFGLViewportStruct* vp)
{
    if (vp)
    {
        m_viewportW = static_cast<int>(vp->width);
        m_viewportH = static_cast<int>(vp->height);
    }
    return CFFGLPlugin::Resize(vp);
}

FFResult PDFSourcePlugin::ProcessOpenGL(ProcessOpenGLStruct* pGL)
{
    (void)pGL;

    // 1. Track monotonic delta time for Auto Play & crossfade transitions.
    const auto now = std::chrono::steady_clock::now();
    float dt = 0.0f;
    if (m_hasFrameTime)
    {
        dt = std::chrono::duration<float>(now - m_lastFrameTime).count();
        dt = std::clamp(dt, 0.0f, 0.25f);
    }
    m_lastFrameTime = now;
    m_hasFrameTime = true;

    // 2. Pull any pending status or rasterized page from the background worker.
    {
        std::lock_guard<std::mutex> lock(m_resultMutex);
        if (m_hasPendingStatus)
        {
            m_statusText = m_pendingStatus;
            m_hasPendingStatus = false;
        }
        if (m_hasPendingBitmap)
        {
            m_loadedPageCount = m_pendingPageCount;
            if (m_pendingBitmap.valid())
            {
                const bool pageChanged = (m_displayedPageIndex != m_pendingBitmap.pageIndex);
                if (m_hasCurrTex && pageChanged && m_fadeTimeSec > 0.01f)
                {
                    SwapTexturesForTransition();
                    m_fadeProgress = 0.0f;
                }
                else
                {
                    m_fadeProgress = 1.0f;
                }

                UploadBitmapToTexture(m_currTex, m_pendingBitmap);
                m_currTexW = m_pendingBitmap.width;
                m_currTexH = m_pendingBitmap.height;
                m_hasCurrTex = true;
                m_displayedPageIndex = m_pendingBitmap.pageIndex;
                m_targetPageIndex = m_pendingBitmap.pageIndex;
                m_pageParam = static_cast<float>(m_pendingBitmap.pageIndex + 1);
                m_statusText = FormatStatus(m_pendingBitmap.pageIndex + 1, m_loadedPageCount);
            }
            else if (m_loadedPageCount <= 0)
            {
                m_hasCurrTex = false;
                m_hasPrevTex = false;
                m_displayedPageIndex = -1;
            }
            m_hasPendingBitmap = false;
        }
    }

    // 3. Advance crossfade animation.
    if (m_fadeProgress < 1.0f)
    {
        if (m_fadeTimeSec <= 0.001f)
            m_fadeProgress = 1.0f;
        else
            m_fadeProgress = std::min(1.0f, m_fadeProgress + dt / m_fadeTimeSec);
    }

    // 4. Advance Auto Play slideshow.
    if (m_autoPlay && m_loadedPageCount > 1)
    {
        const float elapsed = std::chrono::duration<float>(now - m_lastAutoAdvanceTime).count();
        if (elapsed >= std::max(0.5f, m_intervalSec))
        {
            m_lastAutoAdvanceTime = now;
            StepPage(1);
        }
    }

    // 5. Save OpenGL state so we never corrupt Resolume's pipeline.
    GLint prevViewport[4] = { 0, 0, 0, 0 };
    glGetIntegerv(GL_VIEWPORT, prevViewport);

    GLint prevActiveTex = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prevActiveTex);

    glActiveTexture(GL_TEXTURE0);
    GLint prevTex0 = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex0);

    glActiveTexture(GL_TEXTURE1);
    GLint prevTex1 = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex1);

    const GLboolean prevBlend = glIsEnabled(GL_BLEND);

    // 6. Bind shader and draw fullscreen quad.
    const int vpW = std::max(1, prevViewport[2] > 0 ? prevViewport[2] : m_viewportW);
    const int vpH = std::max(1, prevViewport[3] > 0 ? prevViewport[3] : m_viewportH);
    const float viewAspect = static_cast<float>(vpW) / static_cast<float>(vpH);
    const float currAspect = (m_currTexH > 0) ? (static_cast<float>(m_currTexW) / static_cast<float>(m_currTexH)) : viewAspect;
    const float prevAspect = (m_prevTexH > 0) ? (static_cast<float>(m_prevTexW) / static_cast<float>(m_prevTexH)) : viewAspect;

    glDisable(GL_BLEND);

    ScopedShaderBinding shaderBinding(m_shader.GetGLID());

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_currTex);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_prevTex);

    m_shader.Set("uCurrTex", 0);
    m_shader.Set("uPrevTex", 1);
    m_shader.Set("uHasCurr", m_hasCurrTex ? 1.0f : 0.0f);
    m_shader.Set("uHasPrev", m_hasPrevTex ? 1.0f : 0.0f);
    m_shader.Set("uCurrAspect", currAspect);
    m_shader.Set("uPrevAspect", prevAspect);
    m_shader.Set("uViewportAspect", viewAspect);
    m_shader.Set("uScaleMode", static_cast<float>(m_scaleMode));
    m_shader.Set("uZoom", m_zoom);
    m_shader.Set("uPan", m_panX, m_panY);
    m_shader.Set("uFade", m_fadeProgress);
    m_shader.Set("uTransparentBG", m_transparentBg ? 1.0f : 0.0f);
    m_shader.Set("uBgColor", m_bgR, m_bgG, m_bgB);

    m_quad.Draw();

    // 7. Restore OpenGL state.
    if (prevBlend)
        glEnable(GL_BLEND);
    else
        glDisable(GL_BLEND);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTex1));
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTex0));
    glActiveTexture(static_cast<GLenum>(prevActiveTex));
    glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);

    return FF_SUCCESS;
}

FFResult PDFSourcePlugin::SetFloatParameter(unsigned int dwIndex, float value)
{
    switch (dwIndex)
    {
    case PARAM_BROWSE:
        if (value > 0.5f)
        {
            const std::string chosen = PdfRenderer::OpenPdfFileDialog(m_pdfPath);
            if (!chosen.empty())
            {
                m_pdfPath = chosen;
                m_targetPageIndex = 0;
                m_pageParam = 1.0f;
                RequestLoad(m_pdfPath);
            }
        }
        return FF_SUCCESS;

    case PARAM_RELOAD:
        if (value > 0.5f)
        {
            RequestReload();
        }
        return FF_SUCCESS;

    case PARAM_PAGE:
        SetTargetPage(static_cast<int>(std::round(value)));
        return FF_SUCCESS;

    case PARAM_PREV_PAGE:
        if (value > 0.5f)
        {
            StepPage(-1);
        }
        return FF_SUCCESS;

    case PARAM_NEXT_PAGE:
        if (value > 0.5f)
        {
            StepPage(1);
        }
        return FF_SUCCESS;

    case PARAM_LOOP:
        m_loop = (value > 0.5f);
        return FF_SUCCESS;

    case PARAM_AUTO_PLAY:
    {
        const bool enable = (value > 0.5f);
        if (enable && !m_autoPlay)
        {
            m_lastAutoAdvanceTime = std::chrono::steady_clock::now();
        }
        m_autoPlay = enable;
        return FF_SUCCESS;
    }

    case PARAM_INTERVAL:
        m_intervalSec = std::clamp(value, 0.5f, 60.0f);
        return FF_SUCCESS;

    case PARAM_FADE_TIME:
        m_fadeTimeSec = std::clamp(value, 0.0f, 5.0f);
        return FF_SUCCESS;

    case PARAM_SCALE_MODE:
        m_scaleMode = std::clamp(static_cast<int>(std::round(value)), 0, 2);
        return FF_SUCCESS;

    case PARAM_ZOOM:
        m_zoom = std::clamp(value, 0.1f, 5.0f);
        return FF_SUCCESS;

    case PARAM_PAN_X:
        m_panX = std::clamp(value, -1.0f, 1.0f);
        return FF_SUCCESS;

    case PARAM_PAN_Y:
        m_panY = std::clamp(value, -1.0f, 1.0f);
        return FF_SUCCESS;

    case PARAM_TRANSPARENT_BG:
    {
        const bool next = (value > 0.5f);
        if (next != m_transparentBg)
        {
            m_transparentBg = next;
            if (m_loadedPageCount > 0)
                RequestRenderCurrentPage(true);
        }
        return FF_SUCCESS;
    }

    case PARAM_BG_R:
        if (std::fabs(value - m_bgR) > 0.004f)
        {
            m_bgR = std::clamp(value, 0.0f, 1.0f);
            if (!m_transparentBg && m_loadedPageCount > 0)
                RequestRenderCurrentPage(true);
        }
        return FF_SUCCESS;

    case PARAM_BG_G:
        if (std::fabs(value - m_bgG) > 0.004f)
        {
            m_bgG = std::clamp(value, 0.0f, 1.0f);
            if (!m_transparentBg && m_loadedPageCount > 0)
                RequestRenderCurrentPage(true);
        }
        return FF_SUCCESS;

    case PARAM_BG_B:
        if (std::fabs(value - m_bgB) > 0.004f)
        {
            m_bgB = std::clamp(value, 0.0f, 1.0f);
            if (!m_transparentBg && m_loadedPageCount > 0)
                RequestRenderCurrentPage(true);
        }
        return FF_SUCCESS;

    case PARAM_QUALITY:
    {
        const int nextQ = std::clamp(static_cast<int>(std::round(value)), 0, 2);
        if (nextQ != m_qualityIndex)
        {
            m_qualityIndex = nextQ;
            if (m_loadedPageCount > 0)
                RequestRenderCurrentPage(true);
        }
        return FF_SUCCESS;
    }

    default:
        return FF_FAIL;
    }
}

float PDFSourcePlugin::GetFloatParameter(unsigned int dwIndex)
{
    switch (dwIndex)
    {
    case PARAM_BROWSE:         return 0.0f;
    case PARAM_RELOAD:         return 0.0f;
    case PARAM_PAGE:           return m_pageParam;
    case PARAM_PREV_PAGE:      return 0.0f;
    case PARAM_NEXT_PAGE:      return 0.0f;
    case PARAM_LOOP:           return m_loop ? 1.0f : 0.0f;
    case PARAM_AUTO_PLAY:      return m_autoPlay ? 1.0f : 0.0f;
    case PARAM_INTERVAL:       return m_intervalSec;
    case PARAM_FADE_TIME:      return m_fadeTimeSec;
    case PARAM_SCALE_MODE:     return static_cast<float>(m_scaleMode);
    case PARAM_ZOOM:           return m_zoom;
    case PARAM_PAN_X:          return m_panX;
    case PARAM_PAN_Y:          return m_panY;
    case PARAM_TRANSPARENT_BG: return m_transparentBg ? 1.0f : 0.0f;
    case PARAM_BG_R:           return m_bgR;
    case PARAM_BG_G:           return m_bgG;
    case PARAM_BG_B:           return m_bgB;
    case PARAM_QUALITY:        return static_cast<float>(m_qualityIndex);
    default:                   return 0.0f;
    }
}

FFResult PDFSourcePlugin::SetTextParameter(unsigned int index, const char* value)
{
    if (index == PARAM_PDF_PATH)
    {
        const std::string newPath = value ? value : "";
        if (newPath != m_pdfPath)
        {
            m_pdfPath = newPath;
            m_targetPageIndex = 0;
            m_pageParam = 1.0f;
            if (m_workerRunning)
            {
                RequestLoad(m_pdfPath);
            }
        }
        return FF_SUCCESS;
    }

    // Must return FF_SUCCESS for read-only TEXT parameters or Resolume refuses to instantiate!
    if (index == PARAM_STATUS)
    {
        return FF_SUCCESS;
    }

    return FF_SUCCESS;
}

char* PDFSourcePlugin::GetTextParameter(unsigned int index)
{
    if (index == PARAM_PDF_PATH)
    {
        return const_cast<char*>(m_pdfPath.c_str());
    }
    if (index == PARAM_STATUS)
    {
        return const_cast<char*>(m_statusText.c_str());
    }
    return const_cast<char*>("");
}

void PDFSourcePlugin::StartWorker()
{
    std::lock_guard<std::mutex> lock(m_workerMutex);
    if (m_workerRunning)
        return;
    m_workerRunning = true;
    m_worker = std::thread(&PDFSourcePlugin::WorkerLoop, this);
}

void PDFSourcePlugin::StopWorker()
{
    {
        std::lock_guard<std::mutex> lock(m_workerMutex);
        if (!m_workerRunning)
            return;
        m_workerRunning = false;
        m_hasRequest = false;
    }
    m_workerCv.notify_all();
    if (m_worker.joinable())
    {
        m_worker.join();
    }
}

void PDFSourcePlugin::RequestLoad(const std::string& path)
{
    {
        std::lock_guard<std::mutex> lock(m_workerMutex);
        m_pendingRequest = RenderRequest{};
        m_pendingRequest.loadFile = true;
        m_pendingRequest.filePath = path;
        m_pendingRequest.pageIndex = m_targetPageIndex;
        m_pendingRequest.config = BuildRenderConfig();
        m_pendingRequest.generation = ++m_generation;
        m_hasRequest = true;
    }
    UpdateStatusText(path.empty() ? "No PDF loaded" : "Loading PDF...");
    m_workerCv.notify_one();
}

void PDFSourcePlugin::RequestReload()
{
    if (m_pdfPath.empty())
        return;
    {
        std::lock_guard<std::mutex> lock(m_workerMutex);
        m_pendingRequest = RenderRequest{};
        m_pendingRequest.reloadFile = true;
        m_pendingRequest.filePath = m_pdfPath;
        m_pendingRequest.pageIndex = m_targetPageIndex;
        m_pendingRequest.config = BuildRenderConfig();
        m_pendingRequest.generation = ++m_generation;
        m_hasRequest = true;
    }
    UpdateStatusText("Reloading PDF...");
    m_workerCv.notify_one();
}

void PDFSourcePlugin::RequestRenderCurrentPage(bool bumpGeneration)
{
    {
        std::lock_guard<std::mutex> lock(m_workerMutex);
        m_pendingRequest = RenderRequest{};
        m_pendingRequest.pageIndex = m_targetPageIndex;
        m_pendingRequest.config = BuildRenderConfig();
        m_pendingRequest.generation = bumpGeneration ? ++m_generation : m_generation.load();
        m_hasRequest = true;
    }
    m_workerCv.notify_one();
}

void PDFSourcePlugin::WorkerLoop()
{
    while (true)
    {
        RenderRequest req;
        {
            std::unique_lock<std::mutex> lock(m_workerMutex);
            m_workerCv.wait(lock, [this]() { return !m_workerRunning || m_hasRequest; });
            if (!m_workerRunning)
                break;
            req = m_pendingRequest;
            m_hasRequest = false;
        }

        if (req.loadFile)
        {
            if (req.filePath.empty())
            {
                m_renderer.Close();
                std::lock_guard<std::mutex> lock(m_resultMutex);
                m_pendingBitmap = PdfPageBitmap{};
                m_pendingPageCount = 0;
                m_hasPendingBitmap = true;
                m_pendingStatus = "No PDF loaded";
                m_hasPendingStatus = true;
                continue;
            }

            if (!m_renderer.LoadFile(req.filePath))
            {
                std::lock_guard<std::mutex> lock(m_resultMutex);
                m_pendingBitmap = PdfPageBitmap{};
                m_pendingPageCount = 0;
                m_hasPendingBitmap = true;
                const std::string err = m_renderer.GetLastError();
                m_pendingStatus = err.empty() ? "Failed to open PDF" : err;
                m_hasPendingStatus = true;
                continue;
            }
        }
        else if (req.reloadFile)
        {
            if (!m_renderer.Reload())
            {
                std::lock_guard<std::mutex> lock(m_resultMutex);
                m_pendingBitmap = PdfPageBitmap{};
                m_pendingPageCount = 0;
                m_hasPendingBitmap = true;
                const std::string err = m_renderer.GetLastError();
                m_pendingStatus = err.empty() ? "Reload failed" : err;
                m_hasPendingStatus = true;
                continue;
            }
        }

        if (!m_renderer.IsLoaded())
            continue;

        // Skip stale request if a newer one arrived while loading
        if (req.generation != m_generation.load())
            continue;

        PdfPageBitmap bitmap;
        const bool ok = m_renderer.RenderPage(req.pageIndex, req.config, bitmap);

        if (req.generation != m_generation.load())
            continue;

        std::lock_guard<std::mutex> lock(m_resultMutex);
        m_pendingPageCount = m_renderer.GetPageCount();
        if (ok)
        {
            m_pendingBitmap = std::move(bitmap);
            m_hasPendingBitmap = true;
            m_pendingStatus = FormatStatus(m_pendingBitmap.pageIndex + 1, m_pendingPageCount);
            m_hasPendingStatus = true;
        }
        else
        {
            const std::string err = m_renderer.GetLastError();
            m_pendingStatus = err.empty() ? "Render failed" : err;
            m_hasPendingStatus = true;
        }
    }
}

void PDFSourcePlugin::SetTargetPage(int oneBasedPage)
{
    const int clampedOneBased = std::max(1, oneBasedPage);
    if (m_loadedPageCount > 0)
    {
        const int nextIndex = std::clamp(clampedOneBased - 1, 0, m_loadedPageCount - 1);
        m_pageParam = static_cast<float>(nextIndex + 1);
        if (nextIndex != m_targetPageIndex)
        {
            m_targetPageIndex = nextIndex;
            m_lastAutoAdvanceTime = std::chrono::steady_clock::now();
            RequestRenderCurrentPage(true);
        }
    }
    else
    {
        m_pageParam = static_cast<float>(clampedOneBased);
        m_targetPageIndex = clampedOneBased - 1;
    }
}

void PDFSourcePlugin::StepPage(int delta)
{
    if (m_loadedPageCount <= 0)
        return;

    int next = m_targetPageIndex + delta;
    if (m_loop)
    {
        next %= m_loadedPageCount;
        if (next < 0)
            next += m_loadedPageCount;
    }
    else
    {
        next = std::clamp(next, 0, m_loadedPageCount - 1);
    }

    if (next != m_targetPageIndex)
    {
        m_targetPageIndex = next;
        m_pageParam = static_cast<float>(next + 1);
        m_lastAutoAdvanceTime = std::chrono::steady_clock::now();
        RequestRenderCurrentPage(true);
    }
}

PdfRenderConfig PDFSourcePlugin::BuildRenderConfig() const
{
    PdfRenderConfig cfg;
    cfg.maxDimension = QualityIndexToMaxDim(m_qualityIndex);
    cfg.transparentBg = m_transparentBg;
    cfg.bgR = static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(m_bgR * 255.0f)), 0, 255));
    cfg.bgG = static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(m_bgG * 255.0f)), 0, 255));
    cfg.bgB = static_cast<uint8_t>(std::clamp(static_cast<int>(std::round(m_bgB * 255.0f)), 0, 255));
    return cfg;
}

void PDFSourcePlugin::UpdateStatusText(const std::string& text)
{
    std::lock_guard<std::mutex> lock(m_resultMutex);
    m_pendingStatus = text;
    m_hasPendingStatus = true;
}

void PDFSourcePlugin::UploadBitmapToTexture(GLuint texId, const PdfPageBitmap& bmp)
{
    if (texId == 0 || !bmp.valid())
        return;

    GLint prevTex = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex);

    glBindTexture(GL_TEXTURE_2D, texId);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, bmp.width, bmp.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, bmp.rgbaPixels.data());

    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTex));
}

void PDFSourcePlugin::SwapTexturesForTransition()
{
    std::swap(m_currTex, m_prevTex);
    std::swap(m_currTexW, m_prevTexW);
    std::swap(m_currTexH, m_prevTexH);
    m_hasPrevTex = m_hasCurrTex;
}

void PDFSourcePlugin::ResetPlaceholderTextures()
{
    const uint8_t transparentPixel[4] = { 0, 0, 0, 0 };
    GLint prevTex = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTex);

    for (GLuint tex : { m_currTex, m_prevTex })
    {
        if (tex == 0)
            continue;
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, transparentPixel);
    }

    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTex));
    m_hasCurrTex = false;
    m_hasPrevTex = false;
}
