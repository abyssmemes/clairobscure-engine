#pragma once
// Called at places that a long loading passes often. The engine draws the loading picture from here, on its own thread only.
extern XRCORE_API void (*gamma_pulse)();
inline void GammaPulse() { if (gamma_pulse) gamma_pulse(); }
