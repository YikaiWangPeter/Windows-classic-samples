#include "stdafx.h"
#include "ServerWatcher.h"

const size_t c_bufferSize = sizeof(FILE_NOTIFY_INFORMATION) * 100;

void ServerWatcher::Initialize(
    _In_ PCWSTR path,
    _In_ std::function<void(std::list<std::wstring>&, DWORD action)> callback)
{
    _path = path;
    _notify.reset(new char[c_bufferSize]);
    _callback = callback;

    _dir.attach(CreateFile(path,
        FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
        nullptr));
    if (_dir.get() == INVALID_HANDLE_VALUE)
    {
        throw winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError()));
    }
}

winrt::Windows::Foundation::IAsyncAction ServerWatcher::ReadChangesAsync()
{
    _readTask = ReadChangesInternalAsync();
    return _readTask;
}

winrt::Windows::Foundation::IAsyncAction ServerWatcher::ReadChangesInternalAsync()
{
    co_await winrt::resume_background();

    while (true)
    {
        DWORD returned;
        winrt::check_bool(ReadDirectoryChangesW(
            _dir.get(),
            _notify.get(),
            c_bufferSize,
            TRUE, // Watch subtree
            FILE_NOTIFY_CHANGE_FILE_NAME |
            FILE_NOTIFY_CHANGE_DIR_NAME |
            FILE_NOTIFY_CHANGE_LAST_WRITE,
            &returned,
            &_overlapped,
            nullptr));

        DWORD transferred;
        if (!GetOverlappedResult(_dir.get(), &_overlapped, &transferred, TRUE))
        {
            DWORD error = GetLastError();
            if (error != ERROR_OPERATION_ABORTED)
            {
                throw winrt::hresult_error(HRESULT_FROM_WIN32(error));
            }
            break;
        }

        FILE_NOTIFY_INFORMATION* next = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(_notify.get());
        while (next != nullptr)
        {
            std::list<std::wstring> result;
            DWORD action = next->Action;

            switch (action)
            {
            case FILE_ACTION_ADDED:
                wprintf(L"[Server Watcher] File Added: %.*s\n", (int)(next->FileNameLength / sizeof(WCHAR)), next->FileName);
                break;
            case FILE_ACTION_REMOVED:
                wprintf(L"[Server Watcher] File Removed: %.*s\n", (int)(next->FileNameLength / sizeof(WCHAR)), next->FileName);
                break;
            case FILE_ACTION_MODIFIED:
                wprintf(L"[Server Watcher] File Modified: %.*s\n", (int)(next->FileNameLength / sizeof(WCHAR)), next->FileName);
                break;
            case FILE_ACTION_RENAMED_OLD_NAME:
                wprintf(L"[Server Watcher] File Renamed (Old Name): %.*s\n", (int)(next->FileNameLength / sizeof(WCHAR)), next->FileName);
                break;
            case FILE_ACTION_RENAMED_NEW_NAME:
                wprintf(L"[Server Watcher] File Renamed (New Name): %.*s\n", (int)(next->FileNameLength / sizeof(WCHAR)), next->FileName);
                break;
            default:
                wprintf(L"[Server Watcher] Unknown Action on: %.*s\n", (int)(next->FileNameLength / sizeof(WCHAR)), next->FileName);
                break;
            }

            std::wstring fullPath(_path);
            fullPath.append(L"\"");
            fullPath.append(std::wstring_view(next->FileName, next->FileNameLength / sizeof(wchar_t)));
            result.push_back(fullPath);

            // For renames, the next entry is the new name, so we add it to the same list.
            if (action == FILE_ACTION_RENAMED_OLD_NAME)
            {
                FILE_NOTIFY_INFORMATION* next_rename = nullptr;
                if (next->NextEntryOffset) {
                    next_rename = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(reinterpret_cast<char*>(next) + next->NextEntryOffset);
                }

                if (next_rename && next_rename->Action == FILE_ACTION_RENAMED_NEW_NAME)
                {
                     std::wstring fullPath_rename(_path);
                     fullPath_rename.append(L"\"");
                     fullPath_rename.append(std::wstring_view(next_rename->FileName, next_rename->FileNameLength / sizeof(wchar_t)));
                     result.push_back(fullPath_rename);
                }
            }

            _callback(result, action);

            // If we processed a rename, we already handled the NEW_NAME entry, so skip it in the loop
            if (action == FILE_ACTION_RENAMED_OLD_NAME && next->NextEntryOffset) {
                 next = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(reinterpret_cast<char*>(next) + next->NextEntryOffset);
            }

            if (next->NextEntryOffset)
            {
                next = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(reinterpret_cast<char*>(next) + next->NextEntryOffset);
            }
            else
            {
                next = nullptr;
            }
        }
    }

    wprintf(L"Server watcher exiting\n");
}

void ServerWatcher::Cancel()
{
    wprintf(L"Canceling server watcher\n");
    while (_readTask && (_readTask.Status() == winrt::AsyncStatus::Started) &&
        !CancelIoEx(_dir.get(), &_overlapped))
    {
        // Raced against the thread loop. Try again.
        Sleep(10);
    }
}
