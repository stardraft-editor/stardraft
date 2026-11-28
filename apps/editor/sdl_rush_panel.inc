// Rush Distance's movable tool window. It uses the same live engine, routes and map markers as the toolbar.
int gRushPicking = 0;
RushPoints gRushPickDraft;

class SimRushPanelView final : public draw::View {
public:
    kit::Dropdown races;
    kit::Button unit, mode[2], pick, endpoint[2], play, pause, slower, faster, copy, hide, more;
    kit::ListView results;
    std::vector<sim::RushRoute> routes;
    SimRushPanelView() {
        std::vector<kit::DropdownItem> items;
        for (const auto* name : kSimRaceNames) items.push_back({name});
        races.setItems(std::move(items)), races.wheelSteps = false;
        races.onChange = [](int n) {
            prefs::setNumber(L"SimRaces",std::clamp(n,0,3));
            shellPost([] { simRushAgain(); });
        };
        unit.onClick = [] { shellPost([] { simRushPickUnit(); }); };
        mode[0].setText(L"Start locations"), mode[1].setText(L"Two points");
        mode[0].onClick = [] { shellPost([] { simKeepPlay(simulateRushCommand); }); };
        mode[1].onClick = [] { shellPost([] { simulateRushPointsCommand(); }); };
        mode[0].setJoined(false,true), mode[1].setJoined(true,false);
        pick.setText(L"Set endpoints"), pick.setTip(tr(L"Click a start and an end on the map. Esc cancels. Drag the map markers to adjust them."));
        pick.onClick = [] {
            gRushPickDraft = gRushPoints.on ? gRushPoints : simRushDefaultPoints();
            gRushPicking = 1;
            if (gRoot) gRoot->map.focus();
            simRedraw();
        };
        for (int k = 0; k < 2; ++k) endpoint[k].onClick = [k] {
            if (!gRoot || !gRushPoints.on) return;
            const auto p = k == 0 ? gRushPoints.from : gRushPoints.to;
            gState.camX = float(p.first) - gRoot->map.width() / (2 * gState.zoom);
            gState.camY = float(p.second) - gRoot->map.height() / (2 * gState.zoom);
            simRedraw();
        };
        play.setText(L"Measure"), play.setTone(kit::Tone::Primary);
        play.onClick = [] {
            simSkipJoin(); simSeek(0);
            if (!gSim.playing) simPlayPause();
        };
        pause.onClick = [] { simPlayPause(); };
        slower.setText(L"\u2212"), faster.setText(L"+");
        slower.onClick = [] { simStepSpeed(-1); simRedraw(); };
        faster.onClick = [] { simStepSpeed(1); simRedraw(); };
        copy.setText(L"Copy report"), copy.onClick = [] {
            simMakeReport(); if (gHost) gHost->setClipboardText(narrow(gSim.report));
        };
        hide.setText(L"Hide"), hide.onClick = [] { gSimPanel.open = false; simRedraw(); };
        more.setText(L"\u22ef"), more.setTip(tr(L"Fog of war, unit selection and simulation information"));
        more.onClick = [this] { shellPost([this] { simRushSettingsMenu(this); }); };
        results.setColumns({{L"Route",150},{L"Seconds",80,kit::ColAlign::Right},
                            {L"Pixels",80,kit::ColAlign::Right},{L"Result",0}});
        results.setEmptyHint(L"Select endpoints, then measure a route.");
        results.cell = [this](int row,size_t col) {
            if (row < 0 || row >= int(routes.size())) return std::wstring();
            const auto& r = routes[size_t(row)];
            if (col == 0) return r.from < 0 ? std::wstring(L"A \x2192 B") : simPlayer(r.from)+L" \x2192 "+simPlayer(r.to);
            if (col == 1) return simNum(r.frames * .042,2);
            if (col == 2) return simNum(r.distance,0);
            return std::wstring(r.reached ? tr(L"Reached") : r.finished ? tr(L"Not reached") : tr(L"Measuring\x2026"));
        };
        for (draw::View* v : std::initializer_list<draw::View*>{&races,&unit,&mode[0],&mode[1],&pick,&endpoint[0],&endpoint[1],
                              &play,&pause,&slower,&faster,&copy,&hide,&more,static_cast<draw::View*>(&results)}) add(*v,{});
    }
    void sync() {
        int race = 0; prefs::number(L"SimRaces",race,0,3);
        if (!races.listOpen()) races.setValue(race);
        unit.setText(simRushUnit() >= 0 ? simUnitName(simRushUnit()) : tr(L"Worker of the race"));
        for (int k = 0; k < 2; ++k) mode[k].setTone(int(gRushPoints.on) == k ? kit::Tone::Primary : kit::Tone::Normal);
        for (int k = 0; k < 2; ++k) {
            endpoint[k].setText(k == 0 ? L"A: Start" : L"B: End");
            endpoint[k].setEnabled(gRushPoints.on);
        }
        pause.setText(gSim.playing ? L"Pause" : L"Resume");
        play.setText(simEngine().frame() > 0 ? L"Measure again" : L"Measure");
        play.setEnabled(!gSim.playing || gSim.done), pause.setEnabled(!gSim.done && !simSkipRunning());
        races.setEnabled(!simSkipRunning()), unit.setEnabled(!simSkipRunning());
        copy.setEnabled(!simSkipRunning());
        // The skip thread owns the engine until it joins; use its UI snapshot while it runs.
        routes = simSkipRunning() ? gSimRoutes : simEngine().rushResult();
        results.setCount(int(routes.size()));
        layout();
    }
    void layout() {
        const int p=scale(16), right=width()-p, h=scale(28), gap=scale(8);
        int y=p;
        races.setFrame({p,y,p+scale(150),y+h});
        unit.setFrame({p+scale(158),y,right-scale(146),y+h});
        slower.setFrame({right-scale(138),y,right-scale(110),y+h});
        speed_={right-scale(110),y,right-scale(66),y+h};
        faster.setFrame({right-scale(66),y,right-scale(38),y+h});
        more.setFrame({right-scale(30),y,right,y+h});
        y+=h+gap;
        const int half=(right-p)/2;
        mode[0].setFrame({p,y,p+half,y+h}),mode[1].setFrame({p+half,y,right,y+h});
        y+=h+gap;
        const int third=(right-p-2*gap)/3;
        pick.setFrame({p,y,p+third,y+h});
        for (int k=0;k<2;++k) endpoint[k].setFrame({p+(third+gap)*(k+1),y,p+(third+gap)*(k+1)+third,y+h});
        y+=h+gap;
        note_={p,y,right,y+scale(30)};y+=scale(36);
        const int foot=std::max(y+scale(72),height()-p-h);
        results.setFrame({p,y,right,foot-gap});
        const int bw=(right-p-3*gap)/4;
        kit::Button* buttons[]={&play,&pause,&copy,&hide};
        for(int k=0;k<4;++k) buttons[k]->setFrame({p+k*(bw+gap),foot,p+k*(bw+gap)+bw,foot+h});
    }
    void resized() override { layout(); }
    void paint(draw::Canvas& c) override {
        c.fill({0,0,width(),height()},kPanel);
        c.text(speed_,simSpeedText(gSim.speed),kText,draw::kCenter|draw::kMiddle);
        const std::wstring text = gRushPicking == 1 ? tr(L"Click the starting point on the map. Esc cancels.") :
            gRushPicking == 2 ? tr(L"Click the destination on the map. Esc cancels.") :
            gRushPoints.on ? tr(L"Drag A or B to adjust the route. Times use Fastest speed.") :
            tr(L"Each start location to every other start. Times use Fastest speed.");
        c.text(note_,text,kDim,draw::kMiddle|draw::kEllipsis);
    }
    bool key(const draw::KeyEvent& e) override {
        if(e.down && e.key==draw::Key::Escape) {
            if(gRushPicking) gRushPicking=0;
            else gSimPanel.open=false;
            simRedraw();return true;
        }
        if(e.down && e.key==draw::Key::Space && !e.mods) {simPlayPause();return true;}
        return false;
    }
    bool mouse(const draw::MouseEvent& e) override {return e.kind!=draw::MouseKind::Leave;}
private:
    draw::Rect speed_,note_;
} gSimRushPanel;

