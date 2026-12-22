#pragma once

class CEnvironment;

// Keeps the haze between the ground and the sky in brightness. The sky is drawn as it is, while the haze is multiplied
// by the exposure of the frame, so without this it is whiter than a dark sky and blacker than a bright one.
namespace GammaHaze
{
void exposure(ID3DBaseTexture* pixel); // one pixel with the exposure just computed
float exposure();
void adjust(CEnvironment& env);
void close();
}
