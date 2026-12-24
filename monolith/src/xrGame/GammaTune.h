#pragma once
// One piece of the player's own music at a time, see GammaTune.cpp.
namespace gamma_tune
{
long open(const char* path); // less than zero when it can not be played
void volume(float v);
void pause(bool on);
bool ended();
void stop();
}
