#pragma once
// The picture of the engine, then thanks to everyone whose work it uses, until the menu or a loading screen appears.
// It has its own thread: the main one is busy, and a window without answers would turn white.
namespace GammaThanks
{
void open(HINSTANCE instance, HBITMAP picture); // before anything else is loaded
void names(); // the files of the game can be read now
void frame(); // a frame of the game was shown
void close();
}
