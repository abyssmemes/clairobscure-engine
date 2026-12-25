#pragma once
// A finished game out of everything that is mounted now: "GRE_PACK=<folder>" in the environment.
// GRE_PACK_LEVELS - levels to take, separated by commas (all of them when it is empty)
// GRE_PACK_OWN - gamedata of the project: a reference from there to a file that does not exist is an error of the author
// GRE_PACK_LEAN - a game of its own: pictures of windows go only when a window names them
// GRE_PACK_WHY - writes why.txt: every file and the one that named it
// GRE_PACK_CHECK - only look for such references, write no game
namespace GammaPack { bool run(); }
