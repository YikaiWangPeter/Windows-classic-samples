#pragma once
#include "stdafx.h"
#include <functional>
#include <list>
#include <string>
#include <memory>

// A wrapper around ReadDirectoryChangesW to monitor the server folder.
class ServerWatcher
{
public:
    void Initialize(
        _In_ PCWSTR path,
        _In_ std::function<void(std::list<std::wstring>&, DWORD action)> callback);

    winrt::Windows::Foundation::IAsyncAction ReadChangesAsync();
    void Cancel();

private:
    winrt::Windows::Foundation::IAsyncAction ReadChangesInternalAsync();

    std::wstring _path;
    winrt::handle _dir;
    std::unique_ptr<char[]> _notify;
    OVERLAPPED _overlapped{};
    std::function<void(std::list<std::wstring>&, DWORD action)> _callback;
    winrt::Windows::Foundation::IAsyncAction _readTask{ nullptr };
};
