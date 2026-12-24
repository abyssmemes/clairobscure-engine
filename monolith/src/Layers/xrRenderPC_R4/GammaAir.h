#pragma once
class FTreeVisual;

// Small things in the air around the player: dust, pollen, falling leaves, midges and fireflies.
// They live on the video card, move with the wind of the grass and are lit by the sun through its own shadows.
namespace GammaAir
{
extern ECORE_API float amount; // 0 turns everything off
extern ECORE_API float halo; // soft light around the lamps
extern ECORE_API float wish[6]; // how much of each kind the player wants: dust, pollen, leaves, midges, fireflies, moths

void tree(FTreeVisual& tree); // while a level is loaded: leaves fall from the crowns
void clear();
void step(); // once a frame, before the sun
void shade(const Fmatrix& sun, bool nearest); // the shadow map of the sun has just been drawn
void draw(); // over the finished scene, before bloom
// What is above every place of 2 m around: see coverA and coverB in the shader. False while there is nothing.
// Constants, places and wind of this frame for others who draw in the air. Null while there is nothing.
ID3D11Buffer* share(ID3D11ShaderResourceView* (&views)[2], ID3D11ShaderResourceView*& wind, Fvector& from);
bool cover(ID3D11ShaderResourceView* (&views)[2], Fvector& corner);
void close();
}
