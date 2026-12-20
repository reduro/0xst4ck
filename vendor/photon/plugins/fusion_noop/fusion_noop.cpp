#include <luxon/server/game_plugin_registry.hpp>
#include <luxon/server/game_plugin_base.hpp>
#include <luxon/server/game.hpp>
#include <luxon/common_codes.hpp>
#include <luxon/ser_types.hpp>

#include <sstream>
#include <iomanip>

using namespace server;
using namespace server::game_plugins;
using namespace luxon::DictKeyCodes;

static std::string hex_preview(const luxon::ser::ByteArray& bytes, size_t max = 32) {
    std::ostringstream ss;
    ss << "[" << bytes.size() << " bytes: ";
    for (size_t i = 0; i < std::min(bytes.size(), max); ++i)
        ss << std::hex << std::setfill('0') << std::setw(2) << (int)bytes[i] << ' ';
    if (bytes.size() > max) ss << "...";
    ss << "]";
    return ss.str();
}

static std::string value_summary(const luxon::ser::Value& v) {
    if (v.is_null()) return "null";
    if (v.is<bool>()) return v.get<bool>() ? "true" : "false";
    if (v.is<uint8_t>()) return "byte(" + std::to_string(v.get<uint8_t>()) + ")";
    if (v.is<int16_t>()) return "short(" + std::to_string(v.get<int16_t>()) + ")";
    if (v.is<int32_t>()) return "int(" + std::to_string(v.get<int32_t>()) + ")";
    if (v.is<int64_t>()) return "long(" + std::to_string(v.get<int64_t>()) + ")";
    if (v.is<float>()) return "float(" + std::to_string(v.get<float>()) + ")";
    if (v.is<double>()) return "double(" + std::to_string(v.get<double>()) + ")";
    if (v.is<std::string>()) return "str(\"" + v.get<std::string>() + "\")";
    if (v.is<luxon::ser::ByteArray>()) return hex_preview(v.get<luxon::ser::ByteArray>());
    if (v.is<luxon::ser::HashtablePtr>()) {
        auto& ht = *v.get<luxon::ser::HashtablePtr>();
        return "hashtable(" + std::to_string(ht.size()) + " entries)";
    }
    if (v.is<luxon::ser::Dictionary>()) {
        return "dict(" + std::to_string(v.get<luxon::ser::Dictionary>().size()) + " entries)";
    }
    return "variant(idx=" + std::to_string(v.value.index()) + ")";
}

static std::string hashtable_dump(const luxon::ser::Hashtable& ht) {
    std::ostringstream ss;
    ss << "{ ";
    int n = 0;
    for (auto& [k, v] : ht) {
        if (n++ > 0) ss << ", ";
        ss << value_summary(k) << "=" << value_summary(v);
        if (n >= 20) { ss << " ... +" << (ht.size() - n) << " more"; break; }
    }
    ss << " }";
    return ss.str();
}

static std::string dict_dump(const luxon::ser::Dictionary& d) {
    std::ostringstream ss;
    ss << "{ ";
    int n = 0;
    for (auto& [k, v] : d) {
        if (n++ > 0) ss << ", ";
        ss << (int)k << "=" << value_summary(v);
    }
    ss << " }";
    return ss.str();
}

class FusionNoopPlugin : public PluginBase {
public:
    using PluginBase::PluginBase;

    void OnAttach() override {
        log_->info("[FusionPlugin21] OnAttach — plugin loaded (BUILD 2026-11-04-1626 with Start)");
        fprintf(stderr, "[STDERR] FusionPlugin21 OnAttach BUILD 2026-11-04-1626\n"); fflush(stderr);
    }

    Result OnCreateGame(luxon::ser::OperationRequestMessage& req, OnCreateGameCallInfo& info) override {
        log_->info("[FusionPlugin21] OnCreateGame — is_join={} create_if_not_exist={}",
                   info.is_join, info.create_if_not_exist);
        if (!req.parameters.empty())
            log_->info("[FusionPlugin21]   params: {}", dict_dump(req.parameters));
        return Result::Continue;
    }

    Result OnJoinGame(luxon::ser::OperationRequestMessage& req, OnJoinGameCallInfo& info) override {
        log_->info("[FusionPlugin21] OnJoinGame — actor_id={}", info.joiner->actor_id);
        info.publish_user_id = true;
        return Result::Continue;
    }

