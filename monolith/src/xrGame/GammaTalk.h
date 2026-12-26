#pragma once
// Voices of friends, see GammaCoop.h: the microphone goes to those who are near, their words sound from their bodies.
#include <functional>
#include <vector>
namespace GammaTalk
{
extern int enabled, open_microphone; // 0/1; 0: only while the button is held
extern float volume, reach, threshold;
extern char device[128];
void hold(bool on); // the button
void mute(u16 body, bool on);
void frame(const std::function<void(const std::vector<u8>&)>& send); // sends ready pieces of my voice
void heard(u16 body, const u8* data, size_t size);
void gone(u16 body);
void close();
float loud(u16 body); // 0 when silent; 0xffff: me
}
