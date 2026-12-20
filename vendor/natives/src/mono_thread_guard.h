#pragma once

// Attaches the current thread to Mono's GC root domain, so that Boehm's
// conservative stack scan doesn't trip over our injected worker threads and
// fire "Fatal error in GC: Collecting from unknown thread" at the first
// collection cycle of a Unity-Mono game.
//
// Safe no-op when the game is IL2CPP (no mono-2.0-bdwgc.dll in the process),
// when the game is a native engine with no Mono runtime at all, or when
// Mono has not finished loading yet — the helper polls for up to ~10s.

namespace clemtout {

void attach_current_thread_to_mono_if_present();

} // namespace clemtout