    // -------------------------------------------------------------
    // Fusion protocol handshake — Join Request/Confirmation
    // -------------------------------------------------------------
    // Fusion 2.x sends its handshake inside Photon event code=100. The payload
    // is a bit-packed Fusion.Protocol.Message starting with a 1-byte type id:
    //   id=1 Join, 2 NetworkConfigSync, 3 ReflexiveInfo, 4 Disconnect,
    //   5 Start, 6 Snapshot, 7 HostMigration, 8 PlayerRefMapping,
    //   9 ChangeMasterClient, 10 DummyTrafficSync
    //
    // After id, the Message header is byte-aligned:
    //   byte  ProtocolVersion  (12 for Fusion 2.1)
    //   int   SerializationVersion.Major
    //   int   .Minor
    //   int   .Build
    // Then the Join body (byte-aligned up to and including JoinRequests):
    //   byte  Type   (1=Request, 2=Confirmation, 3=Rejoin)
    //   byte  PluginGameMode  (1=ClientServer, 2=Shared)
    //   byte  PeerMode        (1=Server, 2=Client)
    //   uint  JoinRequests    (flags: NetworkConfig=2, ReflexiveInfo=4, DisableNATPunch=8)
    // Then bit-packed trailing fields (LSB-first, straddle byte boundaries):
    //   1 bit  UniqueId isNotNull        (= 0 for null)
    //   32 bit int PlayerRef             (write the assigned actor_id here)
    //   1 bit  EncryptionKey isNotNull   (= 0)
    //   1 bit  EncryptionKeySecret isNotNull (= 0)
    //   32 bit int PlayerCounterRef      (write assigned actor_id)
    //   1 bit  CustomData isNull         (= 0, empty string)
    //   16 bit ushort CustomData length  (= 0)
    //
    // Without a confirmation response, Fusion's CloudServices fires its
    // 30-second AsyncOperationHandler timeout: "Join Confirmation timeout.
    // Shutdown." — exactly Mimic's "l'hote ne finit pas de nous faire entrer".

    static void bitstream_write(uint8_t* buf, int bit_ptr, uint32_t value, int bits) {
        for (int i = 0; i < bits; i++) {
            const int bit = (value >> i) & 1;
            const int byte_idx = (bit_ptr + i) >> 3;
            const int bit_idx = (bit_ptr + i) & 7;
            if (bit) buf[byte_idx] |= (uint8_t)(1u << bit_idx);
        }
    }

    // Build a Fusion Start message. Structure (Fusion.Protocol.Start):
    //   msg_id (1 byte) = 5
    //   ProtocolVersion (1 byte) = 12
    //   Major/Minor/Build (3 * int32) = version echoed from request
    //   RemoteServerID (int32) = 0 (we are the server)
    //   StartRequests (uint32) = 0 (none; shared mode needs no extra bits)
    //   Trailer (bit-packed when version >= 3):
    //     1 bit: _customData isNotNull = 0 (null -> empty)
    // Without this message the client never calls HandleStartMessage and
    // Runner.Initialize never fires -> Mimic.Steam.GiveUpAfterTimeout trips.
    static luxon::ser::ByteArray build_start_message(const luxon::ser::ByteArray& req) {
        luxon::ser::ByteArray out(32, 0);
        if (req.size() < 14) return {};
        // Header: msg_id=5 then echo bytes 1..13 (ProtoVer + version ints).
        out[0] = 5;
        std::copy(req.begin() + 1, req.begin() + 14, out.begin() + 1);
        // RemoteServerID = 0 (little-endian int32) at bytes 14..17.
        // StartRequests = 0 (little-endian uint32)  at bytes 18..21.
        // Already zero-filled. Trailer: _customData isNotNull bit = 0 at bit 176.
        // Needs at least one byte for the trailer bit, already allocated.
        out.resize(23);
        return out;
    }

