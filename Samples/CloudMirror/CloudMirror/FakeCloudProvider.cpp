// THIS CODE AND INFORMATION IS PROVIDED "AS IS" WITHOUT WARRANTY OF
// ANY KIND, EITHER EXPRESSED OR IMPLIED, INCLUDING BUT NOT LIMITED TO
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND/OR FITNESS FOR A
// PARTICULAR PURPOSE.
//
// Copyright (c) Microsoft Corporation. All rights reserved

#include "stdafx.h"
#include <thread>

//===============================================================
// FakeCloudProvider
// ... (rest of the file header)
//===============================================================

// This key is used so that the table of callbacks below can be
// registered/unregistered
CF_CONNECTION_KEY FakeCloudProvider::s_transferCallbackConnectionKey;
ServerWatcher FakeCloudProvider::s_serverWatcher;

// This is a list of callbacks our fake provider support. This
// class has the callback methods, which are then delegated to
// helper classes
CF_CALLBACK_REGISTRATION FakeCloudProvider::s_MirrorCallbackTable[] =
{
    { CF_CALLBACK_TYPE_FETCH_DATA, FakeCloudProvider::OnFetchData },
    { CF_CALLBACK_TYPE_CANCEL_FETCH_DATA, FakeCloudProvider::OnCancelFetchData },
    CF_CALLBACK_REGISTRATION_END
};

// Starts the Fake Cloud Provider. Returns when you press CTRL-C in the console window.
bool FakeCloudProvider::Start(_In_opt_ LPCWSTR serverFolder, _In_opt_ LPCWSTR clientFolder)
{
    auto result{ false };

    if (ProviderFolderLocations::Init(serverFolder, clientFolder))
    {
        // Stage 1: Setup
        //--------------------------------------------------------------------------------------------
        // The client folder (syncroot) must be indexed in order for states to properly display
        Utilities::AddFolderToSearchIndexer(ProviderFolderLocations::GetClientFolder());
        // Start up the task that registers and hosts the services for the shell (such as custom states, menus, etc)
        ShellServices::InitAndStartServiceTask();
        // Register the provider with the shell so that the Sync Root shows up in File Explorer
        CloudProviderRegistrar::RegisterWithShell();
        // Hook up callback methods (in this class) for transferring files between client and server
        ConnectSyncRootTransferCallbacks();
        // Create the placeholders in the client folder so the user sees something
        Placeholders::Create(ProviderFolderLocations::GetServerFolder(), L"", ProviderFolderLocations::GetClientFolder());
        
        // Initialize and start the server watcher in a background thread
        s_serverWatcher.Initialize(ProviderFolderLocations::GetServerFolder(), OnServerFileChanges);
        std::thread serverWatcherThread([]() {
            try {
                s_serverWatcher.ReadChangesAsync().get();
            } catch(...) {
                wprintf(L"Server watcher thread failed.\n");
            }
        });
        serverWatcherThread.detach();

        // Stage 2: Running
        //--------------------------------------------------------------------------------------------
        // The file watcher loop for this sample will run until the user presses Ctrl-C.
        // The file watcher will look for any changes on the files in the client (syncroot) in order
        // to let the cloud know.
        CloudProviderSyncRootWatcher::WatchAndWait();

        // Stage 3: Done Running-- caused by CTRL-C
        //--------------------------------------------------------------------------------------------
        // Unhook up those callback methods
        DisconnectSyncRootTransferCallbacks();

        //  A real sync engine should NOT unregister the sync root upon exit.
        //  This is just to demonstrate the use of StorageProviderSyncRootManager::Unregister.
        CloudProviderRegistrar::Unregister();

        // And if we got here, then this was a normally run test versus crash-o-rama
        result = true;
    }

    return result;
}

