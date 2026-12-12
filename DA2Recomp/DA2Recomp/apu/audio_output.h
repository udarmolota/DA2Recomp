#pragma once

namespace da2::apu
{
    // Opens the default playback device and starts pulling the game's audio frames.
    // Call before any other SDL initialisation on other threads.
    bool InitializeAudioOutput();
}
