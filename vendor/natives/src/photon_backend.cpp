#include "photon_backend.h"
#include "clemtout_fused.h"
#include "mono_thread_guard.h"

#include <atomic>
#include <mutex>
#include <thread>

#include "PhotonBridge.h"
#include "PhotonServer.h"
#include "PhotonEmulator.h"
#include "PayloadLog.h"

#ifdef CLEMTOUT_WITH_LUXON
#include "luxon/server/server_manager.hpp"
#include <winsock2.h>
#endif

namespace clemtout::photon {

static std::atomic<bool>          g_running{false};
static std::atomic<PhotonBackend> g_active{PhotonBackend::Relay};

#ifdef CLEMTOUT_WITH_LUXON
static std::mutex                            g_luxonMutex;
static std::thread                           g_luxonThread;
static std::atomic<server::ServerManager*>   g_luxonMgr{nullptr};
static std::atomic<bool>                     g_luxonStarted{false};

static void start_embedded_luxon() {
    if (g_luxonStarted.exchange(true)) return;
    g_luxonThread = std::thread([]() {
        // Attach to Mono so Boehm's conservative stack scan doesn't trip over
        // this worker thread — no-op on IL2CPP / native games.
        clemtout::attach_current_thread_to_mono_if_present();
        WSADATA wsa{};
        WSAStartup(MAKEWORD(2, 2), &wsa);
        try {
            server::ServerManagerConfig cfg;
            cfg.add_server(server::ServerType::NameServer,   15058, "127.0.0.1:5058");
            cfg.add_server(server::ServerType::MasterServer, 15055, "127.0.0.1:5055");
            cfg.add_server(server::ServerType::GameServer,   15056, "127.0.0.1:5056");
            server::ServerManager mgr(std::move(cfg));
            g_luxonMgr.store(&mgr);
            PayloadLog::Write("photon_backend: embedded LuxonCore running on 15058/15055/15056");
            mgr.run();
            g_luxonMgr.store(nullptr);
        } catch (const std::exception& e) {
            g_luxonMgr.store(nullptr);
            PayloadLog::Write(std::string("photon_backend: embedded LuxonCore error: ") + e.what());
        } catch (...) {
            g_luxonMgr.store(nullptr);
        }
    });
}

static void stop_embedded_luxon() {
    if (auto* mgr = g_luxonMgr.load()) {
        mgr->stop();
    }
    if (g_luxonThread.joinable()) {
        g_luxonThread.join();
    }
    g_luxonStarted.store(false);
}
#endif

bool start_relay() {
    g_active.store(PhotonBackend::Relay);
    g_running.store(true);
    PayloadLog::Write("photon_backend: relay active (OnlineFix in-process)");
    return true;
}

bool start_rendezvous_embedded() {
    g_active.store(PhotonBackend::Rendezvous);
    g_running.store(true);
#ifdef CLEMTOUT_WITH_LUXON
    start_embedded_luxon();
    PayloadLog::Write("photon_backend: rendezvous active (embedded LuxonCore + Payload redirect)");
#else
    PayloadLog::Write("photon_backend: rendezvous active (external luxon_server, Payload redirect)");
#endif
    return true;
}

bool start_backend(PhotonBackend backend) {
    switch (backend) {
        case PhotonBackend::Rendezvous: return start_rendezvous_embedded();
        case PhotonBackend::Relay:
        default:                        return start_relay();
    }
}

void stop_backend() {
    if (!g_running.exchange(false)) return;
#ifdef CLEMTOUT_WITH_LUXON
    stop_embedded_luxon();
#endif
    PayloadLog::Write("photon_backend: stopped");
}

bool should_inhibit_mono_diverter() {
    if (!g_running.load()) return false;
    if (g_active.load() == PhotonBackend::Rendezvous) return true;
    auto mode = clemtout::config().lobby_mode;
    return mode == clemtout::LobbyMode::Light;
}

bool is_running()              { return g_running.load(); }
PhotonBackend active_backend() { return g_active.load(); }

} // namespace clemtout::photon
