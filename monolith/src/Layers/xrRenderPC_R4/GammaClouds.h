#pragma once

// Clouds with volume, lit by the sun, with their shadows on the ground and in the mist. GAMMA has them only painted on
// its skies, its own moving layer is transparent in every weather. The way of keeping the whole sky in one picture and
// the shadows in another comes from our earlier engine/GammaClouds.hlsl. Rules: configs\gamma_ray\clouds.ltx
namespace GammaClouds
{
extern ECORE_API float amount; // 0 turns them off

struct Shade
{
	ID3D11ShaderResourceView* view = nullptr; // share of the sun that comes through
	Fvector4 place = {0, 0, 0, 0}; // drift, one over the period, height of the base
	float strength = 0;
};
const Shade& shade();

ID3D11ShaderResourceView* dome(); // the whole sky, null = no clouds this frame
const Fvector4* numbers(); // eye, sun, colours, layer and drift as in GammaCloudsShader.h, null = no clouds
void step(); // once a frame before the sun
void darken(); // the light of the sun is in the accumulator, that of the lamps is not
void draw(); // over the sky, before the world
void close();
}
