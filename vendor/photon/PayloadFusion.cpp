#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <cstdint>
#include <vector>
#include "minhook/include/MinHook.h"
#include "PayloadIl2cpp.h"

void LogFusion(const char* msg) {
    FILE* f;
    if (fopen_s(&f, "C:\\Users\\Public\\REPO_il2cpp_log.txt", "a") == 0) {
        fprintf(f, "[FUSION] %s\n", msg);
        fclose(f);
    }
}

static std::string GetStringFromIl2CppString(Il2CppString* s) {
    if (!s || !g_il2cpp_string_chars) return "";
    const wchar_t* chars = g_il2cpp_string_chars(s);
    if (!chars) return "";
    int len = (int)wcslen(chars);
    std::string str;
    str.reserve(len);
    for (int i = 0; i < len; i++) str.push_back((char)chars[i]);
    return str;
}

static Il2CppString* RedirectAddress(Il2CppString* origAddress) {
    std::string addr = GetStringFromIl2CppString(origAddress);
    char buf[256];
    sprintf_s(buf, "PhotonPeer.Connect target: '%s'", addr.c_str());
    LogFusion(buf);

    if (addr.find("5055") != std::string::npos || addr.find("15055") != std::string::npos || addr.find("4530") != std::string::npos || addr.find("27001") != std::string::npos) {
        LogFusion("  -> Routing to MasterServer 127.0.0.1:5055");
        return g_il2cpp_string_new("127.0.0.1:5055");
    }
    if (addr.find("5056") != std::string::npos || addr.find("15056") != std::string::npos || addr.find("4531") != std::string::npos || addr.find("27002") != std::string::npos) {
        LogFusion("  -> Routing to GameServer 127.0.0.1:5056");
        return g_il2cpp_string_new("127.0.0.1:5056");
    }
    // Default: NameServer (5058 / 15058 / 27000)
    LogFusion("  -> Routing to NameServer 127.0.0.1:5058");
    return g_il2cpp_string_new("127.0.0.1:5058");
}

// -------------------------------------------------------------
// Fusion Connect & NameServer Redirect Hooks
// -------------------------------------------------------------
typedef bool (*pfPhotonPeer_Connect5_t)(Il2CppObject* self, Il2CppString* serverAddress, void* p1, void* p2, void* p3, const MethodInfo* method);
static pfPhotonPeer_Connect5_t orig_PhotonPeer_Connect_A = nullptr;
static pfPhotonPeer_Connect5_t orig_PhotonPeer_Connect_B = nullptr;

static void ForcePeerTransportToUdp(Il2CppObject* peer) {
    if (!peer) return;
    Il2CppClass* cls = g_il2cpp_object_get_class(peer);
    if (!cls) return;
    const PropertyInfo* propTP = g_il2cpp_class_get_property_from_name(cls, "TransportProtocol");
    if (propTP) {
        const MethodInfo* setTP = g_il2cpp_property_get_set_method((PropertyInfo*)propTP);
        if (setTP && setTP->methodPointer) {
            uint8_t udp = 0; // ConnectionProtocol.Udp
            void* args[1] = { &udp };
            Il2CppObject* exc = nullptr;
            g_il2cpp_runtime_invoke(setTP, peer, args, &exc);
            if (!exc) LogFusion("Forced TransportProtocol to UDP (0)");
        }
    }
}

static bool hook_PhotonPeer_Connect_A(Il2CppObject* self, Il2CppString* serverAddress, void* p1, void* p2, void* p3, const MethodInfo* method) {
    ForcePeerTransportToUdp(self);
    Il2CppString* localAddr = RedirectAddress(serverAddress);
    return orig_PhotonPeer_Connect_A(self, localAddr, p1, p2, p3, method);
}

static bool hook_PhotonPeer_Connect_B(Il2CppObject* self, Il2CppString* serverAddress, void* p1, void* p2, void* p3, const MethodInfo* method) {
    ForcePeerTransportToUdp(self);
    Il2CppString* localAddr = RedirectAddress(serverAddress);
    return orig_PhotonPeer_Connect_B(self, localAddr, p1, p2, p3, method);
}

typedef Il2CppString* (*pfGetNameServerAddress_t)(Il2CppObject* self, const MethodInfo* method);
static pfGetNameServerAddress_t orig_RTC_GetNameServerAddress = nullptr;

static Il2CppString* hook_RTC_GetNameServerAddress(Il2CppObject* self, const MethodInfo* method) {
    LogFusion("hook_RTC_GetNameServerAddress returning 127.0.0.1:5058");
    return g_il2cpp_string_new("127.0.0.1:5058");
}

// -------------------------------------------------------------
// Fusion Encryption Bypass Hooks
// -------------------------------------------------------------
typedef bool (*pfEstablishEncryption_t)(Il2CppObject* self, const MethodInfo* method);
static pfEstablishEncryption_t orig_EstablishEncryption = nullptr;

typedef bool (*pfGetBool_t)(Il2CppObject* self, const MethodInfo* method);
static pfGetBool_t orig_get_IsEncryptionAvailable = nullptr;
static pfGetBool_t orig_PeerBase_IsTransportEncrypted = nullptr;
static pfGetBool_t orig_EnetPeer_IsTransportEncrypted = nullptr;
static pfGetBool_t orig_TPeer_IsTransportEncrypted = nullptr;

static FieldInfo* f_peerBase = nullptr;
static FieldInfo* f_isEncryptionAvailable = nullptr;
static const MethodInfo* m_EnqueueStatusCallback = nullptr;

static bool hook_EstablishEncryption(Il2CppObject* self, const MethodInfo* method) {
    LogFusion("hook_EstablishEncryption called! Short-circuiting Diffie-Hellman.");
    
    if (self && f_peerBase && f_isEncryptionAvailable) {
        Il2CppObject* peerBaseObj = nullptr;
        g_il2cpp_field_get_value(self, f_peerBase, &peerBaseObj);
        if (peerBaseObj) {
            bool encTrue = true;
            g_il2cpp_field_set_value(peerBaseObj, f_isEncryptionAvailable, &encTrue);
            LogFusion("peerBase.isEncryptionAvailable set to true.");

            if (m_EnqueueStatusCallback) {
                int32_t status1048 = 1048; // StatusCode.EncryptionEstablished
                void* args[1] = { &status1048 };
                Il2CppObject* exc = nullptr;
                g_il2cpp_runtime_invoke(m_EnqueueStatusCallback, peerBaseObj, args, &exc);
                if (exc) {
                    LogFusion("m_EnqueueStatusCallback threw exception!");
                } else {
                    LogFusion("Dispatched StatusCode.EncryptionEstablished (1048) into ActionQueue!");
                }
            }
        }
    }
    return true;
}

static bool hook_get_IsEncryptionAvailable(Il2CppObject* self, const MethodInfo* method) {
    return true;
}

static bool hook_IsTransportEncrypted(Il2CppObject* self, const MethodInfo* method) {
    return true;
}

typedef FieldInfo* (*pf_il2cpp_class_get_fields_t)(Il2CppClass* klass, void** iter);
typedef const char* (*pf_il2cpp_field_get_name_t)(FieldInfo* field);
typedef uint32_t (*pf_il2cpp_field_get_offset_t)(FieldInfo* field);

static pf_il2cpp_class_get_fields_t my_il2cpp_class_get_fields = nullptr;
static pf_il2cpp_field_get_name_t my_il2cpp_field_get_name = nullptr;
static pf_il2cpp_field_get_offset_t my_il2cpp_field_get_offset = nullptr;

// -------------------------------------------------------------
// Fusion Communicator & Protocol Hooks
// -------------------------------------------------------------
static FieldInfo* f_Join_Type = nullptr;
static FieldInfo* f_Join_GameMode = nullptr;
static FieldInfo* f_Join_PeerMode = nullptr;
static FieldInfo* f_Join_ActorNr = nullptr;
static FieldInfo* f_Join_NetworkConfig = nullptr;
static FieldInfo* f_Join_uniqueID = nullptr;
static FieldInfo* f_Join_Mode = nullptr;
static int32_t g_confVal = 2; // JoinMessageType.Confirmation is 2

static Il2CppObject* s_cloudServicesInstance = nullptr;
static bool s_localPlayerDispatched = false;
static Il2CppObject* s_lastRunner = nullptr;

typedef void (*pfPushPackage_t)(Il2CppObject* self, int32_t actorNr, uint8_t eventCode, Il2CppObject* buffer, const MethodInfo* method);
static pfPushPackage_t orig_PushPackage = nullptr;

static void hook_PushPackage(Il2CppObject* self, int32_t actorNr, uint8_t eventCode, Il2CppObject* buffer, const MethodInfo* method) {
    char buf[160];
    sprintf_s(buf, "CommunicatorBase.PushPackage: actorNr=%d, eventCode=%d", actorNr, (int)eventCode);
    LogFusion(buf);
    if (orig_PushPackage) {
        orig_PushPackage(self, actorNr, eventCode, buffer, method);
    }
}

typedef void (*pfCloudCommunicator_OnEvent_t)(Il2CppObject* self, Il2CppObject* photonEvent, const MethodInfo* method);
static pfCloudCommunicator_OnEvent_t orig_CloudCommunicator_OnEvent = nullptr;

static void hook_CloudCommunicator_OnEvent(Il2CppObject* self, Il2CppObject* photonEvent, const MethodInfo* method) {
    LogFusion("CloudCommunicator.OnEvent called");
    if (orig_CloudCommunicator_OnEvent) {
        orig_CloudCommunicator_OnEvent(self, photonEvent, method);
    }
}

