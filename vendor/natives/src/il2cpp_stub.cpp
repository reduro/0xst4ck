// Phase-1 stubs for symbols normally defined in PayloadIl2cpp.cpp, which is
// excluded from the fused build until the upstream source is restored.
// Mono games are fully covered by OnlineFix's MonoBridge; IL2CPP-only Unity
// titles no-op through these pointers (all nullptr, callers are guarded).

#include "PayloadIl2cpp.h"

il2cpp_domain_get_t               g_il2cpp_domain_get                = nullptr;
il2cpp_thread_attach_t            g_il2cpp_thread_attach             = nullptr;
il2cpp_domain_get_assemblies_t    g_il2cpp_domain_get_assemblies     = nullptr;
il2cpp_assembly_get_image_t       g_il2cpp_assembly_get_image        = nullptr;
il2cpp_image_get_name_t           g_il2cpp_image_get_name            = nullptr;
il2cpp_class_from_name_t          g_il2cpp_class_from_name           = nullptr;
il2cpp_class_get_methods_t        g_il2cpp_class_get_methods         = nullptr;
il2cpp_class_get_method_from_name_t g_il2cpp_class_get_method_from_name = nullptr;
il2cpp_object_new_t               g_il2cpp_object_new                = nullptr;
il2cpp_string_new_t               g_il2cpp_string_new                = nullptr;
il2cpp_runtime_invoke_t           g_il2cpp_runtime_invoke            = nullptr;
il2cpp_object_get_class_t         g_il2cpp_object_get_class          = nullptr;
il2cpp_class_get_field_from_name_t g_il2cpp_class_get_field_from_name = nullptr;
il2cpp_field_get_value_t          g_il2cpp_field_get_value           = nullptr;
il2cpp_field_set_value_t          g_il2cpp_field_set_value           = nullptr;
il2cpp_class_get_property_from_name_t g_il2cpp_class_get_property_from_name = nullptr;
il2cpp_property_get_get_method_t  g_il2cpp_property_get_get_method   = nullptr;
il2cpp_property_get_set_method_t  g_il2cpp_property_get_set_method   = nullptr;
il2cpp_resolve_icall_t            g_il2cpp_resolve_icall             = nullptr;
il2cpp_string_chars_t             g_il2cpp_string_chars              = nullptr;
il2cpp_method_get_name_t          g_il2cpp_method_get_name           = nullptr;
il2cpp_method_get_param_count_t   g_il2cpp_method_get_param_count    = nullptr;

bool ResolveIl2CppApi() {
    return false;
}

DWORD WINAPI Il2CppPatchThread(LPVOID /*arg*/) {
    return 0;
}