// Callback for the Server Watcher (Server-side changes)
void FakeCloudProvider::OnServerFileChanges(
    _In_ std::list<std::wstring>& changes,
    _In_ DWORD action)
{
    const std::wstring serverRoot = ProviderFolderLocations::GetServerFolder();
    const std::wstring clientRoot = ProviderFolderLocations::GetClientFolder();

    switch (action)
    {
    case FILE_ACTION_ADDED:
    {
        wprintf(L"[Server Callback] Action: ADDED\n");
        for (const auto& serverPath : changes)
        {
            wprintf(L"  -> Creating placeholder for %s\n", serverPath.c_str());
            Placeholders::CreateSinglePlaceholder(serverPath);
        }
        break;
    }
    case FILE_ACTION_REMOVED:
    {
        wprintf(L"[Server Callback] Action: REMOVED\n");
        for (const auto& serverPath : changes)
        {
            std::wstring relativePath = serverPath.substr(serverRoot.length());
            if (relativePath.front() == L'\\')
            {
                relativePath.erase(0, 1);
            }
            std::wstring clientPath = clientRoot + L'\\' + relativePath;

            wprintf(L"  -> Deleting placeholder %s\n", clientPath.c_str());
            DWORD attrib = GetFileAttributesW(clientPath.c_str());
            if (attrib != INVALID_FILE_ATTRIBUTES)
            {
                if (attrib & FILE_ATTRIBUTE_DIRECTORY)
                {
                    RemoveDirectoryW(clientPath.c_str());
                }
                else
                {
                    DeleteFileW(clientPath.c_str());
                }
            }
        }
        break;
    }
    case FILE_ACTION_MODIFIED:
    {
        wprintf(L"[Server Callback] Action: MODIFIED\n");
        for (const auto& serverPath : changes)
        {
            std::wstring relativePath = serverPath.substr(serverRoot.length());
            if (relativePath.front() == L'\\')
            {
                relativePath.erase(0, 1);
            }
            std::wstring clientPath = clientRoot + L'\\' + relativePath;

            wprintf(L"  -> Updating placeholder %s\n", clientPath.c_str());

            WIN32_FILE_ATTRIBUTE_DATA fileData;
            if (GetFileAttributesExW(serverPath.c_str(), GetFileExInfoStandard, &fileData))
            {
                // Correct structure is CF_FS_METADATA
                CF_FS_METADATA fsMetadata = {};
                fsMetadata.BasicInfo.FileAttributes = fileData.dwFileAttributes;
                fsMetadata.BasicInfo.CreationTime = Utilities::FileTimeToLargeInteger(fileData.ftCreationTime);
                fsMetadata.BasicInfo.LastWriteTime = Utilities::FileTimeToLargeInteger(fileData.ftLastWriteTime);
                fsMetadata.BasicInfo.LastAccessTime = Utilities::FileTimeToLargeInteger(fileData.ftLastAccessTime);
                fsMetadata.BasicInfo.ChangeTime = Utilities::FileTimeToLargeInteger(fileData.ftLastWriteTime);
                fsMetadata.FileSize.HighPart = fileData.nFileSizeHigh;
                fsMetadata.FileSize.LowPart = fileData.nFileSizeLow;

                try
                {
                     winrt::handle placeholder(CreateFileW(clientPath.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr));
                     // Call CfUpdatePlaceholder with the pointer to fsMetadata
                     winrt::check_hresult(CfUpdatePlaceholder(placeholder.get(), &fsMetadata, nullptr, 0, nullptr, 0, CF_UPDATE_FLAG_MARK_IN_SYNC, nullptr, nullptr));
                }
                catch(...)
                {
                    wprintf(L"    -> Failed to update placeholder: %08x\n", static_cast<HRESULT>(winrt::to_hresult()));
                }
            }
        }
        break;
    }
    case FILE_ACTION_RENAMED_OLD_NAME:
    {
        wprintf(L"[Server Callback] Action: RENAMED\n");
        if (changes.size() == 2)
        {
            const std::wstring& oldServerPath = changes.front();
            const std::wstring& newServerPath = changes.back();

            std::wstring oldRelativePath = oldServerPath.substr(serverRoot.length());
            if (oldRelativePath.front() == L'\\') { oldRelativePath.erase(0, 1); }
            std::wstring oldClientPath = clientRoot + L'\\' + oldRelativePath;

            std::wstring newRelativePath = newServerPath.substr(serverRoot.length());
            if (newRelativePath.front() == L'\\') { newRelativePath.erase(0, 1); }
            std::wstring newClientPath = clientRoot + L'\\' + newRelativePath;

            wprintf(L"  -> Renaming %s to %s\n", oldClientPath.c_str(), newClientPath.c_str());
            MoveFileW(oldClientPath.c_str(), newClientPath.c_str());
        }
        break;
    }
    default:
        wprintf(L"[Server Callback] Action: UNKNOWN\n");
        break;
    }
}

// When the client needs to fetch data from the cloud, this method will be called.
// ... (rest of the file)

// The FakeMirrorDataMover class does the actual work of copying files from
// the "cloud" to the "client" and updating the transfer status along the way.
void CALLBACK FakeCloudProvider::OnFetchData(
    _In_ CONST CF_CALLBACK_INFO* callbackInfo,
    _In_ CONST CF_CALLBACK_PARAMETERS* callbackParameters)
{
    FileCopierWithProgress::CopyFromServerToClient(callbackInfo, callbackParameters, ProviderFolderLocations::GetServerFolder());
}

// When the fetch is cancelled, this happens. Our FakeMirrorDataMover doesn't really care, because
// it's fake. 
void CALLBACK FakeCloudProvider::OnCancelFetchData(
    _In_ CONST CF_CALLBACK_INFO* callbackInfo,
    _In_ CONST CF_CALLBACK_PARAMETERS* callbackParameters)
{
    FileCopierWithProgress::CancelCopyFromServerToClient(callbackInfo, callbackParameters);
}

// Registers the callbacks in the table at the top of this file so that the methods above
// are called for our fake provider
void FakeCloudProvider::ConnectSyncRootTransferCallbacks()
{
    try
    {
        // Connect to the sync root using Cloud File API
        winrt::check_hresult(
            CfConnectSyncRoot(
                ProviderFolderLocations::GetClientFolder(),
                s_MirrorCallbackTable,
                NULL,
                CF_CONNECT_FLAG_REQUIRE_PROCESS_INFO |
                CF_CONNECT_FLAG_REQUIRE_FULL_FILE_PATH,
                &s_transferCallbackConnectionKey));
    }
    catch (...)
    {
        // winrt::to_hresult() will eat the exception if it is a result of winrt::check_hresult,
        // otherwise the exception will get rethrown and this method will crash out as it should
        wprintf(L"Could not connect to sync root, hr %08x\n", static_cast<HRESULT>(winrt::to_hresult()));
    }
}

// Unregisters the callbacks in the table at the top of this file so that 
// the client doesn't Hindenburg
void FakeCloudProvider::DisconnectSyncRootTransferCallbacks()
{
    wprintf(L"Shutting down\n");
    try
    {
        winrt::check_hresult(CfDisconnectSyncRoot(s_transferCallbackConnectionKey));
    }
    catch (...)
    {
        // winrt::to_hresult() will eat the exception if it is a result of winrt::check_hresult,
        // otherwise the exception will get rethrown and this method will crash out as it should
        wprintf(L"Could not disconnect the sync root, hr %08x\n", static_cast<HRESULT>(winrt::to_hresult()));
    }
}