// Hook CloudServices.HandleJoinMessage
typedef void (*pfHandleJoinMessage_t)(Il2CppObject* self, int32_t actorId, Il2CppObject* joinMessage, const MethodInfo* method);
static pfHandleJoinMessage_t orig_HandleJoinMessage = nullptr;

static void hook_HandleJoinMessage(Il2CppObject* self, int32_t actorId, Il2CppObject* joinMessage, const MethodInfo* method) {
    char b[160];
    sprintf_s(b, "hook_HandleJoinMessage ENTER: incoming actorId=%d, joinMessage=%p", actorId, joinMessage);
    LogFusion(b);
    s_cloudServicesInstance = self;
    s_localPlayerDispatched = false;

    if (joinMessage) {
        __try {
            uint8_t typeIn = 0, modeIn = 0, pmIn = 0;
            int32_t prefIn = 0;
            if (f_Join_Type)     g_il2cpp_field_get_value(joinMessage, f_Join_Type,     &typeIn);
            if (f_Join_GameMode) g_il2cpp_field_get_value(joinMessage, f_Join_GameMode, &modeIn);
            if (f_Join_PeerMode) g_il2cpp_field_get_value(joinMessage, f_Join_PeerMode, &pmIn);
            if (f_Join_ActorNr)  g_il2cpp_field_get_value(joinMessage, f_Join_ActorNr,  &prefIn);

            char bOrig[200];
            sprintf_s(bOrig, "  INCOMING joinMessage: Type=%u, GameMode=%u, PeerMode=%u, PlayerRef=%d",
                      (unsigned int)typeIn, (unsigned int)modeIn, (unsigned int)pmIn, prefIn);
            LogFusion(bOrig);

            // Universal mode: only coerce the ABSOLUTELY REQUIRED fields.
            //   * Type must be Confirmation (2) so the join is accepted.
            //   * PlayerRef must be >= 1 so the player has an identity.
            // Leave GameMode / PeerMode UNTOUCHED — overwriting them to Host
            // when the game was running in Shared/Client mode breaks state
            // invariants in VoiceGate / FusionVoiceChat and crashes the
            // il2cpp lazy class init path during Photon.Voice.Recorder.Update.
            if (f_Join_Type && typeIn != g_confVal) {
                uint8_t vType = (uint8_t)g_confVal;
                g_il2cpp_field_set_value(joinMessage, f_Join_Type, &vType);
                char b[120]; sprintf_s(b, "  Coerced Type -> Confirmation (%u)", (unsigned)vType);
                LogFusion(b);
            }
            if (f_Join_ActorNr && prefIn <= 0) {
                int32_t vRef = 1;
                g_il2cpp_field_set_value(joinMessage, f_Join_ActorNr, &vRef);
                LogFusion("  Coerced PlayerRef -> 1");
            }
            LogFusion("  joinMessage field passthrough (GameMode/PeerMode left intact).");
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {
            LogFusion("  EXCEPTION caught inside hook_HandleJoinMessage field writes!");
        }
    }

    if (orig_HandleJoinMessage) {
        // ALWAYS pass actorId = 0 (SERVER_ACTOR_ID) because HandleJoinMessage asserts actorId == 0!
        LogFusion("  Calling orig_HandleJoinMessage with actorId=0...");
        orig_HandleJoinMessage(self, 0, joinMessage, method);
        LogFusion("  orig_HandleJoinMessage returned successfully!");
    }

    if (self) {
        __try {
            // Universal resolve: walk the CloudServices instance fields to find
            // a reference-typed field named like "meta" / "metaConnector" /
            // "sessionMeta", then on that object find a field named
            // "CurrentJoinStage" / "currentJoinStage" / "joinStage".
            static FieldInfo* s_f_cs_meta = nullptr;
            static FieldInfo* s_f_meta_stage = nullptr;
            static bool s_metaResolveTried = false;

            if (!s_f_cs_meta && !s_metaResolveTried && g_il2cpp_object_get_class) {
                Il2CppClass* csCls = g_il2cpp_object_get_class(self);
                if (csCls && g_il2cpp_class_get_field_from_name) {
                    const char* metaNames[] = { "_metadata", "metadata",
                                                 "meta", "metaConnector", "sessionMeta",
                                                 "connectorMeta", "sessionConnector", "_meta" };
                    for (const char* n : metaNames) {
                        FieldInfo* fi = g_il2cpp_class_get_field_from_name(csCls, n);
                        if (fi) { s_f_cs_meta = fi; break; }
                    }
                }
                if (s_f_cs_meta) {
                    char b[160]; sprintf_s(b, "  Resolved CloudServices.<meta-field> fi=%p", s_f_cs_meta);
                    LogFusion(b);
                } else {
                    LogFusion("  Could not resolve CloudServices meta field by common name.");
                }
            }

            Il2CppObject* meta = nullptr;
            if (s_f_cs_meta) g_il2cpp_field_get_value(self, s_f_cs_meta, &meta);

            if (meta) {
                if (!s_f_meta_stage) {
                    Il2CppClass* mCls = g_il2cpp_object_get_class(meta);
                    // One-shot: enumerate every field of the metadata object so we
                    // can see exactly what name CurrentJoinStage lives under.
                    static bool s_metaFieldsLogged = false;
                    if (!s_metaFieldsLogged && mCls && my_il2cpp_class_get_fields && my_il2cpp_field_get_name) {
                        void* fiter = nullptr;
                        FieldInfo* f = nullptr;
                        LogFusion("  Enumerating fields of CloudServices._metadata:");
                        while ((f = my_il2cpp_class_get_fields(mCls, &fiter)) != nullptr) {
                            const char* fname = my_il2cpp_field_get_name(f);
                            uint32_t foff = my_il2cpp_field_get_offset ? my_il2cpp_field_get_offset(f) : 0;
                            char bb[200]; sprintf_s(bb, "    meta field: '%s' offset=0x%X", fname ? fname : "?", foff);
                            LogFusion(bb);
                        }
                        s_metaFieldsLogged = true;
                    }
                    if (mCls && g_il2cpp_class_get_field_from_name) {
                        const char* stageNames[] = { "CurrentJoinStage", "currentJoinStage",
                                                      "_currentJoinStage", "_joinStage",
                                                      "joinStage", "stage", "_stage",
                                                      "<CurrentJoinStage>k__BackingField",
                                                      "<JoinStage>k__BackingField" };
                        for (const char* n : stageNames) {
                            FieldInfo* fi = g_il2cpp_class_get_field_from_name(mCls, n);
                            if (fi) { s_f_meta_stage = fi; break; }
                        }
                    }
                    if (s_f_meta_stage) LogFusion("  Resolved meta.CurrentJoinStage field.");
                    else LogFusion("  Could not resolve meta.CurrentJoinStage by common name.");
                    s_metaResolveTried = true;
                }
                if (s_f_meta_stage) {
                    int32_t joined = 2; // Joined/Success
                    g_il2cpp_field_set_value(meta, s_f_meta_stage, &joined);
                    LogFusion("  hook_HandleJoinMessage: meta.CurrentJoinStage = 2 (via field_set_value)");
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            LogFusion("  Exception setting meta.CurrentJoinStage in hook_HandleJoinMessage!");
        }
    }

    // Signal the _joinAsyncHandler so TryStartRunner's await unblocks and
    // Fusion stops counting toward the 30s join timeout.
    //
    // Fusion source (CloudServices.cs):
    //   _communicator.SendMessage(Join request)
    //   _metadata.CurrentJoinStage = Joining
    //   try {
    //     _joinAsyncHandler = new AsyncOperationHandler<Join>(30f, "Join Confirmation timeout. Shutdown.");
    //     val7 = await _joinAsyncHandler.Task;
    //   } finally { _joinAsyncHandler = null; }
    // and HandleJoinMessage is just: _joinAsyncHandler?.SetResult(join);
    //
    // When our LuxonCore answers faster than the client instantiates the
    // handler, the "?." makes SetResult a no-op and the subsequent await
    // waits forever. We buffer the join message and, if the handler was
    // null, retry setting it from a worker thread until it appears.
    static Il2CppObject* s_pendingSelf = nullptr;
    static Il2CppObject* s_pendingJoin = nullptr;
    static FieldInfo*    s_pendingHandlerField = nullptr;
    static HANDLE        s_pendingReplayThread = nullptr;

    if (self) {
        __try {
            static FieldInfo* s_f_cs_joinHandler = nullptr;
            static bool s_jhResolveTried = false;
            if (!s_f_cs_joinHandler && !s_jhResolveTried && g_il2cpp_object_get_class) {
                Il2CppClass* csCls = g_il2cpp_object_get_class(self);
                if (csCls && g_il2cpp_class_get_field_from_name) {
                    const char* names[] = { "_joinAsyncHandler", "joinAsyncHandler",
                                             "_joinHandler", "joinHandler",
                                             "<JoinAsyncHandler>k__BackingField" };
                    for (const char* n : names) {
                        FieldInfo* fi = g_il2cpp_class_get_field_from_name(csCls, n);
                        if (fi) { s_f_cs_joinHandler = fi; break; }
                    }
                }
                s_jhResolveTried = true;
                LogFusion(s_f_cs_joinHandler ? "  Resolved CloudServices._joinAsyncHandler."
                                              : "  Could not resolve CloudServices._joinAsyncHandler.");
            }

            if (s_f_cs_joinHandler) {
                Il2CppObject* jh = nullptr;
                g_il2cpp_field_get_value(self, s_f_cs_joinHandler, &jh);
                char bb[160]; sprintf_s(bb, "  _joinAsyncHandler read = %p", jh); LogFusion(bb);

                if (!jh) {
                    // Race path: Confirmation arrived before the client built
                    // the handler. Buffer self+joinMessage and spawn a replay
                    // worker that polls until the handler appears.
                    s_pendingSelf = self;
                    s_pendingJoin = joinMessage;
                    s_pendingHandlerField = s_f_cs_joinHandler;
                    if (!s_pendingReplayThread) {
                        LogFusion("  _joinAsyncHandler null — spawning replay thread.");
                        s_pendingReplayThread = CreateThread(nullptr, 0, [](LPVOID) -> DWORD {
                            for (int i = 0; i < 200; i++) { // up to ~10s
                                Sleep(50);
                                Il2CppObject* ph = nullptr;
                                if (!s_pendingSelf || !s_pendingHandlerField) continue;
                                g_il2cpp_field_get_value(s_pendingSelf, s_pendingHandlerField, &ph);
                                if (ph) {
                                    Il2CppClass* phCls = g_il2cpp_object_get_class(ph);
                                    if (phCls) {
                                        const char* names[] = { "TrySetResult", "SetResult" };
                                        for (const char* n : names) {
                                            const MethodInfo* mm = g_il2cpp_class_get_method_from_name(phCls, n, 1);
                                            if (mm && mm->methodPointer) {
                                                void* args[1] = { s_pendingJoin };
                                                Il2CppObject* exc = nullptr;
                                                g_il2cpp_runtime_invoke(mm, ph, args, &exc);
                                                char b2[160]; sprintf_s(b2, "  [replay] Invoked _joinAsyncHandler.%s(join) exc=%p", n, exc);
                                                LogFusion(b2);
                                                break;
                                            }
                                        }
                                    }
                                    s_pendingSelf = nullptr;
                                    s_pendingJoin = nullptr;
                                    s_pendingReplayThread = nullptr;
                                    return 0;
                                }
                            }
                            LogFusion("  [replay] handler never appeared within 10s — giving up.");
                            s_pendingSelf = nullptr;
                            s_pendingJoin = nullptr;
                            s_pendingReplayThread = nullptr;
                            return 0;
                        }, nullptr, 0, nullptr);
                    }
                }
                if (jh) {
                    Il2CppClass* jhCls = g_il2cpp_object_get_class(jh);
                    if (jhCls) {
                        // One-shot: enumerate so we see what completion API lives here.
                        static bool s_jhMethodsLogged = false;
                        if (!s_jhMethodsLogged) {
                            LogFusion("  Enumerating methods of _joinAsyncHandler:");
                            void* iter = nullptr;
                            const MethodInfo* mm = nullptr;
                            while ((mm = (const MethodInfo*)g_il2cpp_class_get_methods(jhCls, &iter)) != nullptr) {
                                const char* mname = g_il2cpp_method_get_name(mm);
                                uint32_t pc = g_il2cpp_method_get_param_count ? g_il2cpp_method_get_param_count(mm) : 0;
                                char bb[200]; sprintf_s(bb, "    jh method: %s (params=%u)", mname ? mname : "?", pc);
                                LogFusion(bb);
                            }
                            s_jhMethodsLogged = true;
                        }

                        // Try common completion method names. SetResult/TrySetResult
                        // on TaskCompletionSource<T> take the result as a single arg.
                        const char* complNames[] = { "TrySetResult", "SetResult", "Complete", "Resolve" };
                        for (const char* n : complNames) {
                            const MethodInfo* m2 = g_il2cpp_class_get_method_from_name(jhCls, n, 1);
                            if (m2 && m2->methodPointer) {
                                void* args[1] = { joinMessage };
                                Il2CppObject* exc = nullptr;
                                g_il2cpp_runtime_invoke(m2, jh, args, &exc);
                                char bb[160]; sprintf_s(bb, "  Invoked _joinAsyncHandler.%s(joinMessage) exc=%p", n, exc);
                                LogFusion(bb);
                                break;
                            }
                        }
                    }
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            LogFusion("  EXCEPTION signaling _joinAsyncHandler!");
        }
    }

    LogFusion("hook_HandleJoinMessage EXIT!");
}

// Hook NetworkRunner.StartGame
// Signature: Task<StartGameResult> StartGame(StartGameArgs args)
static Il2CppClass* clsStartGameResult = nullptr;
static Il2CppClass* clsNetworkRunner = nullptr;

typedef Il2CppObject* (*pfStartGame_t)(Il2CppObject* self, void* args, const MethodInfo* method);
static pfStartGame_t orig_StartGame = nullptr;

static Il2CppObject* hook_StartGame(Il2CppObject* self, void* args, const MethodInfo* method) {
    LogFusion("hook_StartGame ENTER! Calling orig_StartGame (passthrough mode).");
    s_localPlayerDispatched = false;
    Il2CppObject* task = nullptr;
    if (orig_StartGame) {
        task = orig_StartGame(self, args, method);
    }
    LogFusion("orig_StartGame returned — task passthrough, no forced completion.");
    return task;
}

// (Legacy aggressive-complete block kept here for reference, disabled.)
#if 0
static Il2CppObject* hook_StartGame_LEGACY_AGGRESSIVE(Il2CppObject* self, void* args, const MethodInfo* method) {
    Il2CppObject* task = orig_StartGame(self, args, method);

    if (task) {
        __try {
            // Universal: resolve Task.m_stateFlags, Task<T>.m_result and
            // StartGameResult.ShutdownReason by NAME at first call. Caches
            // FieldInfo so later calls are a direct field_set_value.
            static FieldInfo* s_f_task_stateFlags = nullptr;
            static FieldInfo* s_f_task_result    = nullptr;
            static FieldInfo* s_f_sgr_reason     = nullptr;
            static bool s_taskResolveTried = false;

            if (!s_taskResolveTried && g_il2cpp_object_get_class &&
                g_il2cpp_class_get_field_from_name) {
                Il2CppClass* taskCls = g_il2cpp_object_get_class(task);
                if (taskCls) {
                    const char* sfNames[] = { "m_stateFlags", "_stateFlags", "stateFlags" };
                    for (const char* n : sfNames) {
                        FieldInfo* fi = g_il2cpp_class_get_field_from_name(taskCls, n);
                        if (fi) { s_f_task_stateFlags = fi; break; }
                    }
                    const char* rNames[] = { "m_result", "_result", "result" };
                    for (const char* n : rNames) {
                        FieldInfo* fi = g_il2cpp_class_get_field_from_name(taskCls, n);
                        if (fi) { s_f_task_result = fi; break; }
                    }
                }
                if (clsStartGameResult) {
                    const char* rsNames[] = { "ShutdownReason", "_shutdownReason",
                                               "shutdownReason", "<ShutdownReason>k__BackingField" };
                    for (const char* n : rsNames) {
                        FieldInfo* fi = g_il2cpp_class_get_field_from_name(clsStartGameResult, n);
                        if (fi) { s_f_sgr_reason = fi; break; }
                    }
                }
                char b[200];
                sprintf_s(b, "  StartGame field resolve: stateFlags=%p result=%p sgr.reason=%p",
                          s_f_task_stateFlags, s_f_task_result, s_f_sgr_reason);
                LogFusion(b);
                s_taskResolveTried = true;
            }

            // Mark the Task as RanToCompletion. The flag value is a .NET BCL
            // constant (not an offset), so it is safe to hardcode.
            if (s_f_task_stateFlags) {
                int32_t ran = 0x1000000; // TASK_STATE_RAN_TO_COMPLETION
                g_il2cpp_field_set_value(task, s_f_task_stateFlags, &ran);
                LogFusion("hook_StartGame: task.m_stateFlags = RanToCompletion (via field_set_value)");
            }

            // Resolve the current result reference by field, patch its reason,
            // or allocate a new StartGameResult if none exists yet.
            Il2CppObject* cur_res = nullptr;
            if (s_f_task_result) {
                g_il2cpp_field_get_value(task, s_f_task_result, &cur_res);
            }
            if (cur_res) {
                if (s_f_sgr_reason) {
                    int32_t ok = 0; // ShutdownReason.Ok
                    g_il2cpp_field_set_value(cur_res, s_f_sgr_reason, &ok);
                    LogFusion("hook_StartGame: existing StartGameResult.ShutdownReason = Ok");
                }
            } else if (clsStartGameResult && g_il2cpp_object_new && s_f_task_result) {
                Il2CppObject* sgr = g_il2cpp_object_new(clsStartGameResult);
                if (sgr) {
                    if (s_f_sgr_reason) {
                        int32_t ok = 0;
                        g_il2cpp_field_set_value(sgr, s_f_sgr_reason, &ok);
                    }
                    g_il2cpp_field_set_value(task, s_f_task_result, &sgr);
                    LogFusion("hook_StartGame: allocated StartGameResult(Ok) and assigned task.m_result");
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            LogFusion("EXCEPTION inside hook_StartGame completing task!");
        }
    } else {
        LogFusion("hook_StartGame: orig_StartGame returned null task!");
    }

    return task;
}
#endif

// FusionNetworkService callbacks & Host Authority Detours
typedef void (*pfOnShutdown_t)(Il2CppObject* self, Il2CppObject* runner, int32_t reason, const MethodInfo* method);
static pfOnShutdown_t orig_OnShutdown = nullptr;
static void hook_OnShutdown(Il2CppObject* self, Il2CppObject* runner, int32_t reason, const MethodInfo* method) {
    char b[160];
    sprintf_s(b, "FusionNetworkService.OnShutdown called with ShutdownReason=%d", reason);
    LogFusion(b);
    if (reason != 0) {
        LogFusion("  -> SUPPRESSED non-zero OnShutdown! Preserving lobby session.");
        return;
    }
    if (orig_OnShutdown) orig_OnShutdown(self, runner, reason, method);
}

typedef int32_t (*pfFusionTimeoutCheck_t)(void* self, const MethodInfo* method);
static pfFusionTimeoutCheck_t orig_FusionTimeoutCheck = nullptr;
static int32_t hook_FusionTimeoutCheck(void* self, const MethodInfo* method) {
    LogFusion("hook_FusionTimeoutCheck returning 0 (ShutdownReason.Ok)");
    return 0; // ShutdownReason.Ok
}

typedef bool (*pfFusionNetworkService_get_IsHost_t)(Il2CppObject* self, const MethodInfo* method);
static pfFusionNetworkService_get_IsHost_t orig_FusionNetworkService_get_IsHost = nullptr;

typedef void (*pfOnPlayerJoined_t)(Il2CppObject* self, Il2CppObject* runner, int32_t playerRef, const MethodInfo* method);
static pfOnPlayerJoined_t orig_OnPlayerJoined = nullptr;

static bool hook_FusionNetworkService_get_IsHost(Il2CppObject* self, const MethodInfo* method) {
    // IMPORTANT: no raw memory writes here. Mimic calls IsHost during UI
    // init long before the FusionNetworkService is fully constructed; the
    // old +0x50 write + +0x38 pointer read + OnPlayerJoined dispatch would
    // AV on a half-initialized instance and kill the game before the
    // main menu. The getter now just returns true. State dispatch is the
    // responsibility of the actual Fusion join flow or a later hook that
    // runs after the Runner is live.
    return true;
}

typedef bool (*pfFusionNetworkService_IsHostPlayer_t)(Il2CppObject* self, int32_t playerRef, const MethodInfo* method);
static pfFusionNetworkService_IsHostPlayer_t orig_FusionNetworkService_IsHostPlayer = nullptr;
static bool hook_FusionNetworkService_IsHostPlayer(Il2CppObject* self, int32_t playerRef, const MethodInfo* method) {
    return true;
}

typedef bool (*pfNetworkRunner_get_IsServer_t)(Il2CppObject* self, const MethodInfo* method);
static pfNetworkRunner_get_IsServer_t orig_NetworkRunner_get_IsServer = nullptr;
static bool hook_NetworkRunner_get_IsServer(Il2CppObject* self, const MethodInfo* method) {
    return true;
}

typedef bool (*pfNetworkRunner_get_IsSharedModeMasterClient_t)(Il2CppObject* self, const MethodInfo* method);
static pfNetworkRunner_get_IsSharedModeMasterClient_t orig_NetworkRunner_get_IsSharedModeMasterClient = nullptr;
static bool hook_NetworkRunner_get_IsSharedModeMasterClient(Il2CppObject* self, const MethodInfo* method) {
    return true;
}

typedef int32_t (*pfNetworkRunner_get_LocalPlayer_t)(Il2CppObject* self, const MethodInfo* method);
static pfNetworkRunner_get_LocalPlayer_t orig_NetworkRunner_get_LocalPlayer = nullptr;
static int32_t hook_NetworkRunner_get_LocalPlayer(Il2CppObject* self, const MethodInfo* method) {
    return 1; // PlayerRef 1
}

typedef bool (*pfNetworkRunner_get_IsRunning_t)(Il2CppObject* self, const MethodInfo* method);
static pfNetworkRunner_get_IsRunning_t orig_NetworkRunner_get_IsRunning = nullptr;
static bool hook_NetworkRunner_get_IsRunning(Il2CppObject* self, const MethodInfo* method) {
    return true;
}

typedef bool (*pfSteam_Lobby_get_IsOwner_t)(void* self, void* p1, const MethodInfo* method);
static pfSteam_Lobby_get_IsOwner_t orig_Steam_Lobby_get_IsOwner = nullptr;
static bool hook_Steam_Lobby_get_IsOwner(void* self, void* p1, const MethodInfo* method) {
    return true;
}

typedef bool (*pfLobbyRules_get_IsOwner_t)(void* self, void* p1, const MethodInfo* method);
static pfLobbyRules_get_IsOwner_t orig_LobbyRules_get_IsOwner = nullptr;
static bool hook_LobbyRules_get_IsOwner(void* self, void* p1, const MethodInfo* method) {
    return true;
}

// -------------------------------------------------------------
// Universal anti-anti-tamper: swallow early UnityEngine.Application.Quit /
// Environment.Exit calls so a content-integrity "judge" cannot kill the
// process before the main menu finishes loading. The user can still quit
// normally once BOOT_QUIT_GRACE_MS has elapsed.
// -------------------------------------------------------------
static const uint64_t BOOT_QUIT_GRACE_MS = 60000;
static uint64_t g_fusionBootTick = 0;

typedef void (*pfApplicationQuit0_t)(const MethodInfo* method);
typedef void (*pfApplicationQuit1_t)(int32_t exitCode, const MethodInfo* method);
typedef void (*pfEnvironmentExit_t)(int32_t exitCode, const MethodInfo* method);
static pfApplicationQuit0_t orig_Application_Quit0 = nullptr;
static pfApplicationQuit1_t orig_Application_Quit1 = nullptr;
static pfEnvironmentExit_t  orig_Environment_Exit  = nullptr;

static bool EarlyBoot() {
    if (!g_fusionBootTick) return true;
    return (GetTickCount64() - g_fusionBootTick) < BOOT_QUIT_GRACE_MS;
}

static void hook_Application_Quit0(const MethodInfo* method) {
    if (EarlyBoot()) {
        LogFusion("hook_Application_Quit() SUPPRESSED (early boot, likely anti-tamper judge).");
        return;
    }
    LogFusion("hook_Application_Quit() passthrough (post-grace, user-driven).");
    if (orig_Application_Quit0) orig_Application_Quit0(method);
}
static void hook_Application_Quit1(int32_t exitCode, const MethodInfo* method) {
    if (EarlyBoot()) {
        char b[160]; sprintf_s(b, "hook_Application_Quit(code=%d) SUPPRESSED (early boot).", exitCode);
        LogFusion(b);
        return;
    }
    if (orig_Application_Quit1) orig_Application_Quit1(exitCode, method);
}
static void hook_Environment_Exit(int32_t exitCode, const MethodInfo* method) {
    if (EarlyBoot()) {
        char b[160]; sprintf_s(b, "hook_Environment_Exit(code=%d) SUPPRESSED (early boot).", exitCode);
        LogFusion(b);
        return;
    }
    if (orig_Environment_Exit) orig_Environment_Exit(exitCode, method);
}

// Short-circuit the whole Photon.Voice pipeline. The native voice stack
// (WebRtcAudioDsp / webrtc-audio.dll / opus_egpv.dll) crashes when the
// Fusion runner identity does not match what it expects — the Recorder
// starts, negotiates the mic, calls into WebRtcAudioDsp.AdjustVoiceInfo and
// AVs. Suppressing Recorder.StartRecording keeps voice off; game logic is
// unaffected. VoiceGate.PhotonVoiceCreated is also neutralized as a
// defense-in-depth second line (and because it is Mimick-specific).
typedef void (*pfRecorder_StartRecording_t)(Il2CppObject* self, const MethodInfo* method);
static pfRecorder_StartRecording_t orig_Recorder_StartRecording = nullptr;
static void hook_Recorder_StartRecording(Il2CppObject* self, const MethodInfo* method) {
    LogFusion("hook_Recorder_StartRecording SUPPRESSED (voice disabled to avoid native AV).");
}

// Mimick.Core.AdminAccess.Settle — swallowed. We cannot know its exact
// static/instance shape at compile time (and reading method->flags here
// risks another crash), so we neutralize it entirely. The getter hooks
// below take over and report level=2 / IsAdmin=true regardless of what
// the real backend tried to settle.
typedef void (*pfAdminAccess_Settle_generic_t)(void*, void*, void*, void*, void*);
static pfAdminAccess_Settle_generic_t orig_AdminAccess_Settle = nullptr;
static void hook_AdminAccess_Settle(void* a, void* b, void* c, void* d, void* e) {
    LogFusion("hook_AdminAccess_Settle SUPPRESSED (admin level overridden by getters).");
}

// Mimick.Core.AdminAccess getters — belt-and-suspenders in case anything
// reads the admin level without going through Settle again.
typedef int32_t (*pfAdminAccess_get_Level_t)(Il2CppObject* self, const MethodInfo* method);
static pfAdminAccess_get_Level_t orig_AdminAccess_get_Level = nullptr;
static int32_t hook_AdminAccess_get_Level(Il2CppObject* self, const MethodInfo* method) {
    return 2;
}
typedef bool (*pfAdminAccess_get_IsAdmin_t)(Il2CppObject* self, const MethodInfo* method);
static pfAdminAccess_get_IsAdmin_t orig_AdminAccess_get_IsAdmin = nullptr;
static bool hook_AdminAccess_get_IsAdmin(Il2CppObject* self, const MethodInfo* method) {
    return true;
}

// LobbyScreen.SetUpAddBot — no-op. Called from LobbyScreen.Start(), goes
// into native Steam lobby code and AVs when the admin level is wrong or
// the lobby is not in the state it expects. We don't need bot support.
typedef void (*pfLobbyScreen_SetUpAddBot_t)(Il2CppObject* self, const MethodInfo* method);
static pfLobbyScreen_SetUpAddBot_t orig_LobbyScreen_SetUpAddBot = nullptr;
static void hook_LobbyScreen_SetUpAddBot(Il2CppObject* self, const MethodInfo* method) {
    LogFusion("hook_LobbyScreen_SetUpAddBot SUPPRESSED (avoid native lobby AV).");
}

typedef void (*pfVoiceGate_PhotonVoiceCreated_t)(Il2CppObject* self, void* paramsStruct, const MethodInfo* method);
static pfVoiceGate_PhotonVoiceCreated_t orig_VoiceGate_PhotonVoiceCreated = nullptr;
static void hook_VoiceGate_PhotonVoiceCreated(Il2CppObject* self, void* paramsStruct, const MethodInfo* method) {
    LogFusion("hook_VoiceGate_PhotonVoiceCreated SUPPRESSED (prevents il2cpp lazy-init crash).");
}

static void hook_OnPlayerJoined(Il2CppObject* self, Il2CppObject* runner, int32_t playerRef, const MethodInfo* method) {
    char b[160];
    sprintf_s(b, "FusionNetworkService.OnPlayerJoined called! playerRef=%d", playerRef);
    LogFusion(b);
    if (orig_OnPlayerJoined) orig_OnPlayerJoined(self, runner, playerRef, method);
}

// -------------------------------------------------------------
// Mimick Ownership Gate Bypass Hooks
// -------------------------------------------------------------
static bool hook_GameOwnership_get_Blocked(const MethodInfo*) { return false; }
static bool hook_GameOwnership_get_Missing(const MethodInfo*) { return false; }
static bool hook_GameOwnership_get_GateArmed(const MethodInfo*) { return false; }
static bool hook_GameOwnership_get_Resolved(const MethodInfo*) { return true; }
static void hook_GameOwnership_Apply(Il2CppString*, const MethodInfo*) {}
static void hook_GameOwnership_ApplyGate(Il2CppString*, const MethodInfo*) {}
static void hook_GameOwnership_Settle(bool, bool, bool, const MethodInfo*) {}
static void hook_GameOwnership_ForceForTesting(bool, bool, const MethodInfo*) {}

static bool hook_OwnershipGate_get_Raised(const MethodInfo*) { return false; }
static void hook_OwnershipGate_Raise(const MethodInfo*) {}

static void HookMethod(Il2CppClass* cls, const char* name, int params, void* detour, void** orig, const char* label) {
    if (!cls) return;
    const MethodInfo* m = g_il2cpp_class_get_method_from_name(cls, name, params);
    if (m && m->methodPointer) {
        if (MH_CreateHook(m->methodPointer, detour, orig) == MH_OK) {
            MH_EnableHook(m->methodPointer);
            char b[160]; sprintf_s(b, "Installed hook: %s", label);
            LogFusion(b);
        }
    }
}

DWORD WINAPI FusionPatchThread(LPVOID) {
    LogFusion("FusionPatchThread started.");
    for (int i = 0; i < 600; i++) {
        if (GetModuleHandleA("GameAssembly.dll") && g_il2cpp_domain_get && g_il2cpp_domain_get()) break;
        Sleep(100);
    }
    
    Il2CppDomain* domain = g_il2cpp_domain_get ? g_il2cpp_domain_get() : nullptr;
    if (!domain) {
        LogFusion("FusionPatchThread: domain not available.");
        return 0;
    }
    if (g_il2cpp_thread_attach) g_il2cpp_thread_attach(domain);

    size_t asmCount = 0;
    const Il2CppAssembly** assemblies = g_il2cpp_domain_get_assemblies ? g_il2cpp_domain_get_assemblies(domain, &asmCount) : nullptr;
    if (!assemblies) {
        LogFusion("FusionPatchThread: failed to get assemblies.");
        return 0;
    }

    Il2CppClass* clsPhotonPeer = nullptr;
    Il2CppClass* clsPeerBase = nullptr;
    Il2CppClass* clsEnetPeer = nullptr;
    Il2CppClass* clsTPeer = nullptr;
    Il2CppClass* clsRealtimeClient = nullptr;
    Il2CppClass* clsGameOwnership = nullptr;
    Il2CppClass* clsOwnershipGate = nullptr;
    Il2CppClass* clsCommunicatorBase = nullptr;
    Il2CppClass* clsJoin = nullptr;
    Il2CppClass* clsJoinMessageType = nullptr;
    Il2CppClass* clsCloudCommunicator = nullptr;
    Il2CppClass* clsCloudServices = nullptr;
    Il2CppClass* clsSimulationModes = nullptr;
    Il2CppClass* clsGameMode = nullptr;
    Il2CppClass* clsFusionNetService = nullptr;
    Il2CppClass* clsUnityApplication = nullptr;
    Il2CppClass* clsEnvironment     = nullptr;

    for (size_t i = 0; i < asmCount; i++) {
        const Il2CppImage* img = g_il2cpp_assembly_get_image(assemblies[i]);
        if (!img) continue;

        if (!clsPhotonPeer)         clsPhotonPeer         = g_il2cpp_class_from_name(img, "Photon.Client", "PhotonPeer");
        if (!clsPeerBase)           clsPeerBase           = g_il2cpp_class_from_name(img, "Photon.Client", "PeerBase");
        if (!clsEnetPeer)           clsEnetPeer           = g_il2cpp_class_from_name(img, "Photon.Client", "EnetPeer");
        if (!clsTPeer)              clsTPeer              = g_il2cpp_class_from_name(img, "Photon.Client", "TPeer");
        if (!clsRealtimeClient)     clsRealtimeClient     = g_il2cpp_class_from_name(img, "Photon.Realtime", "RealtimeClient");
        if (!clsRealtimeClient)     clsRealtimeClient     = g_il2cpp_class_from_name(img, "Fusion.Photon.Realtime", "RealtimeClient");
        if (!clsGameOwnership)      clsGameOwnership      = g_il2cpp_class_from_name(img, "Mimick.Core", "GameOwnership");
        if (!clsOwnershipGate)      clsOwnershipGate      = g_il2cpp_class_from_name(img, "Mimick.UI", "OwnershipGate");
        if (!clsCommunicatorBase)   clsCommunicatorBase   = g_il2cpp_class_from_name(img, "Fusion.Protocol", "CommunicatorBase");
        if (!clsJoin)               clsJoin               = g_il2cpp_class_from_name(img, "Fusion.Protocol", "Join");
        if (!clsJoinMessageType)    clsJoinMessageType    = g_il2cpp_class_from_name(img, "Fusion.Protocol", "JoinMessageType");
        if (!clsCloudCommunicator)  clsCloudCommunicator  = g_il2cpp_class_from_name(img, "Fusion", "CloudCommunicator");
        if (!clsCloudServices)      clsCloudServices      = g_il2cpp_class_from_name(img, "Fusion", "CloudServices");
        if (!clsSimulationModes)    clsSimulationModes    = g_il2cpp_class_from_name(img, "Fusion", "SimulationModes");
        if (!clsSimulationModes)    clsSimulationModes    = g_il2cpp_class_from_name(img, "Fusion.Protocol", "SimulationModes");
        if (!clsGameMode)           clsGameMode           = g_il2cpp_class_from_name(img, "Fusion", "GameMode");
        if (!clsFusionNetService)   clsFusionNetService   = g_il2cpp_class_from_name(img, "Mimick.FusionNet", "FusionNetworkService");
        if (!clsNetworkRunner)      clsNetworkRunner      = g_il2cpp_class_from_name(img, "Fusion", "NetworkRunner");
        if (!clsStartGameResult)    clsStartGameResult    = g_il2cpp_class_from_name(img, "Fusion", "StartGameResult");
        if (!clsUnityApplication)   clsUnityApplication   = g_il2cpp_class_from_name(img, "UnityEngine", "Application");
        if (!clsEnvironment)        clsEnvironment        = g_il2cpp_class_from_name(img, "System", "Environment");
    }

    // Mimick voice gate — look up & neutralize PhotonVoiceCreated to prevent
    // the known il2cpp lazy-init crash in Photon.Voice.Recorder.Update.
    {
        Il2CppClass* clsVoiceGate = nullptr;
        for (size_t i = 0; i < asmCount && !clsVoiceGate; i++) {
            const Il2CppImage* img = g_il2cpp_assembly_get_image(assemblies[i]);
            if (!img) continue;
            clsVoiceGate = g_il2cpp_class_from_name(img, "Mimick.FusionNet", "VoiceGate");
        }
        if (clsVoiceGate && g_il2cpp_class_get_method_from_name) {
            const MethodInfo* m = g_il2cpp_class_get_method_from_name(clsVoiceGate, "PhotonVoiceCreated", 1);
            if (m && m->methodPointer) {
                MH_CreateHook(m->methodPointer, (LPVOID)&hook_VoiceGate_PhotonVoiceCreated, (LPVOID*)&orig_VoiceGate_PhotonVoiceCreated);
                MH_EnableHook(m->methodPointer);
                LogFusion("Hooked Mimick.FusionNet.VoiceGate.PhotonVoiceCreated (SUPPRESS).");
            }
        }
    }

    // Mimick admin-level bypass. We let the native Settle run (so Mimic
    // records that the server has answered) and override every bool/int
    // getter on AdminAccess so the stored "level 0" is never visible to
    // callers. Fully reflection-driven: enumerate the class methods and
    // override every parameterless getter whose name starts with "get_".
    {
        Il2CppClass* clsAdminAccess = nullptr;
        for (size_t i = 0; i < asmCount && !clsAdminAccess; i++) {
            const Il2CppImage* img = g_il2cpp_assembly_get_image(assemblies[i]);
            if (!img) continue;
            clsAdminAccess = g_il2cpp_class_from_name(img, "Mimick.Core", "AdminAccess");
        }
        if (clsAdminAccess) {
            LogFusion("Found Mimick.Core.AdminAccess! Enumerating members:");
            void* iter = nullptr;
            const MethodInfo* m = nullptr;
            while ((m = (const MethodInfo*)g_il2cpp_class_get_methods(clsAdminAccess, &iter)) != nullptr) {
                const char* mname = g_il2cpp_method_get_name(m);
                uint32_t pcount = g_il2cpp_method_get_param_count ? g_il2cpp_method_get_param_count(m) : 0;
                if (!mname || !m->methodPointer) continue;
                char b[160]; sprintf_s(b, "  AdminAccess method: %s (params=%u)", mname, pcount);
                LogFusion(b);

                if (pcount == 0 && strncmp(mname, "get_", 4) == 0) {
                    if (strstr(mname, "Admin") || strstr(mname, "Owner") ||
                        strstr(mname, "Author") || strstr(mname, "Moderator") ||
                        strstr(mname, "Resolved") || strstr(mname, "Settled") ||
                        strstr(mname, "HasValue") || strstr(mname, "Ready") ||
                        strstr(mname, "Can")) {
                        MH_CreateHook(m->methodPointer, (LPVOID)&hook_AdminAccess_get_IsAdmin, (LPVOID*)&orig_AdminAccess_get_IsAdmin);
                        MH_EnableHook(m->methodPointer);
                        sprintf_s(b, "  -> hooked %s to return true", mname);
                        LogFusion(b);
                    } else if (strstr(mname, "Level") || strstr(mname, "Rank") ||
                               strstr(mname, "Tier")) {
                        MH_CreateHook(m->methodPointer, (LPVOID)&hook_AdminAccess_get_Level, (LPVOID*)&orig_AdminAccess_get_Level);
                        MH_EnableHook(m->methodPointer);
                        sprintf_s(b, "  -> hooked %s to return 2", mname);
                        LogFusion(b);
                    }
                }
            }
        } else {
            LogFusion("Mimick.Core.AdminAccess class not resolved — admin level bypass not installed.");
        }
    }

    // Mimick.UI.LobbyScreen.SetUpAddBot — short-circuit the "add bot" setup
    // which calls into Steam lobby native code that AVs on our fake lobby.
    {
        Il2CppClass* clsLobbyScreen = nullptr;
        for (size_t i = 0; i < asmCount && !clsLobbyScreen; i++) {
            const Il2CppImage* img = g_il2cpp_assembly_get_image(assemblies[i]);
            if (!img) continue;
            clsLobbyScreen = g_il2cpp_class_from_name(img, "Mimick.UI", "LobbyScreen");
        }
        if (clsLobbyScreen && g_il2cpp_class_get_method_from_name) {
            if (const MethodInfo* m = g_il2cpp_class_get_method_from_name(clsLobbyScreen, "SetUpAddBot", 0)) {
                if (m->methodPointer) {
                    MH_CreateHook(m->methodPointer, (LPVOID)&hook_LobbyScreen_SetUpAddBot, (LPVOID*)&orig_LobbyScreen_SetUpAddBot);
                    MH_EnableHook(m->methodPointer);
                    LogFusion("Hooked Mimick.UI.LobbyScreen.SetUpAddBot (SUPPRESS).");
                }
            } else {
                LogFusion("Mimick.UI.LobbyScreen.SetUpAddBot not found.");
            }
        } else {
            LogFusion("Mimick.UI.LobbyScreen class not resolved.");
        }
    }

    // Photon.Voice Recorder.StartRecording — hard-disable to avoid the
    // native crash in webrtc-audio.dll / WebRtcAudioDsp.AdjustVoiceInfo.
    {
        Il2CppClass* clsRecorder = nullptr;
        for (size_t i = 0; i < asmCount && !clsRecorder; i++) {
            const Il2CppImage* img = g_il2cpp_assembly_get_image(assemblies[i]);
            if (!img) continue;
            clsRecorder = g_il2cpp_class_from_name(img, "Photon.Voice.Unity", "Recorder");
        }
        if (clsRecorder && g_il2cpp_class_get_method_from_name) {
            const MethodInfo* m = g_il2cpp_class_get_method_from_name(clsRecorder, "StartRecording", 0);
            if (m && m->methodPointer) {
                MH_CreateHook(m->methodPointer, (LPVOID)&hook_Recorder_StartRecording, (LPVOID*)&orig_Recorder_StartRecording);
                MH_EnableHook(m->methodPointer);
                LogFusion("Hooked Photon.Voice.Unity.Recorder.StartRecording (SUPPRESS).");
            } else {
                LogFusion("Photon.Voice.Unity.Recorder.StartRecording not found by reflection.");
            }
        } else {
            LogFusion("Photon.Voice.Unity.Recorder class not resolved — voice stack bypass not installed.");
        }
    }

    // Mark boot time for the anti-anti-tamper quit-grace window.
    g_fusionBootTick = GetTickCount64();

    // Install universal Application.Quit / Environment.Exit swallow hooks.
    // These catch BOTH overloads of Application.Quit() and the Environment.Exit(int)
    // path, blocking any early self-quit from a content-integrity "judge".
    if (clsUnityApplication && g_il2cpp_class_get_method_from_name) {
        const MethodInfo* mQuit0 = g_il2cpp_class_get_method_from_name(clsUnityApplication, "Quit", 0);
        const MethodInfo* mQuit1 = g_il2cpp_class_get_method_from_name(clsUnityApplication, "Quit", 1);
        if (mQuit0 && mQuit0->methodPointer) {
            MH_CreateHook(mQuit0->methodPointer, (LPVOID)&hook_Application_Quit0, (LPVOID*)&orig_Application_Quit0);
            MH_EnableHook(mQuit0->methodPointer);
            LogFusion("Hooked UnityEngine.Application.Quit() [0 args] — early quit grace armed.");
        } else {
            LogFusion("UnityEngine.Application.Quit() [0 args] not found by reflection.");
        }
        if (mQuit1 && mQuit1->methodPointer) {
            MH_CreateHook(mQuit1->methodPointer, (LPVOID)&hook_Application_Quit1, (LPVOID*)&orig_Application_Quit1);
            MH_EnableHook(mQuit1->methodPointer);
            LogFusion("Hooked UnityEngine.Application.Quit(int) — early quit grace armed.");
        } else {
            LogFusion("UnityEngine.Application.Quit(int) not found by reflection.");
        }
    } else {
        LogFusion("UnityEngine.Application class not resolved — quit hooks NOT installed.");
    }
    if (clsEnvironment && g_il2cpp_class_get_method_from_name) {
        const MethodInfo* mExit = g_il2cpp_class_get_method_from_name(clsEnvironment, "Exit", 1);
        if (mExit && mExit->methodPointer) {
            MH_CreateHook(mExit->methodPointer, (LPVOID)&hook_Environment_Exit, (LPVOID*)&orig_Environment_Exit);
            MH_EnableHook(mExit->methodPointer);
            LogFusion("Hooked System.Environment.Exit(int) — early exit grace armed.");
        }
    }

    HMODULE hGA = GetModuleHandleA("GameAssembly.dll");
    my_il2cpp_class_get_fields = (pf_il2cpp_class_get_fields_t)GetProcAddress(hGA, "il2cpp_class_get_fields");
    my_il2cpp_field_get_name = (pf_il2cpp_field_get_name_t)GetProcAddress(hGA, "il2cpp_field_get_name");
    my_il2cpp_field_get_offset = (pf_il2cpp_field_get_offset_t)GetProcAddress(hGA, "il2cpp_field_get_offset");
    typedef void (*pf_field_static_get_value_t)(FieldInfo*, void*);
    pf_field_static_get_value_t p_static_get = (pf_field_static_get_value_t)GetProcAddress(hGA, "il2cpp_field_static_get_value");

    if (clsSimulationModes) {
        LogFusion("Found SimulationModes! Enumerating fields:");
        if (my_il2cpp_class_get_fields && my_il2cpp_field_get_name) {
            void* iter = nullptr;
            FieldInfo* f = nullptr;
            while ((f = my_il2cpp_class_get_fields(clsSimulationModes, &iter)) != nullptr) {
                const char* fname = my_il2cpp_field_get_name(f);
                if (!fname || strcmp(fname, "value__") == 0) continue;
                int32_t val = 0;
                __try {
                    if (p_static_get) p_static_get(f, &val);
                    char b[120]; sprintf_s(b, "  SimulationModes.%s = %d", fname, val);
                    LogFusion(b);
                } __except (EXCEPTION_EXECUTE_HANDLER) {}
            }
        }
    }

    if (clsGameMode) {
        LogFusion("Found GameMode! Enumerating fields:");
        if (my_il2cpp_class_get_fields && my_il2cpp_field_get_name) {
            void* iter = nullptr;
            FieldInfo* f = nullptr;
            while ((f = my_il2cpp_class_get_fields(clsGameMode, &iter)) != nullptr) {
                const char* fname = my_il2cpp_field_get_name(f);
                if (!fname || strcmp(fname, "value__") == 0) continue;
                int32_t val = 0;
                __try {
                    if (p_static_get) p_static_get(f, &val);
                    char b[120]; sprintf_s(b, "  GameMode.%s = %d", fname, val);
                    LogFusion(b);
                } __except (EXCEPTION_EXECUTE_HANDLER) {}
            }
        }
    }

    if (clsFusionNetService) {
        uintptr_t gaBase = (uintptr_t)GetModuleHandleA("GameAssembly.dll");
        LogFusion("Found Mimick.FusionNet.FusionNetworkService! Enumerating methods:");
        void* iter = nullptr;
        const MethodInfo* m = nullptr;
        while ((m = (const MethodInfo*)g_il2cpp_class_get_methods(clsFusionNetService, &iter)) != nullptr) {
            const char* mname = g_il2cpp_method_get_name(m);
            uint32_t pcount = g_il2cpp_method_get_param_count ? g_il2cpp_method_get_param_count(m) : 0;
            uintptr_t rva = m->methodPointer ? ((uintptr_t)m->methodPointer - gaBase) : 0;
            char b[160]; sprintf_s(b, "  FusionNetworkService method: %s (params=%u) RVA=0x%llX", mname, pcount, (unsigned long long)rva);
            LogFusion(b);

            if (strcmp(mname, "OnShutdown") == 0 && pcount == 2 && m->methodPointer) {
                MH_CreateHook(m->methodPointer, (LPVOID)&hook_OnShutdown, (LPVOID*)&orig_OnShutdown);
                MH_EnableHook(m->methodPointer);
                LogFusion("Hooked FusionNetworkService.OnShutdown");
            }
            // NOTE: get_IsHost / IsHostPlayer hooks REMOVED for the same reason as
            // the NetworkRunner getters: forcing a client to self-report as host
            // breaks VoiceGate / Mimick host-only init paths and crashes il2cpp.
            else if (strcmp(mname, "OnPlayerJoined") == 0 && pcount == 2 && m->methodPointer) {
                MH_CreateHook(m->methodPointer, (LPVOID)&hook_OnPlayerJoined, (LPVOID*)&orig_OnPlayerJoined);
                MH_EnableHook(m->methodPointer);
                LogFusion("Hooked FusionNetworkService.OnPlayerJoined");
            }
        }
    }

    if (clsJoinMessageType) {
        LogFusion("Found Fusion.Protocol.JoinMessageType!");
        FieldInfo* fConf = g_il2cpp_class_get_field_from_name(clsJoinMessageType, "Confirmation");
        if (fConf && p_static_get) {
            p_static_get(fConf, &g_confVal);
        }
        char b[120]; sprintf_s(b, "  JoinMessageType.Confirmation enum value = %d", g_confVal);
        LogFusion(b);
    }

    if (clsJoin) {
        LogFusion("Found Fusion.Protocol.Join! Enumerating fields:");
        if (my_il2cpp_class_get_fields && my_il2cpp_field_get_name) {
            void* fiter = nullptr;
            FieldInfo* f = nullptr;
            while ((f = my_il2cpp_class_get_fields(clsJoin, &fiter)) != nullptr) {
                const char* fname = my_il2cpp_field_get_name(f);
                uint32_t foff = my_il2cpp_field_get_offset ? my_il2cpp_field_get_offset(f) : 0;
                char b[160]; sprintf_s(b, "  Join field: '%s' offset=0x%X", fname ? fname : "null", foff);
                LogFusion(b);

                if (fname) {
                    if (_stricmp(fname, "type") == 0) f_Join_Type = f;
                    else if (_stricmp(fname, "gamemode") == 0) f_Join_GameMode = f;
                    else if (_stricmp(fname, "playerRef") == 0 || _stricmp(fname, "actorNr") == 0 || _stricmp(fname, "actorId") == 0) f_Join_ActorNr = f;
                    else if (_stricmp(fname, "networkConfig") == 0) f_Join_NetworkConfig = f;
                    else if (_stricmp(fname, "uniqueID") == 0) f_Join_uniqueID = f;
                    else if (_stricmp(fname, "peerMode") == 0) f_Join_PeerMode = f;
                    else if (_stricmp(fname, "mode") == 0) f_Join_Mode = f;
                }
            }
        }
        if (!f_Join_Type) f_Join_Type = g_il2cpp_class_get_field_from_name(clsJoin, "type");
        if (!f_Join_ActorNr) f_Join_ActorNr = g_il2cpp_class_get_field_from_name(clsJoin, "playerRef");
        char b[160];
        sprintf_s(b, "  Resolved Join fields: type=%p, playerRef=%p, NetworkConfig=%p, uniqueID=%p, peerMode=%p",
                  f_Join_Type, f_Join_ActorNr, f_Join_NetworkConfig, f_Join_uniqueID, f_Join_PeerMode);
        LogFusion(b);
    }

    if (clsCloudServices) {
        LogFusion("Found Fusion.CloudServices! Enumerating fields first:");
        if (my_il2cpp_class_get_fields && my_il2cpp_field_get_name) {
            void* fiter = nullptr;
            FieldInfo* f = nullptr;
            while ((f = my_il2cpp_class_get_fields(clsCloudServices, &fiter)) != nullptr) {
                const char* fname = my_il2cpp_field_get_name(f);
                uint32_t foff = my_il2cpp_field_get_offset ? my_il2cpp_field_get_offset(f) : 0;
                char b[200]; sprintf_s(b, "  CloudServices field: '%s' offset=0x%X", fname ? fname : "?", foff);
                LogFusion(b);
            }
        }
        LogFusion("Found Fusion.CloudServices! Enumerating methods:");
        uintptr_t gaBase = (uintptr_t)GetModuleHandleA("GameAssembly.dll");
        void* iter = nullptr;
        const MethodInfo* m = nullptr;
        while ((m = (const MethodInfo*)g_il2cpp_class_get_methods(clsCloudServices, &iter)) != nullptr) {
            const char* mname = g_il2cpp_method_get_name(m);
            uint32_t pcount = g_il2cpp_method_get_param_count ? g_il2cpp_method_get_param_count(m) : 0;
            uintptr_t rva = m->methodPointer ? ((uintptr_t)m->methodPointer - gaBase) : 0;
            char b[160]; sprintf_s(b, "  CloudServices method: %s (params=%u) RVA=0x%llX", mname, pcount, (unsigned long long)rva);
            LogFusion(b);

            if (strcmp(mname, "HandleJoinMessage") == 0 && pcount == 2 && m->methodPointer) {
                MH_CreateHook(m->methodPointer, (LPVOID)&hook_HandleJoinMessage, (LPVOID*)&orig_HandleJoinMessage);
                MH_EnableHook(m->methodPointer);
                LogFusion("Hooked CloudServices.HandleJoinMessage!");
            }
            else if (strcmp(mname, "get_CurrentJoinStage") == 0 && pcount == 0 && m->methodPointer) {
                MH_CreateHook(m->methodPointer, (LPVOID)&hook_AdminAccess_get_Level, (LPVOID*)&orig_AdminAccess_get_Level);
                MH_EnableHook(m->methodPointer);
                LogFusion("Hooked CloudServices.get_CurrentJoinStage (returns 2 = Joined).");
            }
        }
    }

    // Hook NetworkRunner.StartGame + related accessors — all resolved by
    // reflection (Il2CppClass method enumeration), no hardcoded RVA.
    {
        if (clsNetworkRunner) {
            LogFusion("Found Fusion.NetworkRunner! Installing StartGame and Host hooks...");
            void* iter = nullptr;
            const MethodInfo* m = nullptr;
            while ((m = (const MethodInfo*)g_il2cpp_class_get_methods(clsNetworkRunner, &iter)) != nullptr) {
                const char* mname = g_il2cpp_method_get_name(m);
                uint32_t pcount = g_il2cpp_method_get_param_count ? g_il2cpp_method_get_param_count(m) : 0;
                if (mname && strcmp(mname, "StartGame") == 0 && pcount == 1 && m->methodPointer) {
                    MH_CreateHook(m->methodPointer, (LPVOID)&hook_StartGame, (LPVOID*)&orig_StartGame);
                    MH_EnableHook(m->methodPointer);
                    LogFusion("Hooked NetworkRunner.StartGame via reflection!");
                }
                // NOTE: get_IsServer / get_IsSharedModeMasterClient / get_LocalPlayer /
                // get_IsRunning hooks REMOVED. Returning a hardcoded true/1 lies to
                // the voice stack, scene director and host-only subsystems. VoiceGate
                // then initializes an audio pipeline in Host mode on a client-only
                // Runner and crashes il2cpp lazy class init on a class that was
                // never prepared for that configuration. Let the real NetworkRunner
                // answer these; the state-faking belongs on the server (LuxonCore),
                // not in client getters.
            }
        }
    }

    if (clsCloudCommunicator) {
        LogFusion("Found Fusion.CloudCommunicator! Enumerating methods:");
        uintptr_t gaBase = (uintptr_t)GetModuleHandleA("GameAssembly.dll");
        void* iter = nullptr;
        const MethodInfo* m = nullptr;
        while ((m = (const MethodInfo*)g_il2cpp_class_get_methods(clsCloudCommunicator, &iter)) != nullptr) {
            const char* mname = g_il2cpp_method_get_name(m);
            uint32_t pcount = g_il2cpp_method_get_param_count ? g_il2cpp_method_get_param_count(m) : 0;
            uintptr_t rva = m->methodPointer ? ((uintptr_t)m->methodPointer - gaBase) : 0;
            char b[160]; sprintf_s(b, "  CloudCommunicator method: %s (params=%u) RVA=0x%llX", mname, pcount, (unsigned long long)rva);
            LogFusion(b);

            if (strcmp(mname, "OnEvent") == 0 && pcount == 1 && m->methodPointer) {
                MH_CreateHook(m->methodPointer, (LPVOID)&hook_CloudCommunicator_OnEvent, (LPVOID*)&orig_CloudCommunicator_OnEvent);
                MH_EnableHook(m->methodPointer);
                LogFusion("Hooked CloudCommunicator.OnEvent");
            }
        }
    }

    if (clsCommunicatorBase) {
        LogFusion("Found Fusion.Protocol.CommunicatorBase! Installing PushPackage hook...");
        void* iter = nullptr;
        const MethodInfo* m = nullptr;
        while ((m = (const MethodInfo*)g_il2cpp_class_get_methods(clsCommunicatorBase, &iter)) != nullptr) {
            const char* name = g_il2cpp_method_get_name(m);
            if (name && strcmp(name, "PushPackage") == 0 && m->methodPointer) {
                MH_CreateHook(m->methodPointer, (LPVOID)&hook_PushPackage, (LPVOID*)&orig_PushPackage);
                MH_EnableHook(m->methodPointer);
                LogFusion("Hooked CommunicatorBase.PushPackage");
                break;
            }
        }
    }

    // 1. Bypass Mimick Ownership Check ("Acheter le jeu")
    if (clsGameOwnership) {
        LogFusion("Found Mimick.Core.GameOwnership! Installing ownership bypass...");
        void* orig = nullptr;
        HookMethod(clsGameOwnership, "get_Blocked", 0, (void*)&hook_GameOwnership_get_Blocked, &orig, "GameOwnership.get_Blocked");
        HookMethod(clsGameOwnership, "get_Missing", 0, (void*)&hook_GameOwnership_get_Missing, &orig, "GameOwnership.get_Missing");
        HookMethod(clsGameOwnership, "get_GateArmed", 0, (void*)&hook_GameOwnership_get_GateArmed, &orig, "GameOwnership.get_GateArmed");
        HookMethod(clsGameOwnership, "get_Resolved", 0, (void*)&hook_GameOwnership_get_Resolved, &orig, "GameOwnership.get_Resolved");
        HookMethod(clsGameOwnership, "Apply", 1, (void*)&hook_GameOwnership_Apply, &orig, "GameOwnership.Apply");
        HookMethod(clsGameOwnership, "ApplyGate", 1, (void*)&hook_GameOwnership_ApplyGate, &orig, "GameOwnership.ApplyGate");
        HookMethod(clsGameOwnership, "Settle", 3, (void*)&hook_GameOwnership_Settle, &orig, "GameOwnership.Settle");
        HookMethod(clsGameOwnership, "ForceForTesting", 2, (void*)&hook_GameOwnership_ForceForTesting, &orig, "GameOwnership.ForceForTesting");
    }

    if (clsOwnershipGate) {
        LogFusion("Found Mimick.UI.OwnershipGate! Installing gate bypass...");
        void* orig = nullptr;
        HookMethod(clsOwnershipGate, "get_Raised", 0, (void*)&hook_OwnershipGate_get_Raised, &orig, "OwnershipGate.get_Raised");
        HookMethod(clsOwnershipGate, "Raise", 0, (void*)&hook_OwnershipGate_Raise, &orig, "OwnershipGate.Raise");
    }

    // 2. RealtimeClient NameServerAddress Hook
    if (clsRealtimeClient) {
        const PropertyInfo* nsProp = g_il2cpp_class_get_property_from_name(clsRealtimeClient, "NameServerAddress");
        if (nsProp) {
            const MethodInfo* getNS = g_il2cpp_property_get_get_method((PropertyInfo*)nsProp);
            if (getNS && getNS->methodPointer) {
                MH_CreateHook(getNS->methodPointer, (LPVOID)&hook_RTC_GetNameServerAddress, (LPVOID*)&orig_RTC_GetNameServerAddress);
                MH_EnableHook(getNS->methodPointer);
                LogFusion("Hooked RealtimeClient.NameServerAddress");
            }
        }
    }

    // 3. Photon.Client.PhotonPeer Hooks (Connect & Encryption)
    if (clsPhotonPeer && clsPeerBase) {
        f_peerBase = g_il2cpp_class_get_field_from_name(clsPhotonPeer, "peerBase");
        f_isEncryptionAvailable = g_il2cpp_class_get_field_from_name(clsPeerBase, "isEncryptionAvailable");

        void* iter = nullptr;
        const MethodInfo* m = nullptr;
        int connectIdx = 0;
        while ((m = (const MethodInfo*)g_il2cpp_class_get_methods(clsPhotonPeer, &iter)) != nullptr) {
            const char* name = g_il2cpp_method_get_name(m);
            if (name && strcmp(name, "Connect") == 0 && m->methodPointer) {
                if (connectIdx == 0) {
                    MH_CreateHook(m->methodPointer, (LPVOID)&hook_PhotonPeer_Connect_A, (LPVOID*)&orig_PhotonPeer_Connect_A);
                    MH_EnableHook(m->methodPointer);
                    LogFusion("Hooked PhotonPeer.Connect [Overload A]");
                    connectIdx++;
                } else if (connectIdx == 1) {
                    MH_CreateHook(m->methodPointer, (LPVOID)&hook_PhotonPeer_Connect_B, (LPVOID*)&orig_PhotonPeer_Connect_B);
                    MH_EnableHook(m->methodPointer);
                    LogFusion("Hooked PhotonPeer.Connect [Overload B]");
                    connectIdx++;
                }
            }
        }

        iter = nullptr;
        while ((m = (const MethodInfo*)g_il2cpp_class_get_methods(clsPeerBase, &iter)) != nullptr) {
            const char* name = g_il2cpp_method_get_name(m);
            if (name && strcmp(name, "EnqueueStatusCallback") == 0) {
                m_EnqueueStatusCallback = m;
                break;
            }
        }

        const MethodInfo* mEstablish = g_il2cpp_class_get_method_from_name(clsPhotonPeer, "EstablishEncryption", 0);
        if (mEstablish && mEstablish->methodPointer) {
            MH_CreateHook(mEstablish->methodPointer, (LPVOID)&hook_EstablishEncryption, (LPVOID*)&orig_EstablishEncryption);
            MH_EnableHook(mEstablish->methodPointer);
            LogFusion("Hooked PhotonPeer.EstablishEncryption");
        }

        const PropertyInfo* propEnc = g_il2cpp_class_get_property_from_name(clsPhotonPeer, "IsEncryptionAvailable");
        if (propEnc) {
            const MethodInfo* getEnc = g_il2cpp_property_get_get_method((PropertyInfo*)propEnc);
            if (getEnc && getEnc->methodPointer) {
                MH_CreateHook(getEnc->methodPointer, (LPVOID)&hook_get_IsEncryptionAvailable, (LPVOID*)&orig_get_IsEncryptionAvailable);
                MH_EnableHook(getEnc->methodPointer);
                LogFusion("Hooked PhotonPeer.get_IsEncryptionAvailable");
            }
        }

        iter = nullptr;
        while ((m = (const MethodInfo*)g_il2cpp_class_get_methods(clsPeerBase, &iter)) != nullptr) {
            const char* name = g_il2cpp_method_get_name(m);
            if (name && strcmp(name, "IsTransportEncrypted") == 0 && m->methodPointer) {
                MH_CreateHook(m->methodPointer, (LPVOID)&hook_IsTransportEncrypted, (LPVOID*)&orig_PeerBase_IsTransportEncrypted);
                MH_EnableHook(m->methodPointer);
                LogFusion("Hooked PeerBase.IsTransportEncrypted");
                break;
            }
        }
    }

    if (clsEnetPeer) {
        void* iter = nullptr;
        const MethodInfo* m = nullptr;
        while ((m = (const MethodInfo*)g_il2cpp_class_get_methods(clsEnetPeer, &iter)) != nullptr) {
            const char* name = g_il2cpp_method_get_name(m);
            if (name && strcmp(name, "IsTransportEncrypted") == 0 && m->methodPointer) {
                MH_CreateHook(m->methodPointer, (LPVOID)&hook_IsTransportEncrypted, (LPVOID*)&orig_EnetPeer_IsTransportEncrypted);
                MH_EnableHook(m->methodPointer);
                LogFusion("Hooked EnetPeer.IsTransportEncrypted");
                break;
            }
        }
    }

    if (clsTPeer) {
        void* iter = nullptr;
        const MethodInfo* m = nullptr;
        while ((m = (const MethodInfo*)g_il2cpp_class_get_methods(clsTPeer, &iter)) != nullptr) {
            const char* name = g_il2cpp_method_get_name(m);
            if (name && strcmp(name, "IsTransportEncrypted") == 0 && m->methodPointer) {
                MH_CreateHook(m->methodPointer, (LPVOID)&hook_IsTransportEncrypted, (LPVOID*)&orig_TPeer_IsTransportEncrypted);
                MH_EnableHook(m->methodPointer);
                LogFusion("Hooked TPeer.IsTransportEncrypted");
                break;
            }
        }
    }

    LogFusion("FusionPatchThread completed initialization.");
    return 0;
}