void simInvalidateRushControls() { gSimRushPanel.invalidate(); }
void simHideRushControls() {
    if (gSimRushPanel.races.listOpen()) gSimRushPanel.races.closeList();
    if (gSimRushWindowOpen && gHost) gHost->closeWindow(gSimRushPanel);
    gSimRushWindowOpen=false; gRushPicking=0;
}
void simRushControlsFrame() {
    if (!gRoot || !gHost || !gSim.shown || !gSim.rush || !gSimPanel.open) return simHideRushControls();
    if (!gSimRushWindowOpen) {
        gSimRushWindowOpen=true;
        const auto m=gRoot->map.frame();
        const int x=std::max(scale(16),m.left+scale(24)),y=m.top+scale(50);
        gSimRushWindowAt={x,y};
        gHost->openWindow(*gRoot,gSimRushPanel,{draw::WindowKind::Tool,{x,y,x+scale(580),y+scale(340)},tr(L"Rush distance")},
            [] {gSimRushWindowOpen=false;gRushPicking=0;gSimPanel.open=false;simRedraw();});
    }
    gSimRushPanel.sync();
}
bool simRushPickMouse(const draw::MouseEvent& e) {
    if (!gRushPicking || !gSim.rush) return false;
    if ((e.kind==draw::MouseKind::Down || e.kind==draw::MouseKind::DoubleClick) && e.button==0 && gState.ed) {
        float wx=0,wy=0;toWorld(e.pt.x,e.pt.y,wx,wy);
        const std::pair<int,int> point{std::clamp(int(wx),0,gState.ed->width()*32-1),std::clamp(int(wy),0,gState.ed->height()*32-1)};
        if(gRushPicking==1) gRushPickDraft.from=point,gRushPicking=2;
        else {
            gRushPickDraft.to=point;gRushPickDraft.on=true;gRushPicking=0;
            const RushPoints p=gRushPickDraft;
            shellPost([p] {simKeepPlay([p] {simRushStart(p);});});
        }
        simRedraw();
    }
    return true;
}
