#include "clemtout_fused.h"

#include <mutex>

namespace clemtout {

static FusedConfig g_config;
static std::once_flag g_once;

FusedConfig& config() {
    return g_config;
}

} // namespace clemtout
