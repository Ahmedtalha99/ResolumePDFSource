#include "PdfRenderer.h"

#include <Windows.h>
#include <commdlg.h>
#include <Unknwn.h>
#include <inspectable.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

#include <winrt/base.h>
#include <winrt/Windows.Data.Pdf.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.h>

using namespace winrt;
using namespace winrt::Windows::Data::Pdf;
using namespace winrt::Windows::Graphics::Imaging;
using namespace winrt::Windows::Storage;
using namespace winrt::Windows::Storage::Streams;

// COM interface for accessing raw bytes from Windows::Foundation::IMemoryBufferReference
struct __declspec(uuid("5b0d3235-4dba-4d44-865e-8f1d0e4fd04d")) __declspec(novtable) IMemoryBufferByteAccess : ::IUnknown
{
    virtual HRESULT __stdcall GetBuffer(uint8_t** value, uint32_t* capacity) = 0;
};

namespace
{
    std::wstring Utf8ToWide(const std::string& utf8)
    {
        if (utf8.empty())
            return {};
        const int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
        if (len <= 0)
            return {};
        std::wstring wide(static_cast<size_t>(len), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), wide.data(), len);
        return wide;
    }

    std::string WideToUtf8(const std::wstring& wide)
    {
        if (wide.empty())
            return {};
        const int len = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
        if (len <= 0)
            return {};
        std::string utf8(static_cast<size_t>(len), '\0');
        WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), utf8.data(), len, nullptr, nullptr);
        return utf8;
    }

    std::string StripSurroundingQuotes(std::string s)
    {
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
            s.erase(s.begin());
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
            s.pop_back();
        if (s.size() >= 2 && s.front() == '"' && s.back() == '"')
            s = s.substr(1, s.size() - 2);
        return s;
    }

    void EnsureWinRtInitialized()
    {
        // Calling thread may already be STA (e.g. host UI thread) or MTA (worker thread).
        // RPC_E_CHANGED_MODE means COM is already initialized on this thread, which is fine for WinRT.
        thread_local bool initialized = false;
        if (!initialized)
        {
            const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            (void)hr;
            initialized = true;
        }
    }
} // namespace

struct PdfRenderer::Impl
{
    PdfDocument document{nullptr};
    std::string loadedPathUtf8;
    std::string lastError;
    int pageCount = 0;
};

PdfRenderer::PdfRenderer()
    : m_impl(new Impl())
{
}

PdfRenderer::~PdfRenderer()
{
    Close();
    delete m_impl;
    m_impl = nullptr;
}

bool PdfRenderer::LoadFile(const std::string& rawPath)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    EnsureWinRtInitialized();

    const std::string cleanPath = StripSurroundingQuotes(rawPath);
    if (cleanPath.empty())
    {
        m_impl->document = nullptr;
        m_impl->loadedPathUtf8.clear();
        m_impl->pageCount = 0;
        m_impl->lastError = "No file selected";
        return false;
    }

    const std::wstring widePath = Utf8ToWide(cleanPath);
    try
    {
        // Normalize relative paths if any
        std::filesystem::path fsPath(widePath);
        if (!std::filesystem::exists(fsPath))
        {
            m_impl->document = nullptr;
            m_impl->loadedPathUtf8.clear();
            m_impl->pageCount = 0;
            m_impl->lastError = "File not found";
            return false;
        }
        const std::wstring absPath = std::filesystem::absolute(fsPath).wstring();

        auto file = StorageFile::GetFileFromPathAsync(absPath).get();
        auto doc = PdfDocument::LoadFromFileAsync(file).get();
        if (!doc)
        {
            m_impl->document = nullptr;
            m_impl->loadedPathUtf8.clear();
            m_impl->pageCount = 0;
            m_impl->lastError = "Failed to parse PDF";
            return false;
        }

        m_impl->document = doc;
        m_impl->pageCount = static_cast<int>(doc.PageCount());
        m_impl->loadedPathUtf8 = WideToUtf8(absPath);
        m_impl->lastError.clear();
        return m_impl->pageCount > 0;
    }
    catch (const winrt::hresult_error& ex)
    {
        m_impl->document = nullptr;
        m_impl->loadedPathUtf8.clear();
        m_impl->pageCount = 0;
        m_impl->lastError = winrt::to_string(ex.message());
        return false;
    }
    catch (const std::exception& ex)
    {
        m_impl->document = nullptr;
        m_impl->loadedPathUtf8.clear();
        m_impl->pageCount = 0;
        m_impl->lastError = ex.what();
        return false;
    }
}

bool PdfRenderer::Reload()
{
    std::string path;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        path = m_impl->loadedPathUtf8;
    }
    if (path.empty())
        return false;
    return LoadFile(path);
}

void PdfRenderer::Close()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_impl->document = nullptr;
    m_impl->loadedPathUtf8.clear();
    m_impl->lastError.clear();
    m_impl->pageCount = 0;
}

bool PdfRenderer::IsLoaded() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_impl->document != nullptr && m_impl->pageCount > 0;
}

int PdfRenderer::GetPageCount() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_impl->pageCount;
}

