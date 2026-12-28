// A unit's graphics in a mod (docs/spec/game-mods.md SCR-376 to SCR-379): the image that the unit shows, whether other entries show it too,
// and an image, sprite and flingy of the unit's own. The pictures: data_art.inc.

// The image of the shadow that the script of `image` makes, or -1.
int dataShadowOf(int image) {
    if (!dataExtras().scripts.loaded()) return -1;
    std::istringstream in(dataExtras().scripts.text().script(datValue("images", "Iscript ID", image, -1)));
    for (std::string line, op; std::getline(in, line);) {
        std::istringstream words(line);
        int n = -1;
        if (words >> op >> n && op.rfind("imgul", 0) == 0 && n >= 0 && n < datEntries("images") && datValue("images", "Draw Function", n, 0) == 10) return n;
    }
    return -1;
}

// Whether other images have this shadow too: they have the script of `image`, or another script shows it.
bool dataShadowShared(int image, int shadow) {
    if (dataScriptImages(datValue("images", "Iscript ID", image, -1)) > 1) return true;
    std::istringstream in(dataExtras().scripts.text().text());
    int times = 0;
    for (std::string line, op; std::getline(in, line);) {
        std::istringstream words(line);
        int n = -1;
        if (words >> op >> n && op.rfind("img", 0) == 0 && n == shadow) ++times;
    }
    return times > 1;
}

// Whether another entry shows the unit's graphics too: then new pictures for this unit only need entries of its own.
bool dataUnitArtShared(int unit) {
    const int flingy = datValue("units", "Graphics", unit, -1), sprite = datValue("flingy", "Sprite", flingy, -1), image = imageOfFlingy(flingy);
    const auto more = [](const char* dat, const char* field, int value, int but) {
        for (int e = 0; e < datEntries(dat); ++e)
            if (e != but && datValue(dat, field, e, -1) == value) return true;
        return false;
    };
    return more("units", "Graphics", flingy, unit) || more("weapons", "Graphics", flingy, -1) || more("flingy", "Sprite", sprite, flingy) || more("sprites", "Image File", image, sprite);
}

// The unit gets copies of its image, sprite and flingy (and of its shadow, with a script that shows it), with the .grp files in `a`.
// The pictures are there already. One undo step; when something fails, all is as before.
bool dataUnitOwnArt(int unit, const UnitArt& a, std::string& error) {
    DataModel& d = dataState();
    DataExtrasModel& x = dataExtras();
    const char* const names[] = {"images", "sprites", "flingy", "units"};
    DatTable* tables[4];
    Bytes was[4];
    for (int k = 0; k < 4; ++k) {
        tables[k] = datTable(datTabOf(names[k]));
        if (!tables[k] || !datFieldNamed(names[k], k == 0 ? "Iscript ID" : k == 1 ? "Image File" : k == 2 ? "Sprite" : "Graphics")) return error = "a .dat file is missing", false;
        was[k] = tables[k]->bytes();
    }
    const stardraft::iscript::Text scripts = x.scripts.text();
    const DataEditHistory history = d.history;
    const auto overlays = x.overlays, stored = x.overlaysStored;
    std::map<std::string, Bytes> files;  // the mod's files that the change writes, as they were
    std::string saved[kExtraKinds];
    bool unsaved[kExtraKinds];
    std::copy_n(x.saved, int(kExtraKinds), saved), std::copy_n(x.unsaved, int(kExtraKinds), unsaved);
    const auto set = [&](int k, const char* field, int entry, uint32_t value) {
        const DatField* f = datFieldNamed(names[k], field);
        if (!f || value > f->maxValue()) return error = "there are too many entries", false;
        return tables[k]->set(*f, entry, value), true;
    };
    const int flingy = datValue("units", "Graphics", unit, -1), sprite = datValue("flingy", "Sprite", flingy, -1);
    std::map<int, uint32_t> numbers;
    const auto change = [&] {
        if (imageOfUnit(unit) != a.fromImage || tables[0]->schema().entries != a.image) return error = "the unit or the images changed during the import", false;
        if (!tables[0]->addEntry(a.fromImage, error) || (a.shadow >= 0 && !tables[0]->addEntry(a.fromShadow, error)) || !tables[1]->addEntry(sprite, error) || !tables[2]->addEntry(flingy, error)) return false;
        const auto last = [&](int k) { return uint32_t(tables[k]->schema().entries - 1); };
        if (!set(1, "Image File", int(last(1)), uint32_t(a.image)) || !set(2, "Sprite", int(last(2)), last(1)) || !set(3, "Graphics", unit, last(2))) return false;
        if (!dataArtGrpFiles(a.grps, numbers, error)) return false;
        files = x.overlaysStored;
        for (const auto& [image, number] : numbers)
            if (!set(0, "GRP File", image, number)) return false;
        if (a.shadow < 0) return true;
        // Its script, with the new shadow in place of the old one.
        std::wstring why;
        const int script = dataScriptAdd(datValue("images", "Iscript ID", a.fromImage, -1), why);
        if (script < 0) return error = narrow(why), false;
        std::istringstream in(x.scripts.text().script(script));
        std::string text;
        const std::regex shows("^(\\s*img[a-z]*\\s+)" + std::to_string(a.fromShadow) + "\\b");
        for (std::string line; std::getline(in, line);) text += std::regex_replace(line, shows, "$01" + std::to_string(a.shadow)) + "\n";
        if (!dataScriptSet(script, text, why)) return error = narrow(why), false;
        return set(0, "Iscript ID", a.image, uint32_t(script));
    };
    bool ok = change();
    dataRefCountsChanged();
    d.history.beginGroup();
    const bool wrote = ok;
    if (ok) ok = dataSaved() || (error = "cannot write the files", false);
    for (int k = 0; ok && k < 4; ++k)
        if (const int tab = datTabOf(names[k]); tab != d.datTab) ok = dataSaveTable(*tables[k], error);
    for (int k = 0; ok && k < 4; ++k)
        if (const int tab = datTabOf(names[k]); tab != d.datTab) d.history.recordTable(tab, k == 3 ? unit : tables[k]->schema().entries - 1, tables[k]->bytes());
    d.history.endGroup();
    if (!ok) {
        std::string err;
        if (x.scripts.text().text() != scripts.text()) x.scripts.text() = scripts, x.scripts.save(err);
        if (wrote) x.overlays = files, extrasStore(kExtraOverlays, err);
        x.overlays = overlays, x.overlaysStored = stored;
        std::copy_n(saved, int(kExtraKinds), x.saved), std::copy_n(unsaved, int(kExtraKinds), x.unsaved);
        for (int k = 0; k < 4; ++k)
            if (tables[k]->bytes() != was[k]) tables[k]->setBytes(was[k]), dataSaveTable(*tables[k], err);
        d.history = history;
        dataRefCountsChanged();
        dataArtRemove(d.mod->folder(), a);
    }
    modRequirementsRead();
    dataArtChanged(), dataPanesChanged();
    return ok;
}
