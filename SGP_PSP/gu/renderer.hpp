#pragma once
namespace sgpgu {
struct Frame {
    unsigned submit_us, sync_us;
    unsigned draws, track_triangles, car_triangles, car_mask, list_bytes, visible_parts;
};
void init(char *info,unsigned size);
void draw(Frame &frame);
void shutdown();
// Only the live loop may do CPU work in this interval. Close it before
// presenting or reusing any GE-owned buffers, including on early exit.
void submit(Frame &frame);
void wait_for_ge(Frame &frame);
void flip(bool deferred);
bool showing_draw_buffer();
void render_stats(char *text,unsigned size);
}
