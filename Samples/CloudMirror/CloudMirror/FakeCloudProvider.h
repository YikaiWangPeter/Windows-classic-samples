// THIS CODE AND INFORMATION IS PROVIDED "AS IS" WITHOUT WARRANTY OF
// ANY KIND, EITHER EXPRESSED OR IMPLIED, INCLUDING BUT NOT LIMITED TO
// THE IMPLIED WARRANTIES OF MERCHANTABILITY AND/OR FITNESS FOR A
// PARTICULAR PURPOSE.
//
// Copyright (c) Microsoft Corporation. All rights reserved

#pragma once
#include "ServerWatcher.h"

class FakeCloudProvider
{
public:
    static bool Start(
        _In_opt_ LPCWSTR serverFolder = nullptr, 
        _In_opt_ LPCWSTR clientFolder = nullptr);

private:
    static void ConnectSyncRootTransferCallbacks();
    static void DisconnectSyncRootTransferCallbacks();

    static void CALLBACK OnFetchData(
        _In_ CONST CF_CALLBACK_INFO* callbackInfo,
        _In_ CONST CF_CALLBACK_PARAMETERS* callbackParameters);

    static void CALLBACK OnCancelFetchData(
        _In_ CONST CF_CALLBACK_INFO* callbackInfo,
        _In_ CONST CF_CALLBACK_PARAMETERS* callbackParameters);

    // Callback for the Server Watcher (Server-side changes)
    static void OnServerFileChanges(
        _In_ std::list<std::wstring>& changes,
        _In_ DWORD action);

private:
    static CF_CONNECTION_KEY s_transferCallbackConnectionKey;
    static CF_CALLBACK_REGISTRATION s_MirrorCallbackTable[];
    static ServerWatcher s_serverWatcher; // Declare the server watcher
};

