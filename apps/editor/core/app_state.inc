// The Sprites palette's values: a sprites.dat sprite (its id), or a unit's sprite: kUnitSpriteValue + its unit type (THG2
// without DrawAsSprite: a hero placed as a sprite, as the game makes it a unit).
constexpr int kUnitSpriteValue = 0x10000;
inline bool isUnitSpriteValue(int v) { return v >= kUnitSpriteValue; }
inline uint16_t spriteValueId(int v) { return uint16_t(v >= kUnitSpriteValue ? v - kUnitSpriteValue : v); }
inline uint16_t spriteValueFlags(int v) { return v >= kUnitSpriteValue ? uint16_t(0) : SpriteFlag::DrawAsSprite; }

// The editor's state (what struct App held apart from its windows): portable (core.inc).
struct AppState {
    std::wstring statusText[7];
    std::vector<uint32_t> megatileColor;  // average color per megatile (0x00RRGGBB)
    const Tileset* megatileColorsFor = nullptr;
    int megatileColorsEra = -1;  // the tileset object is loaded again in place when the map's tileset changes
    std::vector<uint32_t> miniTerrain;    // one pixel per map tile
    uint64_t miniTerrainRev = 0;
    RECT miniInvalidView{};  // what renderNow last invalidated the minimap for
    uint64_t miniInvalidRev = 0, miniInvalidTerrainRev = 0;
    UINT dpi = 96;

    GameData data;
    std::unique_ptr<Editor> ed;