    // Build a Fusion Join Confirmation payload mirroring the Request's header
    // (version bytes 1..13), setting Type=2 and filling PlayerRef/Counter.
    static luxon::ser::ByteArray build_join_confirmation(const luxon::ser::ByteArray& req, int32_t actor_id) {
        luxon::ser::ByteArray out(64, 0);

        // Copy msg id (1 byte) and full Message header (byte + 3*int = 13 bytes) from request.
        // That's bytes [0..13] inclusive, 14 bytes total.
        if (req.size() < 21) return {}; // not a Join request-shaped payload
        std::copy(req.begin(), req.begin() + 14, out.begin());

        // Join body header (byte-aligned, bytes 14..20)
        out[14] = 2;              // Type = Confirmation
        out[15] = req[15];        // echo PluginGameMode
        out[16] = req[16];        // echo PeerMode
        out[17] = req[17];        // echo JoinRequests (uint LE)
        out[18] = req[18];
        out[19] = req[19];
        out[20] = req[20];

        // Bit-packed trailing fields, starting at bit 168 (byte 21, bit 0).
        int ptr = 21 * 8;

        // UniqueId: isNotNull = 0 (null) -> 1 bit of 0
        bitstream_write(out.data(), ptr, 0, 1);
        ptr += 1;

        // PlayerRef = actor_id (32 bits)
        bitstream_write(out.data(), ptr, (uint32_t)actor_id, 32);
        ptr += 32;

        // EncryptionKey isNotNull = 0
        bitstream_write(out.data(), ptr, 0, 1);
        ptr += 1;

        // EncryptionKeySecret isNotNull = 0
        bitstream_write(out.data(), ptr, 0, 1);
        ptr += 1;

        // PlayerCounterRef = actor_id (32 bits)
        bitstream_write(out.data(), ptr, (uint32_t)actor_id, 32);
        ptr += 32;

        // CustomData: isNull = 0 (string is "" not null), length = 0 (ushort, 16 bits)
        bitstream_write(out.data(), ptr, 0, 1);
        ptr += 1;
        bitstream_write(out.data(), ptr, 0, 16);
        ptr += 16;

        out.resize((ptr + 7) / 8);
        return out;
    }

    Result OnRaiseEvent(luxon::ser::OperationRequestMessage& req, OnRaiseEventCallInfo& info) override {
        auto& ev = info.event;

        std::string recv_str;
        if (auto *rg = std::get_if<uint8_t>(&ev.receivers))
            recv_str = (*rg == 0) ? "Others" : (*rg == 1) ? "All" : (*rg == 2) ? "MasterClient" : std::to_string(*rg);
        else if (auto *actors = std::get_if<std::unordered_set<int32_t>>(&ev.receivers)) {
            recv_str = "actors[";
            for (auto a : *actors) recv_str += std::to_string(a) + ",";
            recv_str += "]";
        } else recv_str = "default";

        log_->info("[FusionPlugin21] OnRaiseEvent — code={} sender={} recv={} ch={} ig={}",
                   ev.code, ev.sender_actor_id, recv_str, ev.channel, ev.interest_group);
        log_->info("[FusionPlugin21]   data: {}", value_summary(ev.data));

        if (!req.parameters.empty())
            log_->info("[FusionPlugin21]   req.params: {}", dict_dump(req.parameters));

        // ------------- Fusion handshake intercept -------------
        // Only the server actor (actor 0) is expected to answer protocol
        // events sent on channel 100. Mimic/Fusion sends a Join Request
        // (first byte 0x01, body-type byte at [14] = 0x01) immediately
        // after it joins the Photon game. We synthesize the Confirmation
        // and dispatch it directly to the raiser.
        if (ev.code == 100 && ev.data.is<luxon::ser::ByteArray>() && info.raiser) {
            const auto& bytes = ev.data.get<luxon::ser::ByteArray>();
            if (bytes.size() >= 15 && bytes[0] == 0x01 && bytes[14] == 0x01) {
                const int32_t actor_id = info.raiser->actor_id;
                auto reply = build_join_confirmation(bytes, actor_id);
                if (!reply.empty()) {
                    // Diagnostic: verify the peer we want to target actually
                    // exists at this moment in the game's peer list.
                    auto *target_peer = game_->find_peer(actor_id);
                    log_->info("[FusionPlugin21] Join Request detected -> target_peer={} game_peers_count={}",
                               (void*)target_peer, game_->peers.size());

                    log_->info("[FusionPlugin21] sending Confirmation to actor {} ({} bytes) ch={} ig={}",
                               actor_id, reply.size(), ev.channel, ev.interest_group);
                    log_->info("[FusionPlugin21]   reply hex: {}", hex_preview(reply, reply.size()));

                    Event confirmation{};
                    confirmation.code = 100;
                    confirmation.sender_actor_id = 0;
                    confirmation.channel = ev.channel;
                    confirmation.interest_group = ev.interest_group;
                    // Try ReceiverGroup::All — the sole peer is the client
                    // and this works even if find_peer(actor_id) misses for
                    // some transient-state reason.
                    confirmation.receivers = (uint8_t)ReceiverGroup::All;
                    confirmation.data = std::move(reply);
                    game_->broadcast_event(confirmation);
                    log_->info("[FusionPlugin21] broadcast_event returned (receivers=All, sender=0)");

                    // Immediately send a Start message so the client calls
                    // HandleStartMessage -> ConfirmJoin -> Runner.Initialize.
                    // Without it, Mimic.Steam.GiveUpAfterTimeout fires after
                    // 30s with "l'hote ne finit pas de nous faire entrer".
                    fprintf(stderr, "[STDERR] FusionPlugin21 POST-CONFIRM entering\n"); fflush(stderr);
                    log_->warn("[FusionPlugin21] POST-CONFIRM entering Start block (warn level)");
                    try {
                        auto start_pkt = build_start_message(bytes);
                        fprintf(stderr, "[STDERR] start_pkt size=%d\n", (int)start_pkt.size()); fflush(stderr);
                        log_->warn("[FusionPlugin21] POST-CONFIRM start_pkt size={}", (int)start_pkt.size());
                        if (!start_pkt.empty()) {
                            Event start_ev{};
                            start_ev.code = 100;
                            start_ev.sender_actor_id = 0;
                            start_ev.channel = ev.channel;
                            start_ev.interest_group = ev.interest_group;
                            start_ev.receivers = (uint8_t)ReceiverGroup::All;
                            start_ev.data = start_pkt;
                            log_->warn("[FusionPlugin21] POST-CONFIRM about to broadcast Start (actor={})", actor_id);
                            game_->broadcast_event(start_ev);
                            log_->warn("[FusionPlugin21] POST-CONFIRM Start broadcast returned");
                        }
                    } catch (const std::exception& e) {
                        fprintf(stderr, "[STDERR] POST-CONFIRM EXC: %s\n", e.what()); fflush(stderr);
                        log_->error("[FusionPlugin21] POST-CONFIRM EXCEPTION: {}", e.what());
                    } catch (...) {
                        fprintf(stderr, "[STDERR] POST-CONFIRM UNKNOWN EXC\n"); fflush(stderr);
                        log_->error("[FusionPlugin21] POST-CONFIRM UNKNOWN EXCEPTION");
                    }

                    // Suppress the original request echo — Fusion only waits
                    // for the server's confirmation, not for a replay of its
                    // own request bytes.
                    return Result::Cancel;
                }
            }
        }

        // Keep original routing — Fusion's state machine on this build
        // relies on broadcast replay. The lobby UI quirk (duplicated
        // local actor rows) is cosmetic in a solo-host test; filtering
        // echo events here breaks startup state propagation.
        if (auto *rg = std::get_if<uint8_t>(&ev.receivers)) {
            if (*rg == ReceiverGroup::Others)
                ev.receivers = ReceiverGroup::All;
        } else if (auto *actors = std::get_if<std::unordered_set<int32_t>>(&ev.receivers)) {
            if (actors->count(0) || actors->empty()) {
                log_->info("[FusionPlugin21] Redirecting server-targeted event code={} to All (sender=0)", ev.code);
                ev.sender_actor_id = 0;
                ev.receivers = ReceiverGroup::All;
            }
        }
        return Result::Continue;
    }

