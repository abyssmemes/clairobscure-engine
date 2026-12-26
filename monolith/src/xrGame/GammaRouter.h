#pragma once
// Asks the router at home (UPnP) to let friends in from outside: one UDP port, for an hour at a time, taken back on leaving.
// Works in a thread of its own and knows nothing about the game.
#include <cstdint>
#include <string>

namespace GammaRouter
{
enum class State { Idle, Asking, Open, NoRouter, Refused, Behind }; // Behind: the provider gives no address of our own
struct Answer { State state = State::Idle; std::string ip; uint16_t port = 0; };
void open(uint16_t port, const char* description = ""); // description: address of a router that is already known, for checks
void close(); // waits a little for the router to forget the port
Answer answer();
}
