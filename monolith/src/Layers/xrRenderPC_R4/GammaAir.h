#pragma once
class FTreeVisual;

// Small things in the air around the player: dust, pollen, falling leaves, midges and fireflies.
// They live on the video card, move with the wind of the grass and are lit by the sun through its own shadows.
namespace GammaAir
{
extern ECORE_API float amount; // 0 turns everything off

void tree(FTreeVisual& tree); // while a level is loaded: leaves fall from the crowns
void clear();
void step(); // once a frame, before the sun
void shade(const Fmatrix& sun, bool nearest); // the shadow map of the sun has just been drawn
void draw(); // over the finished scene, before bloom
void close();
}
