with open(r'E:\photon\Loader\Payload.cpp', 'r', encoding='utf-8') as f:
    txt = f.read()

target = '''            if (fpImg) {
// Facepunch methods natively handled by real Steam backend via AppId 480

                  MonoClass* scCls = (MonoClass*)g_mono_class(fpImg, "Steamworks", "SteamClient");'''

replacement = '''            if (fpImg) {
                  MonoClass* slmCls = (MonoClass*)g_mono_class(asmImg, "", "SteamLobbyManager");
                  if (slmCls) {
                      MonoMethod* mHost = (MonoMethod*)g_mono_method(slmCls, "HostLobby", 1);
                      if (mHost) {
                          void* pHost = g_mono_compile(mHost);
                          if (pHost) {
                              uint8_t retOp = 0xC3;
                              DWORD op;
                              if (VirtualProtect(pHost, 1, PAGE_EXECUTE_READWRITE, &op)) {
                                  *(uint8_t*)pHost = retOp;
                                  VirtualProtect(pHost, 1, op, &op);
                                  FlushInstructionCache(GetCurrentProcess(), pHost, 1);
                                  LogMono("Patched SteamLobbyManager.HostLobby to safe RET!");
                              }
                          }
                      }
                  }

                  MonoClass* scCls = (MonoClass*)g_mono_class(fpImg, "Steamworks", "SteamClient");'''

assert target in txt, 'target not found'
txt = txt.replace(target, replacement, 1)

with open(r'E:\photon\Loader\Payload.cpp', 'w', encoding='utf-8') as f:
    f.write(txt)
print("Mono HostLobby patched!")
