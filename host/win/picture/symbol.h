// What the files of the symbols share. Others use picture.h.
#pragma once
#include "inside.h"

namespace vein::pics {

struct Row { const char *name, *is; };
extern const Row SYMBOLS[], SYMBOL_PATHS[];
extern const size_t SYMBOL_COUNT, SYMBOL_PATH_COUNT;

const float GRID = 1200; // a symbol's square
/// A symbol's square is so many times as large as the letters around it. Vein lays out 1.4 by 1.3 for it.
const float SQUARE = 1.3f;

/// A part of a symbol, on the grid. The first layer (0) is what it is about, the next what that lies on or is marked with.
struct Layer { Com<ID2D1Geometry> shape; uint32_t rank = 0; };
struct Symbol {
    std::vector<Layer> flat;    // for one color: what lies on something filled is cut out of it
    std::vector<Layer> layered; // for several: it is drawn over it, in the order from the back to the front
    bool exact = false;         // it is what was asked for, and not only close to it
};
/// Null for a name that means nothing here. Kept, by the weight as well.
const Symbol *symbolOf(std::string_view name, uint32_t weight);
/// The same symbol with `value` of it on, 0 to 1: the layers that are on, over all of them. False for one that has no value.
bool levels(std::string_view name, float value, uint32_t weight, const Symbol *&all, const Symbol *&on);
/// It points where one reads on or back: from the right to the left it is the other way around.
bool readsAlong(std::string_view name);

/// Draws its layers on `dc`, whose transform puts the grid where it belongs.
void drawLayers(ID2D1DeviceContext *dc, const std::vector<Layer> &layers, const D2D1_COLOR_F inks[3]);
/// The transform that puts the grid in the middle of `box`, `side` points large, on whole pixels when that is possible.
Matrix symbolPlace(const Matrix &around, float scale, Rect box, float side, bool mirrored);

}
