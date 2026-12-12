#include "../hdr/updater.h"
#include "../hdr/config.h"
#include "../hdr/toasts.h"

#include <Windows.h>
#include <winhttp.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>

#pragma comment(lib, "winhttp.lib")

namespace
{
    std::atomic_bool gStarted{ false };

    bool HttpGet(const wchar_t* host, const std::wstring& path, std::string& output, const wchar_t* accept)
    {
        HINTERNET session = WinHttpOpen(L"hp117s-menu-updater/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!session)
            return false;
        HINTERNET connection = WinHttpConnect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
        HINTERNET request = connection
            ? WinHttpOpenRequest(connection, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
            : nullptr;
        bool ok = false;
        if (request)
        {
            std::wstring headers = L"User-Agent: hp117s-menu-updater\r\nAccept: ";
            headers += accept;
            headers += L"\r\n";
            if (WinHttpAddRequestHeaders(request, headers.c_str(), static_cast<DWORD>(-1L), WINHTTP_ADDREQ_FLAG_ADD) &&
                WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(request, nullptr))
            {
                DWORD status = 0;
                DWORD statusSize = sizeof(status);
                WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
                ok = status >= 200 && status < 300;
                char buffer[4096];
                DWORD bytesRead = 0;
                while (ok && WinHttpReadData(request, buffer, sizeof(buffer), &bytesRead) && bytesRead)
                    output.append(buffer, bytesRead);
            }
        }
        if (request) WinHttpCloseHandle(request);
        if (connection) WinHttpCloseHandle(connection);
        WinHttpCloseHandle(session);
        return ok;
    }

    std::string JsonString(const std::string& json, const char* key)
    {
        const std::string marker = std::string("\"") + key + "\":\"";
        const size_t start = json.find(marker);
        if (start == std::string::npos)
            return {};
        const size_t valueStart = start + marker.size();
        const size_t valueEnd = json.find('"', valueStart);
        return valueEnd == std::string::npos ? std::string{} : json.substr(valueStart, valueEnd - valueStart);
    }

    bool DownloadLatest(HMODULE module, const std::string& tag)
    {
        char modulePath[MAX_PATH]{};
        if (!GetModuleFileNameA(module, modulePath, sizeof(modulePath)))
            return false;
        char* slash = std::strrchr(modulePath, '\\');
        if (!slash)
            return false;
        slash[1] = '\0';
        std::string destination(modulePath);
        destination += "hpsInternalMenu.dll.update";

        std::string binary;
        const std::wstring path = L"/co6741/hpsCheatMenu/releases/download/" +
            std::wstring(tag.begin(), tag.end()) + L"/hpsInternalMenu.dll";
        if (!HttpGet(L"github.com", path, binary, L"application/octet-stream") || binary.empty())
            return false;

        std::ofstream file(destination, std::ios::binary | std::ios::trunc);
        if (!file)
            return false;
        file.write(binary.data(), static_cast<std::streamsize>(binary.size()));
        return file.good();
    }
}

namespace Updater
{
    void Start(HMODULE module)
    {
        if (!Config::auto_update || !module || gStarted.exchange(true))
            return;

        std::thread([module]() {
            std::string release;
            if (!HttpGet(L"api.github.com", L"/repos/co6741/hpsCheatMenu/releases/latest", release,
                L"application/vnd.github+json"))
                return;

            const std::string tag = JsonString(release, "tag_name");
            if (tag.empty() || tag == kCurrentVersion)
                return;

            if (DownloadLatest(module, tag))
            Toasts::Push(Toasts::Type::Success, "Update ready", "Restart and replace hpsInternalMenu.dll.update.", 6.0f);
            else
                Toasts::Push(Toasts::Type::Warning, "Update found", "Download failed; check GitHub Releases.", 5.0f);
        }).detach();
    }
}