    Mode mode = Mode::Units;
    std::vector<int> items;  // palette entries for the current mode; -1 = "(Select)"
    int palette = -1;        // selected palette entry value
    int playerOwner = 0;
    float brushSize = 2;  // diamonds, whole numbers 1 to 999 (kBrushTypedMax; the wheel and the arrows: up to 32)
    float brushHeight = 0;  // terrain: the brush's height, 1 to 32; 0: the same as its size (GitHub #113)
    // Terrain: the brush size and height of the other terrain tools (Rectangle's while Isometric is on, and the
    // reverse). Each keeps its own (GitHub #155). Rectangle's: 2 x 1 tiles (the map's diamonds are 2 to 1).
    float otherBrushSize = 2, otherBrushHeight = 1;
    Brush::Shape brushShape = Brush::Diamond;
    Brush::Shape otherBrushShape = Brush::Square;  // the other terrain tools' (Isometric or Rectangle) shape, GitHub #236
    Brush::Shape selectShapes[2] = {Brush::Square, Brush::Square};  // the terrain Select tool's shape: Isometric's, Rectangle's
    int toolByMode[kModeCount] = {};
    int lastInGroup[9] = {0, TSpray, TLine, TBridge, TSelect, TBrush, TFog, TMeasure, NLine};  // the tool strip's groups (8 Notes' shapes; 1 Spray, Jumble, Remix brush, Paint fog, Erase fog; 2 Line, Contour, Polygon; 3 Bridge, Ramp; 4 Select, Lasso, Magic wand, Measure; 5 Brush, Erase; 6 not used; 7 the Measure area shape used last): the tool used last
    int fillMix = 5;  // Fill with several picks (Terrain): how fine their patches are, 1 (large) to 10 (each diamond or tile)
    int sprayDensity = 10;  // the active panel's: how much of the brush one spray puts down, 1 to 100%
    uint32_t heldSeed = 0;  // editSeed gives this one (0: the map's next seed): a shape's preview and its end are the same
    int lastSprayX = -100000, lastSprayY = -100000;
    double sprayWait = 0;  // a held spray: the seconds to its next spray (sprayHoldTick)
    int sprayPlaced = 0;                    // the units or doodads that the press and hold placed
    bool terrainRect = false;  // the Terrain tool strip's Rectangle: the tools work on tiles as they are (tiles_view.inc)
    int rotateBrush = 7;  // Rotate brush, each tool's (bits: 1 Tile, 2 Custom, 4 Rectangle): turned copies of tiles turn (Editor::symmetryCells)
    bool hasTerrainSel = false;
    Rect terrainSel;
    // Rectangle and Stamps: a selection of tiles that need not be one rectangle (Shift adds tiles, Ctrl takes them out):
    // which tiles of terrainSel (its box, in tiles, row by row) are in it. Empty: the tiles of terrainSel's shape.
    bool terrainSelByTiles = false;  // the mask is by the kind of each tile (Edges, Select terrain, Change selection): its outline is on the tiles
    std::vector<uint8_t> terrainSelMask;
    int terrainSelOp = 0;  // the selection's drag under way: 0 a new selection, 1 adds its tiles (Shift), 2 takes them out (Ctrl)
    bool terrainPasting = false;
    bool copyUnitsWithTerrain = true, copyDoodadsWithTerrain = true;
    bool moveLeavesNull = false;  // Options > Terrain move leaves null tiles (off: the tileset's ground, TER-30)
    bool selectNearestEdges = false;  // Options > Snap terrain selection to nearest tile edges (off: each tile that the drag touches, TER-30)
    bool locationWrap = false;  // a location's name in lines that fit in it (Options > Locations)
    bool allowIllegalUnits = false;  // Options: units anywhere; terrain edits keep them
    std::vector<int> selDoodads, selSprites;  // the selected doodads and sprites (indexes into the Editor's lists)
    // Each mode's own copy buffer (units and terrain are the Editor's): Ctrl+C, Ctrl+X and Ctrl+V act on the active mode's.
    // Doodads and sprites: the copied ones, each from the middle of the group; a paste follows the mouse.
    std::vector<Editor::ItemAt> doodadClip, spriteClip;  // (a sprite's flags with it: a unit's sprite stays one)
    uint16_t doodadClipEra = 0;  // the tileset of the copied doodads (a doodad is its tileset's: other tilesets cannot paste them)
    bool pastingItems = false;                 // Doodads or Sprites: the copy follows the mouse; a click places it
    // The copied locations: each one's edges, inverted axes (1 left/right, 2 top/bottom), name and the elevations it
    // leaves out (MRGN flags).
    struct LocationCopy {
        Rect rect{};
        int inverted = 0;
        std::string name;
        uint16_t elevation = 0;
    };
    std::vector<LocationCopy> locationClip;
    bool allowStacking = false;     // Options: units may overlap
    bool resourceDistance = true;   // Options: town halls and resources keep 3 tiles apart
    bool snapBuildings = true;      // Options > Units: buildings snap to tile edges (on every path; other units: snapUnits)
    bool animate = true;             // Options: units play their idle animations
    bool animateSprites = false;     // View > Graphics > Animate sprites: the map's sprites play their iscript (core/map_scene.inc)
    bool animateWater = true;        // View > Graphics > Animate water and lava (core/map_scene.inc)
    bool dragSnapBack = true;        // Options: dragged units go back to the last position where they fit
    bool dragObjects = true;         // Options: a drag moves units, doodads, sprites and locations (off: a click only selects)
    int immersiveLevel = 4;          // ... its strength, 1 (low) to 4 (the most: the view shakes too)
    bool funMode = false;            // Immersive mode (Program options): edits make sounds, particles and pops (core/fun_mode.inc)
    bool randomFacing = true;        // Options > Units: units with a random units.dat facing each face their own way
    float lastValidDX = 0, lastValidDY = 0;  // offset of that spot from where the drag started
    bool correction = false, doodadCheck = true, showLocations = true;  // units: Place only where it fits (the default)
    bool doodadNearest = false;  // Options > Doodads > Move to the nearest place where it fits (with doodadCheck)
    bool paintToProtected = false;  // Options > Paint to protected terrain (Editor::setPaintToProtected)
    bool keepDoodads = true;  // Options > Doodads > Keep doodads under painted terrain (Editor::setKeepDoodads)
    bool doodadsToTerrain = false;  // Options > Doodads > Auto convert to terrain: placed doodads become placed tiles (Editor::setDoodadsToTerrain)
    bool showGrid = false;
    // View > In-game view (experimental): the part of the map that the game shows at one time (640 x 480 pixels with SD graphics, 853 x 480 with HD) at the
    // view's middle; the rest of the view is black (GitHub feedback #264). Not saved.
    bool gameView = false;
    float gameViewZoom = 0;  // (its zoom: at another one it goes off, gameViewFollow)
    bool keyHints = true;  // Program options > Appearance > Show key hints: the tool's keys in the status bar (core/tool_hints.inc)
    bool smoothZoom = true;  // Program options > Map > Smooth zoom: the wheel and the zoom keys glide to the new zoom (core/map_input.inc)
    bool smoothPan = true;   // Program options > Map > Smooth pan: a jump to a place glides there (core/map_input.inc)
    // Options > Units, Sprites, Locations > Snap to the grid: they go on the lines of the grid of View > Grid.
    bool snapUnits = false, snapSprites = false, snapLocations = true;
    bool carbot = false;  // Cartooned (Carbot) graphics
    float lastPlaceX = 0, lastPlaceY = 0;  // where the last unit of a placing drag went (cursor)
    int placedInStroke = 0;
    RECT lastPlacedBox{};  // doodads and sprites in a drag: the box of the last one placed (the next goes beside it)  // 32x32 tile grid; units on tile centers, moved in whole tiles
    GraphicsQuality quality = GraphicsQuality::HD2;

