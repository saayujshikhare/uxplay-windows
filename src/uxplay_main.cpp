#include "uxplay_api.h"

#ifdef _WIN32
#include <windows.h>
#include <string>

namespace {
std::wstring executableDirectory()
{
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(
            nullptr,
            buffer.data(),
            static_cast<DWORD>(buffer.size())
        );
        if (length == 0) {
            return {};
        }
        if (static_cast<size_t>(length) < buffer.size()) {
            buffer.resize(length);
            break;
        }
        if (buffer.size() >= 32768) {
            buffer.resize(length);
            break;
        }
        buffer.resize(buffer.size() * 2);
    }

    const size_t slash = buffer.find_last_of(L"\\/");
    if (slash == std::wstring::npos) {
        return {};
    }
    return buffer.substr(0, slash);
}

std::wstring joinPath(const std::wstring &base, const wchar_t *relative)
{
    return base + L"\\" + relative;
}

void setEnvironment(const wchar_t *name, const std::wstring &value)
{
    SetEnvironmentVariableW(name, value.c_str());
}

void prependToPath(const std::wstring &directory)
{
    std::wstring existing;
    const DWORD needed = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    if (needed > 0) {
        existing.resize(needed);
        const DWORD length = GetEnvironmentVariableW(
            L"PATH",
            existing.data(),
            needed
        );
        if (length == 0 || length >= needed) {
            existing.clear();
        } else {
            existing.resize(length);
        }
    }

    const std::wstring path =
        existing.empty() ? directory : directory + L";" + existing;
    SetEnvironmentVariableW(L"PATH", path.c_str());
}

// Use the GStreamer runtime that sits next to uxplay.exe, matching the GUI.
// When uxplay.exe is run from a plain build folder, leave the environment
// alone so a development GStreamer installation can still be used.
void configureBundledRuntime()
{
    const std::wstring appDir = executableDirectory();
    if (appDir.empty()) {
        return;
    }

    prependToPath(appDir);

    const std::wstring gstPluginDir = joinPath(appDir, L"lib\\gstreamer-1.0");
    const DWORD attributes = GetFileAttributesW(gstPluginDir.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES
        || (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        return;
    }

    const std::wstring gstScanner =
        joinPath(appDir, L"libexec\\gstreamer-1.0\\gst-plugin-scanner.exe");
    setEnvironment(L"GST_PLUGIN_PATH", gstPluginDir);
    setEnvironment(L"GST_PLUGIN_PATH_1_0", gstPluginDir);
    setEnvironment(L"GST_PLUGIN_SYSTEM_PATH", gstPluginDir);
    setEnvironment(L"GST_PLUGIN_SYSTEM_PATH_1_0", gstPluginDir);
    setEnvironment(L"GST_PLUGIN_SCANNER", gstScanner);
    setEnvironment(L"GST_PLUGIN_SCANNER_1_0", gstScanner);
    setEnvironment(L"GIO_EXTRA_MODULES", joinPath(appDir, L"lib\\gio\\modules"));
    setEnvironment(L"FONTCONFIG_PATH", joinPath(appDir, L"etc\\fonts"));
    SetEnvironmentVariableW(L"GST_DEBUG_NO_COLOR", L"1");
}
} // namespace
#endif

int main(int argc, char *argv[])
{
#ifdef _WIN32
    configureBundledRuntime();
    SetConsoleOutputCP(CP_UTF8);
#endif
    return start_uxplay(argc, argv);
}
