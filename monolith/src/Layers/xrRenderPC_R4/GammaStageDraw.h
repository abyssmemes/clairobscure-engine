#pragma once
struct GammaStage;

// Draws the stage of xrEngine/GammaStage.h with the materials of the game, its own light, shadow and lit haze.
namespace GammaStageDraw
{
void draw(GammaStage& stage, ID3D11RenderTargetView* to); // the whole screen
void keep(ID3DBaseTexture* picture); // the last picture of the game, for the menu over it
void still(ID3D11RenderTargetView* to);
void rest(GammaStage& stage); // nobody looks: gives the memory back
void close();
}
