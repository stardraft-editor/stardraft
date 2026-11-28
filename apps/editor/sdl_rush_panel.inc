// Rush Distance's movable tool window. It uses the same live engine, routes and map markers as the toolbar.
int gRushPicking = 0;
RushPoints gRushPickDraft;

class SimRushPanelView final : public draw::View {
public:
    kit::Dropdown races;
    kit::Button unit, pick, swap, endpoint[2], play, pause, slower, faster, copy, hide;
    kit::CheckBox vision;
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
        vision.setLabel(L"Player vision"), vision.setPlainLabel(true);
        vision.setTip(tr(L"Show only the terrain visible to the travelling unit"));
        vision.onChange = [](bool on) {
            gSim.fog = on ? int(sim::kAllPlayers) : -1;
            gSim.fogPlayers = 0;
            simRedraw();
        };
        swap.setText(L"Swap A / B");
        swap.onClick = [] {
            RushPoints p = gRushPoints;
            std::swap(p.from,p.to);
            shellPost([p] { simKeepPlay([p] { simRushStart(p); }); });
        };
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
        for (draw::View* v : std::initializer_list<draw::View*>{&races,&unit,&pick,&swap,&vision,&endpoint[0],&endpoint[1],
                              &play,&pause,&slower,&faster,&copy,&hide}) add(*v,{});
    }
    void sync() {
        int race = 0; prefs::number(L"SimRaces",race,0,3);
        if (!races.listOpen()) races.setValue(race);
        unit.setText(simRushUnit() >= 0 ? simUnitName(simRushUnit()) : tr(L"Worker of the race"));
        vision.setOn(gSim.fog != -1);
        for (int k = 0; k < 2; ++k) {
            const auto p = k == 0 ? gRushPoints.from : gRushPoints.to;
            const int col = std::clamp(p.first*3/std::max(1,gState.ed->width()*32),0,2);
            const int row = std::clamp(p.second*3/std::max(1,gState.ed->height()*32),0,2);
            const wchar_t* names[]={L"Top left",L"Top",L"Top right",L"Left",L"Center",L"Right",L"Bottom left",L"Bottom",L"Bottom right"};
            endpoint[k].setText(std::wstring(k==0?L"A  \x00b7  ":L"B  \x00b7  ")+tr(names[row*3+col]));
            endpoint[k].setTip(tr(L"Center the map on this endpoint")+std::wstring(L" (")+std::to_wstring(p.first/32)+L", "+std::to_wstring(p.second/32)+L")");
            endpoint[k].setEnabled(gRushPoints.on);
        }
        pause.setText(gSim.playing ? L"Pause" : L"Resume");
        play.setText(simEngine().frame() > 0 ? L"Measure again" : L"Measure");
        play.setEnabled(!gSim.playing || gSim.done), pause.setEnabled(!gSim.done && !simSkipRunning() && simEngine().frame()>0);
        races.setEnabled(!simSkipRunning()), unit.setEnabled(!simSkipRunning());
        copy.setEnabled(!simSkipRunning());
        // The skip thread owns the engine until it joins; use its UI snapshot while it runs.
        routes = simSkipRunning() ? gSimRoutes : simEngine().rushResult();
        swap.setEnabled(!simSkipRunning() && !gRushPicking);
        layout();
    }
    void layout() {
        const int p=scale(16), right=width()-p, h=scale(28), gap=scale(8);
        const int half=(right-p-gap)/2;
        for(int k=0;k<2;++k) endpoint[k].setFrame({p+k*(half+gap),scale(30),p+k*(half+gap)+half,scale(62)});
        pick.setFrame({p,scale(72),p+scale(130),scale(100)});
        swap.setFrame({p+scale(138),scale(72),p+scale(246),scale(100)});
        vision.setFrame({right-scale(150),scale(72),right,scale(100)});
        note_={p,scale(106),right,scale(132)};
        const int y=scale(156);
        races.setFrame({p,y,p+scale(130),y+h});
        unit.setFrame({p+scale(138),y,right-scale(128),y+h});
        slower.setFrame({right-scale(120),y,right-scale(92),y+h});
        speed_={right-scale(92),y,right-scale(28),y+h};
        faster.setFrame({right-scale(28),y,right,y+h});
        summary_={p,scale(198),right,scale(268)};
        const int foot=std::max(scale(284),height()-p-h), bw=(right-p-3*gap)/4;
        kit::Button* buttons[]={&play,&pause,&copy,&hide};
        for(int k=0;k<4;++k) buttons[k]->setFrame({p+k*(bw+gap),foot,p+k*(bw+gap)+bw,foot+h});
    }
    void resized() override { layout(); }
    void paint(draw::Canvas& c) override {
        c.fill({0,0,width(),height()},kPanel);
        const int p=scale(16),right=width()-p,half=(right-p-scale(8))/2;
        for(int k=0;k<2;++k) {
            const int x=p+k*(half+scale(8));
            c.text({x,scale(6),x+half,scale(28)},k==0?L"A · From":L"B · To",k==0?draw::rgb(52,199,89):draw::rgb(255,99,85),draw::kMiddle);
            const auto f=endpoint[k].frame();
            c.fill({f.left,f.top+scale(6),f.left+scale(3),f.bottom-scale(6)},k==0?draw::rgb(52,199,89):draw::rgb(255,99,85));
        }
        c.text({p,scale(132),p+scale(130),scale(154)},L"Race",kDim,draw::kMiddle);
        c.text({p+scale(138),scale(132),right-scale(128),scale(154)},L"Unit",kDim,draw::kMiddle);
        c.text({right-scale(120),scale(132),right,scale(154)},L"Playback",kDim,draw::kMiddle);
        c.text(speed_,simSpeedText(gSim.speed),kText,draw::kCenter|draw::kMiddle);
        const std::wstring text = gRushPicking == 1 ? tr(L"Click the starting point on the map. Esc cancels.") :
            gRushPicking == 2 ? tr(L"Click the destination on the map. Esc cancels.") :
            tr(L"Drag A or B to adjust the route. Times use Fastest speed.");
        c.text(note_,text,kDim,draw::kMiddle|draw::kEllipsis);
        c.roundBox(summary_,kCtl,kBorder,float(scale(6)));
        const int col=(summary_.width()-scale(24))/3;
        const sim::RushRoute* route=routes.empty()?nullptr:&routes.front();
        wchar_t seconds[48];std::swprintf(seconds,48,L"%.2f s",route?route->frames*.042:0);
        const std::wstring values[]={seconds,route?simNum(route->distance)+L" px":L"\x2014",
            route&&route->reached?tr(L"Reached"):route&&route->finished?tr(L"No route"):gSim.playing?tr(L"Measuring\x2026"):route&&route->frames>0?tr(L"Paused"):tr(L"Ready")};
        const wchar_t* labels[]={L"Travel time",L"Distance",L"Status"};
        for(int k=0;k<3;++k) {
            const int x=summary_.left+scale(12)+k*col;
            c.text({x,summary_.top+scale(5),x+col,summary_.top+scale(27)},labels[k],kDim,draw::kMiddle);
            const auto old=c.setFont(c.font(kitpaint::titleFontDesc()));
            c.text({x,summary_.top+scale(28),x+col-scale(4),summary_.bottom-scale(8)},values[k],k==0?kAccent:kText,draw::kMiddle|draw::kEllipsis);
            c.setFont(old);
        }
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
    draw::Rect speed_,note_,summary_;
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
        gHost->openWindow(*gRoot,gSimRushPanel,{draw::WindowKind::Tool,{x,y,x+scale(540),y+scale(328)},tr(L"Rush distance")},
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
