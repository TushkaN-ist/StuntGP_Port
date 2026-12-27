// Keep the entire Vita save area, including language selection, control
// sensitivity, game settings, records, ghost data, and virtual cards.
(Module['preRun'] ||= []).push(() => {
    const path='/ux0:/data/StuntGP';
    FS.mkdirTree(path);
    const dep='vita-profile';
    addRunDependency(dep);
    function done(error) {
        if (error) Module['storageUnavailable']();
        if (!FS.analyzePath(path+'/language.cfg').exists)
            FS.writeFile(path+'/language.cfg', '1\n');
        removeRunDependency(dep);
    }
    try {
        FS.mount(IDBFS, {autoPersist: true}, path);
        FS.syncfs(true,done);
    } catch (error) { done(error); }
});
