#ifndef SB_CATALOG_GENRES_H
#define SB_CATALOG_GENRES_H

#include "core/json.h"
#include <strings.h>

/* Stable bit positions for the slim catalogue cache. Older entries have
   no genre information and can still be ranked by row and type. */
static const char *const catalog_genres[] = {
  "Action", "Adventure", "Animation", "Biography", "Comedy", "Crime",
  "Documentary", "Drama", "Family", "Fantasy", "History", "Horror",
  "Music", "Musical", "Mystery", "Romance", "Sci-Fi", "Sport", "Thriller",
  "War", "Western", "Reality", "Kids"
};
#define CATALOG_GENRE_COUNT (sizeof catalog_genres / sizeof *catalog_genres)
static inline unsigned catalog_genre_mask(const cJSON *meta) {
  const cJSON *genres = js_arr(meta, "_genresEn"), *v;
  if (!genres) genres = js_arr(meta, "genres");
  if (!genres) {
    double cached = js_num(meta, "genreMask", 0);
    return cached > 0 && cached < (1u << CATALOG_GENRE_COUNT) ? (unsigned)cached : 0;
  }
  unsigned mask = 0;
  cJSON_ArrayForEach(v, genres) {
    const char *name = cJSON_GetStringValue(v);
    if (!name) continue;
    if (!strcasecmp(name, "Science Fiction")) name = "Sci-Fi";
    for (unsigned i = 0; i < CATALOG_GENRE_COUNT; i++)
      if (!strcasecmp(name, catalog_genres[i])) { mask |= 1u << i; break; }
  }
  return mask;
}
#endif
