/* SPDX-License-Identifier: MIT. In libdirectass.so, which has FreeType. */
#include <ft2build.h>
#include <stdio.h>
#include FT_FREETYPE_H

/* A font file's family; 0 if it can't be read. */
int direct_font_family(const char* path, char* out, unsigned size) {
  FT_Library library;
  FT_Face face;
  int ok = 0;
  if (FT_Init_FreeType(&library)) return 0;
  if (!FT_New_Face(library, path, 0, &face)) {
    if (face->family_name) ok = snprintf(out, size, "%s", face->family_name) > 0;
    FT_Done_Face(face);
  }
  FT_Done_FreeType(library);
  return ok;
}
