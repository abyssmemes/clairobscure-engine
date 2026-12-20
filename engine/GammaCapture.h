#pragma once

namespace GammaFrame12 {
// A zero-sized request returns tightly packed opaque BGRA. A requested
// size returns a complete DDS/BC1 image, including partial edge blocks.
struct Capture {
    unsigned width=0,height=0;
    void* owner;
    unsigned* (*allocate)(void*,unsigned words);
};
enum class PixelLayout { RGBA, BGRA, LinearHalf };
bool convertCapture(Capture&,const void*,unsigned pitch,unsigned w,unsigned h,PixelLayout);
bool readCapture(Capture&);
bool beginCapture();
bool endCapture(Capture&);
bool encodeStill(const unsigned* bgra,unsigned w,unsigned h,bool jpeg,void* writer,
    void (*write)(void*,const void*,unsigned));
}
