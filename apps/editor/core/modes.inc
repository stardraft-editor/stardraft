// The drags on the map, the tools of each mode and the layers: portable (core.inc), moved from main.cpp as they were.

const wchar_t* kModeNames[] = {L"Terrain", L"Units", L"Doodads", L"Locations", L"Sprites", L"Map layers", L"Notes", L"Elements"};

enum class Drag { None, Pan, AutoPan, PlaceStroke, MoveUnits, BoxSelect, PendingPlace, Paint, Spray, TerrainSelect, LocCreate, LocMove, LocResize,
                  MoveDoodad, MoveSprite, Tiles, PasteStroke, PasteUnitsStroke, Shape, Jumble, Erase, SymmetryCenter, LayerTool, TerrainMove, TerrainLasso, Fog, ResizeMap, Remix, Notes, Elements };  // Erase: Units, Doodads, Sprites, Locations  // Shape: a Line or Contour press (core/terrain_shapes.inc)

// Tools per mode (index into these lists).
const wchar_t* kTerrainTools[] = {L"Brush", L"Spray", L"Fill", L"Replace (click terrain)", L"Select", L"Line", L"Contour", L"Polygon", L"Jumble", L"Erase", L"Rectangle", L"Filled rectangle", L"Ellipse", L"Filled ellipse", L"Diamond", L"Filled diamond", L"Bridge", L"Ramp", L"Magic wand", L"Move", L"Lasso", L"Paint fog", L"Erase fog", L"Remix brush", L"Measure brush", L"Measure rectangle", L"Measure polygon", L"Measure line", L"Edges"};
const wchar_t* kLayersTools[] = {L"Move layer"};
const wchar_t* kNotesTools[] = {L"Select", L"Brush", L"Erase", L"Line", L"Contour", L"Polygon", L"Rectangle", L"Filled rectangle", L"Ellipse", L"Filled ellipse", L"Diamond", L"Filled diamond", L"Text"};
const wchar_t* kElementsTools[] = {L"Select", L"Text", L"Button", L"Icon", L"Box", L"Picture", L"Menu"};
const wchar_t* kUnitTools[] = {L"Place / select", L"Spray", L"Replace (click unit)", L"Fill", L"Erase"};
const wchar_t* kDoodadTools[] = {L"Place", L"Spray", L"Fill", L"Erase"};
enum TerrainTool { TBrush, TSpray, TFill, TReplace, TSelect, TLine, TContour, TPolygon, TJumble, TErase, TRect, TRectFill, TEllipse, TEllipseFill, TDiamond, TDiamondFill, TBridge, TRamp, TWand, TMoveSel, TLasso, TFog, TFogErase, TRemix, TMeasure, TMeasureRect, TMeasurePoly, TMeasureLine, TEdges };
enum NotesTool { NSelect, NBrush, NErase, NLine, NContour, NPolygon, NRect, NRectFill, NEllipse, NEllipseFill, NDiamond, NDiamondFill, NText };  // (core/notes_tool.inc)
// Elements: the texts, icons, menus, pictures and effects of an EUD project, put on the map (core/elements_tool.inc).
enum ElementsTool { ESelect, EText, EButton, EIcon, EBox, EPicture, EMenu };
bool elementsToolOn();            // Elements mode, a map of an EUD project
bool elementsSteps();             // Undo and Redo are the elements' (Elements mode, in the Map workspace)
void elementsDown(float x, float y, unsigned mods);
void elementsMove(float x, float y, unsigned mods);
void elementsUp();
bool elementsCancel();            // Esc: what the mouse does stops. False: nothing was
bool elementsDeselect();
bool elementsSelectedAny();
bool elementsNudge(int dx, int dy);
bool elementsCommand(int id);     // the Edit menu's commands
bool elementsPasteGray();
bool elementsDoubleClick(float x, float y);
bool elementsEnter();
bool elementsMenuPick(int pick);
enum LayersTool { LayersMove };  // Map Layers (core/map_layers.inc)  // (Line to Polygon, Bridge, Ramp: core/terrain_shapes.inc)
// Rectangle, Ellipse and Diamond, outline or filled: a drag from one corner to the other (core/terrain_shapes.inc).
inline bool isBoxTool(int tool) { return tool == TRect || tool == TRectFill || tool == TEllipse || tool == TEllipseFill || tool == TDiamond || tool == TDiamondFill; }
// The shapes' outlines that the brush paints (Line, Rectangle, Ellipse, Diamond); the others fill.
inline bool isStrokeShape(int tool) { return tool == TLine || tool == TRect || tool == TEllipse || tool == TDiamond; }
// Bridge: a drag from the ground across water to the ground (src/bridges.cpp), as Line with the angle locked to the
// map's diagonals. Ramp: a stroke along a cliff edge (src/ramps.cpp), as Contour's.
// The Terrain tools that change the terrain there without the list's pick (it stays picked, faded in the list):
// Bridge and Ramp (their kits' tiles), Jumble (the terrains under the brush).
inline bool terrainToolIgnoresPick(int tool) { return tool == TBridge || tool == TRamp || tool == TJumble || tool == TWand || tool == TEdges || tool == TMoveSel || tool == TLasso || tool == TFog || tool == TFogErase || tool == TRemix || tool == TMeasure || tool == TMeasureRect || tool == TMeasurePoly || tool == TMeasureLine; }
// Terrain's Paint fog (TFog) and Erase fog (TFogErase) tools (core/fog_layer.inc): they add or remove the map's fog of
// war (CHK MASK) of the players that the tool strip selects (Drag::Fog).
inline bool isFogTool(int tool) { return tool == TFog || tool == TFogErase; }
bool fogToolOn();                                     // Terrain mode, Paint fog or Erase fog, a map open
// The tools' choices in the tool strip (core/views_toolstrip.inc): the players (a bit each, Player 1 to Player 8; one at
// least; the keys 1 to 8 add or remove one, 9 selects all 8), and the shape (0 Brush, 1 Rectangle, 2 Fill).
struct FogTool {
    uint8_t players = 1;
    int shape = 0;
};
inline FogTool gFogTool;
uint8_t fogToolBits();                                // (core/fog_layer.inc: the players' bits, one at least)
std::wstring fogToolPlayerName();                     // ("Player 3", "Player 1, Player 4", "Player 1 to Player 8")
std::wstring fogText(const wchar_t* format, int n = 0);  // (a text with the players for %ls)
void fogMouseDown(float wx, float wy, unsigned mods);
void fogMouseMove(float wx, float wy, unsigned mods);
void fogMouseUp(float wx, float wy, unsigned mods);
// Terrain's Remix brush (TRemix) (core/remix_tool.inc; docs/spec/terrain.md TER-115): new terrain like that of the
// remix reference (an area of the map that the selection marks; with none, the whole map), where the brush paints,
// joined to the terrain round it. Isometric: the ISOM corners; the other kinds:
// the tiles. Drag::Remix: the brush's press (the area so far); the release makes the terrain on a thread.
inline bool isRemixTool(int tool) { return tool == TRemix; }
// Terrain's Measure tools (core/area_measure.inc; docs/spec/terrain.md TER-121): the line, the brush, the rectangle, the
// polygon.
inline bool isMeasureTool(int tool) { return tool == TMeasure || tool == TMeasureRect || tool == TMeasurePoly || tool == TMeasureLine; }
bool remixToolOn();                                   // Terrain mode, Remix brush, a map open
void remixToolPicked();                               // (the strip: the tool picked; the selection becomes the reference)
bool remixUseSelection();                             // (the selection becomes the reference; false: no selection)
void remixSelection();                                // (the map's menu, Remix terrain: new terrain in the terrain selection)
void remixMouseDown(float wx, float wy, unsigned mods);
void remixMouseMove(float wx, float wy);
void remixMouseUp();
void remixStrokeCancel();                             // (Esc during the press: the area goes)
bool remixBusy();                                     // (a remix is being made)
void cancelRemix();
void remixPoll();                                     // (each frame: a finished remix goes on the map)
inline bool isShapeTool(int tool) { return tool == TLine || tool == TContour || tool == TPolygon || isBoxTool(tool) || tool == TBridge || tool == TRamp; }
// The Terrain tool strip's choices (core/views_toolstrip.inc: terrainKind): 0 Isometric, 1 Tile, 2 Custom, 3 Rectangle,
// and their order in the strip and Mode > Terrain tools: Isometric, Rectangle, Tile, Custom.
constexpr int kTerrainKinds = 4;
constexpr int kTerrainKindOrder[kTerrainKinds] = {0, 3, 1, 2};
int terrainKind();
void setTerrainKind(int kind);
int nextTerrainKind(int kind);
enum UnitTool { UPlace, USpray, UReplace, UFill, UErase };
enum DoodadTool { DPlace, DSpray, DFill, DErase };
enum SpriteTool { SPlace, SSpray, SErase };
enum LocationTool { LSelect, LErase };
// View > Ranges (and the Units mode's right-click menu): the ranges of the selected units that show, a bit each in the
// order of kRangeKinds; 0: none.
int gRangeKinds = 0;
struct RangeKind {
    const wchar_t* menu;   // its item
    const wchar_t* named;  // its name and color in the message
};
constexpr RangeKind kRangeKinds[] = {{L"&Sight", L"sight (yellow)"}, {L"&Target acquisition", L"target acquisition (orange)"},
                                     {L"&Ground weapon", L"ground weapon (red)"}, {L"&Air weapon", L"air weapon (blue)"},
                                     {L"&Detection", L"detection (green)"}, {L"&Psi field", L"psi field (purple)"}};
constexpr int kRangeKindCount = int(sizeof kRangeKinds / sizeof kRangeKinds[0]), kRangeAll = (1 << kRangeKindCount) - 1;
bool rangeShown(int kind) { return (gRangeKinds >> kind) & 1; }
// View > Map content (GitHub feedback #117): the map's layers that show. Locations: app.showLocations.
struct MapLayers {
    bool terrain = true, doodads = true, sprites = true, units = true, revealers = true, creep = true, starts = true;
    bool protectedTerrain = true;  // View > Map content > Protected terrain (core/protected_layer.inc)
    bool modLight = true;          // View > Graphics > Mod lighting (core/mod_maps.inc)
    bool notes = true;             // View > Map content > Notes (core/notes_tool.inc)
    bool unitWarnings = true;      // View > Map content > Unit warnings (core/unit_warnings.inc)
} gLayers;
