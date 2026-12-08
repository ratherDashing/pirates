// Setting up a land battle and the helpers the rest of it uses: the turn change, the grid and its terrain, line of
// sight, the units' formations, and the troop placement screen.
#ifndef LAND_LANDBATTLESETUP_H
#define LAND_LANDBATTLESETUP_H

#include "land/LandBattle.h"

class SceneModel;

// The Ctrl and Shift buttons of the on-screen keypad, lit while the key is held.
void DrawLandModifierKeys();
#ifdef PIRATES_MODERN
// Shift and Ctrl as the battle reads them (the keypad's other orders; turning a unit where it stands): the keyboard's
// keys, or the pad's triggers held, LT for Shift and RT for Ctrl (Ctrl with both, as with both keys).
bool IsLandShiftHeld();
bool IsLandCtrlHeld();
#endif
// Hands the turn to the side: its units get their moves back, the other side's are done.
void StartLandTurn(int side);
// Whether a unit that has not routed is still firing, charging, fighting or walking.
bool IsAnyLandUnitActing();
// The direction (g_dirToXOffset / g_dirToYOffset) of a step of (dx, dy) cells, -1 for none.
int GetDirectionOfOffset(int dx, int dy);
// The grid column / row of a world position.
int LandGridX(int x);
int LandGridY(int y);
// The eLandTerrain under a world position.
int GetLandTerrain(int x, int y);
// The eLandTerrain of a cell; the coordinates wrap modulo LAND_GRID_SIZE.
int GetLandTerrainAtCell(int gridX, int gridY);
// Whether the unit (side, index) at (fromX, fromY) can see (toX, toY): forest cells on the way block it.
bool HasLineOfSight(int fromX, int fromY, int toX, int toY, int side, int index);
// Where a figure of a unit of that type stands in formation around the unit's centre (centreX, centreY).
void GetFormationPosition(int type, bool playerSide, int heading, int centreX, int centreY, int figure, int* x,
                          int* y);
// Puts a new unit into the side's first free slot, standing in formation in the middle of the cell; nothing when the
// side is full. facing is a direction 0..7.
void AddLandUnit(int side, int type, int figures, int gridX, int gridY, int facing);
// The unit standing on the cell: its index in that side, or with side -1 side * 256 + index; -1 for none.
int FindLandUnitAt(int gridX, int gridY, int side);
// Places the player's party at one of three start locations near the left edge, in units of up to twelve figures of
// menPerFigure men, and runs the troop placement screen until the battle is started.
void PlaceLandTroops(int menPerFigure);
// The straight-line distance from (x, y) to the nearest unit of the side (-1: either side), rounded.
int GetNearestLandUnitDistance(int side, int x, int y);

#endif
