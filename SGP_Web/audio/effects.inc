using StereoBlock = std::array<std::int16_t, frames * 2>;
struct WebMixer
{
    virtual void render(StereoBlock &) = 0;
};
std::vector<WebMixer *> mixers;

EM_JS(int, web_sound_blocks, (unsigned block, unsigned hz), {
    return Module['gameAudio'].blocks(block,hz);
});
EM_JS(void, web_sound_queue, (const short *data, unsigned block, unsigned hz), {
    Module['gameAudio'].queue(HEAP16, data >>> 1, block, hz);
});
} // anonymous namespace

extern "C" void sgp_web_audio_tick()
{
    if (mixers.empty()) return;
    StereoBlock output, other;
    for (int n=web_sound_blocks(frames,rate); n>0; --n)
    {
        mixers[0]->render(output);
        // Keep independent device owners valid during scene transitions.
        for (std::size_t i=1; i<mixers.size(); ++i)
        {
            mixers[i]->render(other);
            for (std::size_t j=0; j<output.size(); ++j)
                output[j]=std::clamp(int(output[j])+other[j],-32768,32767);
        }
        web_sound_queue(output.data(),frames,rate);
        ++vita::effects_output.blocks;
    }
}

namespace
{