std::string PdfRenderer::GetLoadedPath() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_impl->loadedPathUtf8;
}

std::string PdfRenderer::GetLastError() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_impl->lastError;
}

bool PdfRenderer::RenderPage(int pageIndex, const PdfRenderConfig& config, PdfPageBitmap& outBitmap)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    EnsureWinRtInitialized();

    outBitmap = PdfPageBitmap{};
    if (!m_impl->document || m_impl->pageCount <= 0)
        return false;

    const int clampedPage = std::clamp(pageIndex, 0, m_impl->pageCount - 1);

    try
    {
        PdfPage page = m_impl->document.GetPage(static_cast<uint32_t>(clampedPage));
        const auto size = page.Size();
        const double srcW = std::max(1.0, static_cast<double>(size.Width));
        const double srcH = std::max(1.0, static_cast<double>(size.Height));
        const double maxDim = static_cast<double>(std::clamp(config.maxDimension, 256, 4096));

        const double scale = maxDim / std::max(srcW, srcH);
        const uint32_t destW = static_cast<uint32_t>(std::max(1.0, std::round(srcW * scale)));
        const uint32_t destH = static_cast<uint32_t>(std::max(1.0, std::round(srcH * scale)));

        PdfPageRenderOptions options;
        options.DestinationWidth(destW);
        options.DestinationHeight(destH);
        options.BitmapEncoderId(BitmapEncoder::PngEncoderId());
        options.IsIgnoringHighContrast(true);

        if (config.transparentBg)
        {
            options.BackgroundColor(Windows::UI::Colors::Transparent());
        }
        else
        {
            Windows::UI::Color bg;
            bg.A = 255;
            bg.R = config.bgR;
            bg.G = config.bgG;
            bg.B = config.bgB;
            options.BackgroundColor(bg);
        }

        InMemoryRandomAccessStream stream;
        page.RenderToStreamAsync(stream, options).get();
        stream.Seek(0);

        BitmapDecoder decoder = BitmapDecoder::CreateAsync(stream).get();
        SoftwareBitmap softwareBitmap = decoder.GetSoftwareBitmapAsync(
            BitmapPixelFormat::Rgba8,
            BitmapAlphaMode::Straight).get();

        const int w = softwareBitmap.PixelWidth();
        const int h = softwareBitmap.PixelHeight();
        if (w <= 0 || h <= 0)
            return false;

        BitmapBuffer buffer = softwareBitmap.LockBuffer(BitmapBufferAccessMode::Read);
        const BitmapPlaneDescription desc = buffer.GetPlaneDescription(0);
        auto reference = buffer.CreateReference();

        auto byteAccess = reference.as<IMemoryBufferByteAccess>();
        uint8_t* srcBytes = nullptr;
        uint32_t capacity = 0;
        if (FAILED(byteAccess->GetBuffer(&srcBytes, &capacity)) || !srcBytes)
            return false;

        outBitmap.width = w;
        outBitmap.height = h;
        outBitmap.pageIndex = clampedPage;
        outBitmap.rgbaPixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);

        const size_t rowBytes = static_cast<size_t>(w) * 4;
        for (int y = 0; y < h; ++y)
        {
            // Flip vertically so row 0 is at the bottom (OpenGL texture convention).
            const uint8_t* srcRow = srcBytes + static_cast<size_t>(desc.StartIndex) + static_cast<size_t>(y) * static_cast<size_t>(desc.Stride);
            uint8_t* dstRow = outBitmap.rgbaPixels.data() + static_cast<size_t>(h - 1 - y) * rowBytes;
            std::memcpy(dstRow, srcRow, rowBytes);
        }

        m_impl->lastError.clear();
        return true;
    }
    catch (const winrt::hresult_error& ex)
    {
        m_impl->lastError = winrt::to_string(ex.message());
        return false;
    }
    catch (const std::exception& ex)
    {
        m_impl->lastError = ex.what();
        return false;
    }
}

std::string PdfRenderer::OpenPdfFileDialog(const std::string& initialPathUtf8)
{
    wchar_t fileBuffer[MAX_PATH * 4] = {};
    wchar_t initialDir[MAX_PATH * 4] = {};

    if (!initialPathUtf8.empty())
    {
        try
        {
            std::filesystem::path p(Utf8ToWide(StripSurroundingQuotes(initialPathUtf8)));
            std::filesystem::path dir = p.has_parent_path() ? p.parent_path() : p;
            if (std::filesystem::exists(dir))
            {
                wcsncpy_s(initialDir, dir.wstring().c_str(), _TRUNCATE);
            }
        }
        catch (...)
        {
        }
    }

    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = GetActiveWindow();
    ofn.lpstrFilter = L"PDF Files (*.pdf)\0*.pdf\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuffer;
    ofn.nMaxFile = static_cast<DWORD>(std::size(fileBuffer));
    ofn.lpstrInitialDir = initialDir[0] ? initialDir : nullptr;
    ofn.lpstrTitle = L"Select PDF File for Resolume Arena";
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;

    if (GetOpenFileNameW(&ofn))
    {
        return WideToUtf8(fileBuffer);
    }
    return {};
}
