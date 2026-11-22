#include "Runtime/Online/HTTP/Public/HttpClient.h"
#include "Runtime/Core/Public/Containers/StringConv.h"

#include <Windows.h>
#include <winhttp.h>

#include <memory>

namespace
{
    constexpr int32 TimeoutMilliseconds = 5000;

    struct FInternetHandleDeleter
    {
        void operator()(HINTERNET Handle) const
        {
            WinHttpCloseHandle(Handle);
        }
    };

    using FInternetHandle = std::unique_ptr<void, FInternetHandleDeleter>;
}

FHttpResponse FHttpClient::Post(const std::string& Url, const std::vector<std::string>& Headers, const std::string& Body)
{
    FHttpResponse Response;

    std::wstring WideUrl = FStringConv::ToWide(Url);
    URL_COMPONENTS Components = {};
    wchar_t Host[256] = {};
    wchar_t Path[2048] = {};
    Components.dwStructSize = sizeof(Components);
    Components.lpszHostName = Host;
    Components.dwHostNameLength = static_cast<DWORD>(std::size(Host));
    Components.lpszUrlPath = Path;
    Components.dwUrlPathLength = static_cast<DWORD>(std::size(Path));
    Components.dwExtraInfoLength = 1;

    if (!WinHttpCrackUrl(WideUrl.c_str(), 0, 0, &Components))
    {
        return Response;
    }

    std::wstring Target(Path, Components.dwUrlPathLength);
    if (Components.lpszExtraInfo != nullptr)
    {
        Target.append(Components.lpszExtraInfo, Components.dwExtraInfoLength);
    }

    const FInternetHandle Session(WinHttpOpen(L"FortExternalServer", WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!Session)
    {
        return Response;
    }

    WinHttpSetTimeouts(Session.get(), TimeoutMilliseconds, TimeoutMilliseconds, TimeoutMilliseconds, TimeoutMilliseconds);

    const FInternetHandle Connection(WinHttpConnect(Session.get(), Host, Components.nPort, 0));
    const DWORD Flags = Components.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    const FInternetHandle Request(Connection ? WinHttpOpenRequest(Connection.get(), L"POST", Target.c_str(), nullptr, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, Flags) : nullptr);

    if (!Request)
    {
        return Response;
    }

    std::wstring HeaderBlock;
    for (const std::string& Header : Headers)
    {
        HeaderBlock += FStringConv::ToWide(Header) + L"\r\n";
    }

    if (!WinHttpSendRequest(Request.get(), HeaderBlock.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : HeaderBlock.c_str(), static_cast<DWORD>(-1L),
        const_cast<char*>(Body.data()), static_cast<DWORD>(Body.size()), static_cast<DWORD>(Body.size()), 0) || !WinHttpReceiveResponse(Request.get(), nullptr))
    {
        return Response;
    }

    DWORD StatusCode = 0;
    DWORD StatusSize = sizeof(StatusCode);
    WinHttpQueryHeaders(Request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &StatusCode, &StatusSize,
        WINHTTP_NO_HEADER_INDEX);
    Response.StatusCode = static_cast<int32>(StatusCode);

    DWORD Available = 0;
    while (WinHttpQueryDataAvailable(Request.get(), &Available) && Available > 0)
    {
        std::string Chunk(Available, '\0');
        DWORD Read = 0;
        if (!WinHttpReadData(Request.get(), Chunk.data(), Available, &Read) || Read == 0)
        {
            break;
        }

        Response.Body.append(Chunk.data(), Read);
    }

    return Response;
}
