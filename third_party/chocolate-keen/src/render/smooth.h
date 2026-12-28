/* Keen Worlds: smooth motion for Keen 1-3 (GPL v2 or later).
 *
 * The game keeps its own rhythm of about 24 pictures a second. In between,
 * the camera and everything that moves are shown on their way from one picture
 * to the next. Nothing here changes the game itself.
 */
#ifndef CK_RENDER_SMOOTH_H
#define CK_RENDER_SMOOTH_H

#include <stdbool.h>
#include <stdint.h>

// The next sprite placed belongs to this object, drawn at an offset from it.
void CVort_smooth_setOwner(int object, int32_t offsetX, int32_t offsetY);
// This object slot now holds something new: do not slide it from the old place.
void CVort_smooth_newObject(int object);

// What the game places for the coming picture
void CVort_smooth_startList(void);
void CVort_smooth_noteSync(void);
void CVort_smooth_noteSprite(int32_t posX, int32_t posY, uint16_t frame);
void CVort_smooth_noteSpriteListed(void);
void CVort_smooth_noteTile(int32_t pixelX, int32_t pixelY, uint16_t tile);
void CVort_smooth_pictureDrawn(void);

// Showing it
bool CVort_smooth_wantsPresent(void);
bool CVort_smooth_present(void);
void CVort_smooth_freeTexture(void);
void CVort_smooth_printStats(void);

#endif
