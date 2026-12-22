#pragma once
// Processor and video card time of each part of the frame, written to the log only.
// Off unless the console variable gre_frame_log holds the period in seconds.
namespace GammaFrameLog
{
extern ECORE_API int period;
void begin();
// Ends the previous part of the frame and starts the named one. The name must be a literal.
void mark(const char* part);
void end();
void release();
}
