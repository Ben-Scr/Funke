// HarfBuzz's single-file build (External/harfbuzz, "Old MIT" license), compiled once into the engine. No PCH and
// vendor warnings off (see Funke-Engine/premake5.lua); the text code includes <hb.h> through the private include path.
#include "harfbuzz.cc"
// HarfBuzz's raster library paints color glyphs (COLR v0/v1 emoji) into RGBA images; built without libpng, so
// bitmap-only emoji fonts (CBDT, sbix) are not painted.
#include "hb-raster-draw.cc"
#include "hb-raster-image.cc"
#include "hb-raster-paint.cc"
