#pragma once

namespace sgpmusic {
// The race owner calls these on the main thread. Stop joins both workers.
bool start(unsigned track);
// Race owner only. The optional end tracks are switched on a worker, since
// retiring the two queued SRC buffers may take almost 100 ms on a PSP.
void finish(unsigned place,bool challenge);
bool finish_playing();
void results();
void fade(unsigned remaining);
void pause(bool paused);
void stop();
// Read the completed stream statistics after stop(), including failed starts.
void report(char *out, unsigned size);
}
