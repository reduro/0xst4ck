#pragma once

#include "clemtout_fused.h"

namespace clemtout::photon {

bool start_backend(PhotonBackend backend);
void stop_backend();

bool is_running();
PhotonBackend active_backend();

bool start_relay();
bool start_rendezvous_embedded();

} // namespace clemtout::photon
