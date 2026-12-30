#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

struct PdfPageBitmap
{
    int width = 0;
    int height = 0;
    int pageIndex = -1;
    // Tightly packed RGBA8888 pixels, bottom-up for direct OpenGL glTexImage2D upload.
    std::vector<uint8_t> rgbaPixels;
    bool valid() const { return width > 0 && height > 0 && rgbaPixels.size() == static_cast<size_t>(width) * height * 4; }
};

struct PdfRenderConfig
{
    int maxDimension = 1920; // 1920 (1080p), 2560 (1440p), or 3840 (4K)
    bool transparentBg = false;
    uint8_t bgR = 255;
    uint8_t bgG = 255;
    uint8_t bgB = 255;
};

/**
 * Thread-safe PDF document loader and page rasterizer built on the
 * native Windows 10/11 Windows.Data.Pdf (C++/WinRT) API.
 *
 * Requires zero external DLLs or third-party PDF libraries.
 */
class PdfRenderer
{
public:
    PdfRenderer();
    ~PdfRenderer();

    PdfRenderer(const PdfRenderer&) = delete;
    PdfRenderer& operator=(const PdfRenderer&) = delete;

    // Loads a PDF file from a UTF-8 filesystem path. Returns true on success.
    bool LoadFile(const std::string& utf8Path);

    // Reloads the currently opened file (useful if the PDF was updated on disk).
    bool Reload();

    // Closes any open document and resets state.
    void Close();

    bool IsLoaded() const;
    int GetPageCount() const;
    std::string GetLoadedPath() const;
    std::string GetLastError() const;

    // Renders a 0-based page index into an RGBA8888 bottom-up bitmap.
    // Safe to call from a background worker thread.
    bool RenderPage(int pageIndex, const PdfRenderConfig& config, PdfPageBitmap& outBitmap);

    // Opens a native Windows file dialog allowing the user to pick a .pdf file.
    // Returns UTF-8 path, or empty string if cancelled.
    static std::string OpenPdfFileDialog(const std::string& initialPathUtf8);

private:
    struct Impl;
    Impl* m_impl = nullptr;
    mutable std::mutex m_mutex;
};
