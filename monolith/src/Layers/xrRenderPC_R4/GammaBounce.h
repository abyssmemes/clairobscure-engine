#pragma once

// Light that has left the sun and touched something. GAMMA has the light bounced from what the screen shows (SSFX IL)
// and leaves that glow under direct sun; both stay. Added here is what they cannot know:
//  - points of light around the player, found by rays through the collision of the world, so that a sunny patch
//    behind the back or outside the window lights the room;
//  - leaves in the shade of other leaves, by how much of the crown the sun has to pass.
namespace GammaBounce
{
extern ECORE_API float amount; // strength of the bounced light, 0 turns it off
extern ECORE_API float leaves; // strength of the light through leaves, 0 turns it off

void shade(const Fmatrix& sun, u32 cascade); // the shadow map of the sun has just been drawn
void draw(); // over the collected light, right before the frame is put together
void stop(); // the level goes away: no more rays
void close();
}
