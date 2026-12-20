import os

path = r'E:\photon\Loader\LuxonCore\src\peer.cpp'
new_code = '''// Copyright (c) 2026, the Luxon Server contributors
// SPDX-License-Identifier: BSD-3-Clause

#include "peer.hpp"
#include "global.hpp"
#include "game.hpp"
#include "peer_persistence.hpp"

#include <luxon/visualizer.hpp>
#include <tracy/Tracy.hpp>

namespace server {
void Peer::send(const ser::ByteArray& payload, const enet::EnetSendOptions& opt) {
    ZoneScoped;

#ifndef NDEBUG
    log->trace("Sending message using mode {} on channel {}:", static_cast<int>(opt.mode), opt.channel);
    visualizer::print_ser_message(payload, 2, *protocol);
#endif

    if (!enet_peer->send_payload(payload, opt)) {
        log->warn("send_payload FAILED (state={}, channel={}, size={})",
                  static_cast<int>(enet_peer->state()), opt.channel, payload.size());
    }
}

void Peer::disconnect() { enet_peer->disconnect(); }
} // namespace server
'''

with open(path, 'w', encoding='utf-8') as f:
    f.write(new_code)
print('peer.cpp cleaned successfully')
