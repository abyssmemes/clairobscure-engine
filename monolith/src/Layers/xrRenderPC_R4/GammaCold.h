#pragma once
class CEnvironment;

// Cold weather: drizzle, wet snow, hoarfrost and breath that can be seen. All of it follows one number, the temperature.
namespace GammaColdR4
{
extern ECORE_API float force; // degrees to show always, below -90 = by the table
void adjust(CEnvironment& env); // once a frame, after the weather of the pack has been mixed
bool falling(); // needs to know where roofs are
void frost(); // over the finished G-buffer
void draw(); // after the small things of the air
void close();
}