    Result BeforeSetProperties(luxon::ser::OperationRequestMessage& req, BeforeSetPropertiesCallInfo& info) override {
        log_->info("[FusionPlugin21] BeforeSetProperties — setter={} target_actor={} broadcast={}",
                   info.setter->actor_id, info.target_actor_id, info.broadcast);
        if (info.update)
            log_->info("[FusionPlugin21]   update: {}", hashtable_dump(*info.update));
        if (info.expected)
            log_->info("[FusionPlugin21]   expected: {}", hashtable_dump(*info.expected));
        return Result::Continue;
    }

    Result OnSetProperties(luxon::ser::OperationRequestMessage& req, OnSetPropertiesCallInfo& info) override {
        log_->info("[FusionPlugin21] OnSetProperties — setter={} target_actor={}", info.setter->actor_id, info.target_actor_id);
        return Result::Continue;
    }

    Result OnLeave(luxon::ser::OperationRequestMessage& req, OnLeaveGameCallInfo& info) override {
        log_->info("[FusionPlugin21] OnLeave — actor_id={}", info.leaver->actor_id);
        return Result::Continue;
    }

    Result BeforeCloseGame(BeforeCloseGameCallInfo& info) override {
        log_->info("[FusionPlugin21] BeforeCloseGame — failed_on_create={}", info.failed_on_create);
        return Result::Continue;
    }

    Result OnCloseGame(OnCloseGameCallInfo& info) override {
        log_->info("[FusionPlugin21] OnCloseGame — failed_on_create={}", info.failed_on_create);
        return Result::Continue;
    }
};

LN_REGISTER_GAME_PLUGIN("FusionPlugin21", FusionNoopPlugin)
