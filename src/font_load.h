#pragma once
#include <gm.h>
#include <ft2build.h>
#include FT_FREETYPE_H

#if defined(_WIN32) || defined(_WIN64)
#define OS_DEFAULT_FONT "C:\\Windows\\Fonts\\consola.ttf"
#elif defined(__linux__) || defined(__APPLE__)
#define OS_DEFAULT_FONT "./res/fonts/LiberationMono-Regular.ttf"
// Tried in order, so an installed binary finds a font from any working directory.
#define OS_FONT_SEARCH_PATHS                                        \
    OS_DEFAULT_FONT,                                                \
    "/usr/local/share/hoimgview/fonts/LiberationMono-Regular.ttf",  \
    "/usr/share/hoimgview/fonts/LiberationMono-Regular.ttf",        \
    "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf", \
    "/usr/share/fonts/liberation/LiberationMono-Regular.ttf",       \
    "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",          \
    "/usr/share/fonts/dejavu/DejaVuSansMono.ttf",                   \
    "/System/Library/Fonts/Menlo.ttc"
#endif

#if !defined(OS_FONT_SEARCH_PATHS)
#define OS_FONT_SEARCH_PATHS OS_DEFAULT_FONT
#endif

typedef struct {
  vec2 botl, botr, topl, topr;
  s32 size[2];
  s32 bearing[2];
  u32 advance;
  bool renderable;
} Character;

typedef enum {
  FONT_LOAD_OK = 0,
  FONT_LOAD_ERROR_INIT_FREETYPE,
  FONT_LOAD_ERROR_FILE_FORMAT,
  FONT_LOAD_ERROR_SETTING_PIXEL_SIZE,
  FONT_LOAD_ERROR_LOADING,
} Font_Load_Status;

typedef struct {
  const s8* name;

  s64 font_size;
  s64 atlas_size;
  s64 max_height;
  s64 max_width;

  u32 flags;

  u32 atlas_full_id;

  u32 vao;
  u32 vbo;
  u32 ebo;

  u8* atlas_data;

  FT_Face face;
  Character characters[65536];
} Font_Info;

Font_Load_Status font_load(const s8* filepath, Font_Info* font, s32 pixel_point);
Font_Load_Status font_load_default(Font_Info* font, s32 pixel_point);
