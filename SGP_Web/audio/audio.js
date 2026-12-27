// Emscripten --pre-js. Keep the 48 kHz Vita effects mix and stream each
// original WAV independently, outside the WebAssembly heap.
(() => {
    let context, master, muted = false, next = 0, silentNext = 0;
    const tracks = new Map();

    function play(song) {
        const media = song.media;
        if (!media || song.paused || document.hidden || !media.paused || media.ended || media.error) return;
        media.play().catch(error => {
            if (error.name !== 'AbortError' && error.name !== 'NotAllowedError')
                console.warn('Music unavailable', error);
        });
    }

    function open(song) {
        const media = song.media = new Audio();
        media.loop = song.loop;
        const split = context.createChannelSplitter(2);
        const merge = context.createChannelMerger(2);
        const source = context.createMediaElementSource(media);
        source.connect(split);
        song.gain = song.level.map((value, i) => {
            const gain = context.createGain();
            gain.gain.value = value;
            split.connect(gain, i);
            gain.connect(merge, 0, i);
            return gain;
        });
        merge.connect(master);
        song.nodes = [source,split,...song.gain,merge];
        media.src = './music/Track'+song.track+'.wav';
        song.opened = performance.now();
        play(song);
    }

    Module['unlockAudio'] = () => {
        if (!context) {
            const Device = window.AudioContext || window.webkitAudioContext;
            if (!Device) return;
            try {
                context = new Device({latencyHint:'interactive'});
            } catch (error) {
                console.warn('Audio unavailable', error);
                return;
            }
            master = context.createGain();
            master.gain.value = muted ? 0 : 1;
            master.connect(context.destination);
            for (const song of tracks.values()) open(song);
        }
        if (context.state !== 'running') context.resume().catch(()=>{});
        for (const song of tracks.values()) play(song);
    };
    Module['muteAudio'] = value => {
        muted = !!value;
        if (master) master.gain.value = muted ? 0 : 1;
    };
    document.addEventListener('visibilitychange', () => {
        for (const song of tracks.values()) {
            if (document.hidden) song.media?.pause();
            else play(song);
        }
    });

    Module['gameAudio'] = {
        start(id, track, loop) {
            const song = {track, loop, paused:false, level:[1,1]};
            tracks.set(id, song);
            if (context) open(song);
        },
        pause(id, paused) {
            const song = tracks.get(id);
            if (!song) return;
            song.paused = paused;
            if (paused) song.media?.pause();
            else play(song);
        },
        stop(id) {
            const song = tracks.get(id);
            tracks.delete(id);
            if (!song?.media) return;
            song.media.pause();
            song.media.removeAttribute('src');
            song.media.load();
            for (const node of song.nodes) node.disconnect();
        },
        levels(id, left, right) {
            const song = tracks.get(id);
            if (!song) return;
            song.level = [left,right];
            if (song.gain)
                song.gain.forEach((g,i) => { g.gain.value = song.level[i]; });
        },
        finished(id) {
            const song = tracks.get(id);
            if (!song) return true;
            const media = song.media;
            if (!media) return !song.loop;
            if (media.error || media.ended) return true;
            // Do not block a results screen if autoplay was rejected.
            return !song.loop && !song.paused && !document.hidden &&
                media.paused && performance.now()-song.opened > 4000;
        },
        blocks(frames, rate) {
            // Keep the mixer advancing while waiting for the first keypress.
            if (!context || context.state !== 'running' || document.hidden) {
                const now = performance.now()/1000;
                const count = Math.max(0,Math.min(4,Math.ceil((now-silentNext)*rate/frames)));
                silentNext = Math.max(silentNext+count*frames/rate,now);
                return count;
            }
            const now = context.currentTime;
            if (next < now) next = now + .004;
            return Math.min(4,Math.ceil((now+.048-next)*rate/frames));
        },
        queue(heap, ptr, frames, rate) {
            if (!context || context.state !== 'running' || document.hidden) return;
            const buffer = context.createBuffer(2,frames,rate);
            const left = buffer.getChannelData(0), right = buffer.getChannelData(1);
            for (let i=0; i<frames; ++i) {
                left[i] = heap[ptr++]/32768;
                right[i] = heap[ptr++]/32768;
            }
            const source = context.createBufferSource();
            source.buffer = buffer;
            source.connect(master);
            source.start(next);
            next += buffer.duration;
        }
    };
})();
