// Smtc.hpp — see Smtc.cpp.
#pragma once

enum class SmtcState {
    Unavailable,  // Windows < 10 1809, MinGW build, or the session manager is still being requested
    Idle,         // no app reports Playing
    Playing,      // some app reports Playing to the system media controls
};

// Call from the audio-polling thread only. Never blocks.
SmtcState smtcState();

// Releases the SMTC objects. Call on the audio-polling thread before it calls CoUninitialize().
void smtcShutdown();
