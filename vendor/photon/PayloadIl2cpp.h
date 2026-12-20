#pragma once
#include <windows.h>
#include <cstdint>

// Forward declarations of basic IL2CPP types.
// These mirror MonoObject, MonoString, MonoClass etc.

typedef struct Il2CppDomain Il2CppDomain;
typedef struct Il2CppImage Il2CppImage;
typedef struct Il2CppClass Il2CppClass;
typedef struct Il2CppObject Il2CppObject;
typedef struct Il2CppString Il2CppString;
typedef struct Il2CppArray Il2CppArray;
typedef struct FieldInfo FieldInfo;
typedef struct PropertyInfo PropertyInfo;
typedef struct MethodInfo MethodInfo;
typedef struct Il2CppType Il2CppType;
typedef struct Il2CppThread Il2CppThread;
typedef struct Il2CppAssembly Il2CppAssembly;

// Pointer typedefs for the IL2CPP API functions we need
typedef Il2CppDomain*   (__cdecl *il2cpp_domain_get_t)();
typedef Il2CppThread*   (__cdecl *il2cpp_thread_attach_t)(Il2CppDomain* domain);
typedef void            (__cdecl *il2cpp_thread_detach_t)(Il2CppThread* thread);
typedef const Il2CppAssembly** (__cdecl *il2cpp_domain_get_assemblies_t)(const Il2CppDomain* domain, size_t* size);
typedef const Il2CppImage* (__cdecl *il2cpp_assembly_get_image_t)(const Il2CppAssembly* assembly);
typedef const char*     (__cdecl *il2cpp_image_get_name_t)(const Il2CppImage* image);

typedef Il2CppClass*    (__cdecl *il2cpp_class_from_name_t)(const Il2CppImage* image, const char* namespaze, const char* name);
typedef void*           (__cdecl *il2cpp_class_get_methods_t)(Il2CppClass* klass, void** iter);
typedef const MethodInfo* (__cdecl *il2cpp_class_get_method_from_name_t)(Il2CppClass* klass, const char* name, int argsCount);
typedef Il2CppObject*   (__cdecl *il2cpp_object_new_t)(Il2CppClass* klass);
typedef Il2CppString*   (__cdecl *il2cpp_string_new_t)(const char* str);
typedef Il2CppObject*   (__cdecl *il2cpp_runtime_invoke_t)(const MethodInfo* method, void* obj, void** params, Il2CppObject** exc);

typedef Il2CppClass*    (__cdecl *il2cpp_object_get_class_t)(Il2CppObject* obj);
typedef FieldInfo*      (__cdecl *il2cpp_class_get_field_from_name_t)(Il2CppClass* klass, const char* name);
typedef void            (__cdecl *il2cpp_field_get_value_t)(Il2CppObject* obj, FieldInfo* field, void* value);
typedef void            (__cdecl *il2cpp_field_set_value_t)(Il2CppObject* obj, FieldInfo* field, void* value);

typedef PropertyInfo*   (__cdecl *il2cpp_class_get_property_from_name_t)(Il2CppClass* klass, const char* name);
typedef const MethodInfo* (__cdecl *il2cpp_property_get_get_method_t)(PropertyInfo* prop);
typedef const MethodInfo* (__cdecl *il2cpp_property_get_set_method_t)(PropertyInfo* prop);

typedef void*           (__cdecl *il2cpp_resolve_icall_t)(const char* name);
typedef const wchar_t*  (__cdecl *il2cpp_string_chars_t)(Il2CppString* str);
typedef const char*     (__cdecl *il2cpp_method_get_name_t)(const MethodInfo* method);
typedef uint32_t        (__cdecl *il2cpp_method_get_param_count_t)(const MethodInfo* method);

// The MethodInfo struct structure in IL2CPP. 
// We only need the first field to get the native method pointer!
struct MethodInfo {
    void* methodPointer;
    void* invoker_method;
    const char* name;
    Il2CppClass* klass;
    const Il2CppType* return_type;
    const void* parameters;
    union {
        const void* rgctx_data;
        const void* methodDefinition;
    };
    union {
        const void* genericMethod;
        const void* genericContainer;
    };
    uint32_t token;
    uint16_t flags;
    uint16_t iflags;
    uint16_t slot;
    uint8_t parameters_count;
    uint8_t is_generic : 1;
    uint8_t is_inflated : 1;
    uint8_t wrapper_type : 1;
    uint8_t is_marshaled_from_native : 1;
};

// Global API pointers
extern il2cpp_domain_get_t               g_il2cpp_domain_get;
extern il2cpp_thread_attach_t            g_il2cpp_thread_attach;
extern il2cpp_domain_get_assemblies_t    g_il2cpp_domain_get_assemblies;
extern il2cpp_assembly_get_image_t       g_il2cpp_assembly_get_image;
extern il2cpp_image_get_name_t           g_il2cpp_image_get_name;
extern il2cpp_class_from_name_t          g_il2cpp_class_from_name;
extern il2cpp_class_get_methods_t        g_il2cpp_class_get_methods;
extern il2cpp_class_get_method_from_name_t g_il2cpp_class_get_method_from_name;
extern il2cpp_object_new_t               g_il2cpp_object_new;
extern il2cpp_string_new_t               g_il2cpp_string_new;
extern il2cpp_runtime_invoke_t           g_il2cpp_runtime_invoke;
extern il2cpp_object_get_class_t         g_il2cpp_object_get_class;
extern il2cpp_class_get_field_from_name_t g_il2cpp_class_get_field_from_name;
extern il2cpp_field_get_value_t          g_il2cpp_field_get_value;
extern il2cpp_field_set_value_t          g_il2cpp_field_set_value;
extern il2cpp_class_get_property_from_name_t g_il2cpp_class_get_property_from_name;
extern il2cpp_property_get_get_method_t  g_il2cpp_property_get_get_method;
extern il2cpp_property_get_set_method_t  g_il2cpp_property_get_set_method;
extern il2cpp_resolve_icall_t            g_il2cpp_resolve_icall;
extern il2cpp_string_chars_t             g_il2cpp_string_chars;
extern il2cpp_method_get_name_t          g_il2cpp_method_get_name;
extern il2cpp_method_get_param_count_t   g_il2cpp_method_get_param_count;

bool ResolveIl2CppApi();
DWORD WINAPI Il2CppPatchThread(LPVOID);

// Exposed from Payload.cpp
extern char g_PhotonAppIdGuid[128];
extern char g_ForcedRegion[64];
extern uint64_t g_LiveSteamId;
extern const uint64_t kTemplateSteamId;
extern const uint32_t kTemplateAppId;
extern uint32_t real_game_appid;

void TryResolveSteamIdLazy();
void ReplaceBytes(uint8_t* data, size_t datalen, const uint8_t* from, const uint8_t* to, size_t slen);
