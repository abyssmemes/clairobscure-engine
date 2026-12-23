#pragma once
// Writes what is on the screen to an mp4 file, every frame of it, with the sound of the game.
namespace GammaFilmR4
{
void start(LPCSTR file, int rate, int megabits); // file is a full path without spaces
void stop();
void shot(LPCSTR file); // the next picture goes to this .jpg or .png
void frame(); // before the picture is shown
}
