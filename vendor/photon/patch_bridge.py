with open(r'E:\photon\Loader\SteamBridge.cpp', 'r', encoding='utf-8') as f:
    content = f.read()

# 1. P2PSend
old_p2p = """static bool P2PSend(uint64_t remoteSteamID, const void* data, uint32_t size, int channel) {
    if (!Flat.P2P_Send || !g_pNetworking) return false;
    int sendType = (size <= 1200) ? k_EP2PSendUnreliableNoDelay : k_EP2PSendReliable;
    return Flat.P2P_Send(g_pNetworking, remoteSteamID, data, size, sendType, channel);
}"""

new_p2p = """static bool P2PSend(uint64_t remoteSteamID, const void* data, uint32_t size, int channel) {
    if (!Flat.P2P_Send || !g_pNetworking) return false;
    return Flat.P2P_Send(g_pNetworking, remoteSteamID, data, size, k_EP2PSendReliable, channel);
}"""

assert old_p2p in content, 'old_p2p not found'
content = content.replace(old_p2p, new_p2p)

# 2. HostClientReaderThread
old_reader = """static void HostClientReaderThread(HostClient* hc, int portIdx) {
    char buf[65536];
    while (hc->alive && g_running) {
        int n = recv(hc->luxonSocks[portIdx], buf, sizeof(buf), 0);
        if (n > 0) {
            P2PSend(hc->steamID, buf, (uint32_t)n, portIdx);
        } else {
            int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK || err == WSAECONNRESET || err == 0) {
                Sleep(1);
            } else {
                Log("HostClientReaderThread [%d] closed (wsaerr=%d)", portIdx, err);
                break;
            }
        }
    }
}"""

new_reader = """static void HostClientReaderThread(HostClient* hc, int portIdx) {
    char buf[65536];
    while (hc->alive && g_running) {
        bool hadData = false;
        for (int drain = 0; drain < 32; drain++) {
            int n = recv(hc->luxonSocks[portIdx], buf, sizeof(buf), 0);
            if (n > 0) {
                hadData = true;
                P2PSend(hc->steamID, buf, (uint32_t)n, portIdx);
            } else {
                int err = WSAGetLastError();
                if (err != WSAEWOULDBLOCK && err != WSAECONNRESET && err != 0) {
                    Log("HostClientReaderThread [%d] closed (wsaerr=%d)", portIdx, err);
                    return;
                }
                break;
            }
        }
        if (!hadData) {
            Sleep(1);
        }
    }
}"""

assert old_reader in content, 'old_reader not found'
content = content.replace(old_reader, new_reader)

# 3. CheckBridgeCmd
old_cmd = """        if (_stricmp(cmd, "JOIN") == 0 && targetHost != 0 && (targetHost != g_hostSteamID || g_isHost)) {
            Log(">>> Bridge dynamic switch to JOIN mode -> Host SteamID: %llu (lobby %llu)", targetHost, targetLobby);
            g_isHost = false;
            g_hostSteamID = targetHost;
            g_lobbyID = targetLobby;

            {
                std::lock_guard<std::mutex> lk(g_localClientsMtx);
                for (auto* c : g_localClients) {
                    if (c->luxonSock != INVALID_SOCKET) closesocket(c->luxonSock);
                    delete c;
                }
                g_localClients.clear();
            }

            if (Flat.P2P_Accept && g_pNetworking) {
                Flat.P2P_Accept(g_pNetworking, g_hostSteamID);
            }
            char ping[4] = {'P','I','N','G'};
            P2PSend(g_hostSteamID, ping, 4, 0);
            Log("P2P session initiated with host %llu", g_hostSteamID);
        }
        return;"""

new_cmd = """        if (_stricmp(cmd, "JOIN") == 0 && targetHost != 0 && (targetHost != g_hostSteamID || g_isHost)) {
            Log(">>> Bridge dynamic switch to JOIN mode -> Host SteamID: %llu (lobby %llu)", targetHost, targetLobby);
            g_isHost = false;
            g_hostSteamID = targetHost;
            g_lobbyID = targetLobby;
            WriteBridgeLobbyFile(targetLobby, /*isHost*/ false, targetHost);

            {
                std::lock_guard<std::mutex> lk(g_localClientsMtx);
                for (auto* c : g_localClients) {
                    if (c->luxonSock != INVALID_SOCKET) closesocket(c->luxonSock);
                    delete c;
                }
                g_localClients.clear();
            }

            if (Flat.P2P_Accept && g_pNetworking) {
                Flat.P2P_Accept(g_pNetworking, g_hostSteamID);
            }
            char ping[4] = {'P','I','N','G'};
            P2PSend(g_hostSteamID, ping, 4, 0);
            Log("P2P session initiated with host %llu", g_hostSteamID);
        } else if (_stricmp(cmd, "HOST") == 0) {
            Log(">>> Bridge dynamic switch to HOST mode");
            g_isHost = true;
            g_hostSteamID = 0;
            uint64_t myID = (g_pUser && Flat.User_GetSteamID) ? Flat.User_GetSteamID(g_pUser) : 0;
            WriteBridgeLobbyFile(g_lobbyID, /*isHost*/ true, myID);
        }
        return;"""

assert old_cmd in content, 'old_cmd not found'
content = content.replace(old_cmd, new_cmd)

# 4. Mode determination in main
old_mode = """    } else {
        uint64_t hostID = SearchForHost();
        if (hostID != 0) {
            g_isHost = false;
            g_hostSteamID = hostID;
            Log("Mode: JOIN (auto) -> host %llu", g_hostSteamID);
            WriteBridgeLobbyFile(hostID, /*isHost*/ false, g_hostSteamID);
        } else {
            g_isHost = true;
            Log("Mode: HOST (auto)");
            CreateHostLobby();
        }
    }"""

new_mode = """    } else {
        uint64_t myID = (g_pUser && Flat.User_GetSteamID) ? Flat.User_GetSteamID(g_pUser) : 0;
        g_isHost = true;
        Log("Mode: HOST (default)");
        CreateHostLobby();
        WriteBridgeLobbyFile(g_lobbyID, /*isHost*/ true, myID);
    }"""

assert old_mode in content, 'old_mode not found'
content = content.replace(old_mode, new_mode)

with open(r'E:\photon\Loader\SteamBridge.cpp', 'w', encoding='utf-8') as f:
    f.write(content)

print('SteamBridge.cpp updated successfully!')