    float camX = 0, camY = 0, zoom = 1;
    int mouseX = 0, mouseY = 0;  // viewport pixels
    bool mouseIn = false;
    Drag drag = Drag::None;
    float dragWX = 0, dragWY = 0;  // world point where the drag started
    int dragSX = 0, dragSY = 0;    // screen point where the drag started
    bool dragMoved = false;
    int locEdges = 0;  // 1 left, 2 top, 4 right, 8 bottom
    int locToggle = -1;  // Ctrl or Shift pressed on this location: a click takes it in or out of the selection
    bool pasting = false;  // paste mode: the clipboard follows the cursor until a click places it
    Rect locStart;
    bool dirty = true;
    uint64_t terrainRev = 0, editorRev = 0;
    std::wstring message;
    double frameMs = 0;
    std::deque<std::chrono::steady_clock::time_point> frameTimes;  // the frames of the last second (for fps)
};

// The keys held while something is placed (a click, a drag, a paste, a spray, a fill; the ghosts at the mouse show it).
// Shift: units and doodads go anywhere, and units on other units (also a town hall near resources). Ctrl: the opposite of the Snap to the grid option of
// units, sprites and locations, and of Auto convert to terrain of doodads. Both keys together do both. A drag of what is on
// the map (movesOnMap) reads them too, live, once it is under way: at its press they change the selection.
inline bool placeUnitsAnywhere(const AppState& app) { return app.allowIllegalUnits || shellShiftDown(); }
inline bool placeResourceDistance(const AppState& app) { return app.resourceDistance && !shellShiftDown(); }  // (also with Allow illegal units)
inline bool placeUnitsSnap(const AppState& app) { return app.snapUnits != shellCtrlDown(); }
inline bool placeSpritesSnap(const AppState& app) { return app.snapSprites != shellCtrlDown(); }
inline bool placeLocationsSnap(const AppState& app) { return app.snapLocations != shellCtrlDown(); }
inline bool placeDoodadsCheck(const AppState& app) { return app.doodadCheck && !shellShiftDown(); }
inline bool placeDoodadsNearest(const AppState& app) { return app.doodadNearest && !shellShiftDown(); }
inline bool placeDoodadsToTerrain(const AppState& app) { return app.doodadsToTerrain != shellCtrlDown(); }

// Units, doodads, sprites or locations of the map go along with the mouse now (a press that has not moved yet does not count).
inline bool movesOnMap(const AppState& app) {
    return app.dragMoved && (app.drag == Drag::MoveUnits || app.drag == Drag::MoveDoodad || app.drag == Drag::MoveSprite || app.drag == Drag::LocMove);
}
// A moved doodad stays a doodad, also with Auto convert to terrain on (that is for new ones); with it off, Ctrl converts it.
inline bool moveDoodadsToTerrain(const AppState& app) { return !app.doodadsToTerrain && placeDoodadsToTerrain(app); }

// The map's editor has these rules while one of these is there (one placement), then the options' again.
struct PlaceKeys {
    PlaceKeys(const AppState& app, Editor& ed) : ed_(ed), anywhere_(ed.allowIllegalUnits()), distance_(ed.resourceDistance()), toTerrain_(ed.doodadsToTerrain()) {
        ed_.setAllowIllegalUnits(placeUnitsAnywhere(app));
        ed_.setResourceDistance(placeResourceDistance(app));
        ed_.setDoodadsToTerrain(placeDoodadsToTerrain(app));
    }
    ~PlaceKeys() { ed_.setAllowIllegalUnits(anywhere_), ed_.setResourceDistance(distance_), ed_.setDoodadsToTerrain(toTerrain_); }
    PlaceKeys(const PlaceKeys&) = delete;
    PlaceKeys& operator=(const PlaceKeys&) = delete;

private:
    Editor& ed_;
    bool anywhere_, distance_, toTerrain_;
};
