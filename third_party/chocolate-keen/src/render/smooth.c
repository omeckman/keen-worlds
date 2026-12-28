/* Keen Worlds: smooth motion for Keen 1-3 (GPL v2 or later).
 *
 * After each picture the game draws, its camera, sprites and tiles are kept.
 * Until the next one, the window shows the way from the picture before to this
 * one, so what is seen is one game picture (about 41 ms) behind.
 *
 * Every list is first drawn at the original positions and compared with the
 * page the game made. Only when they agree is anything moved; windows, text and
 * special scenes drawn straight onto the page are therefore shown as they are.
 *
 * The idea of sliding each object between two refreshes, and of telling reused
 * object slots apart, follows Megarocket (CrossplayGaming, GPL v2 or later).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "SDL.h"

#include "core/globals.h"
#include "engine/engine_timing.h"
#include "render/smooth.h"

#define VIEW_W ENGINE_EGA_GFX_WIDTH
#define VIEW_H ENGINE_EGA_GFX_HEIGHT
#define MAX_SCALE 4        // finest step: a quarter of an original pixel
#define MAX_SPRITES 0x1f4  // as many as the engine's own list holds
#define MAX_TILES 0x64
#define MAX_OBJECTS 0x50
#define JUMP (48 << 8)     // further than this in one picture is a jump, not a move
#define MAX_GAP 250000     // microseconds; nothing slides across a longer pause
#define MARGIN 4           // tiles kept around the view
#define GRID_W (21 + 2 * MARGIN)
#define GRID_H (14 + 2 * MARGIN)
#define ONE 65536          // the full way from one picture to the next

// Positions are in the game's units: 256 to a pixel.
typedef struct {
    int32_t x, y;           // where the game put it
    int32_t fromX, fromY;   // shown at the start
    int32_t toX, toY;       // shown at the end
} Path_T;

typedef struct {
    Path_T path;
    int owner;              // slot and generation, -1: none
    int32_t offsetX, offsetY;
    uint16_t frame;
    bool listed;            // the original draws it too (it skips some at the edge)
} SmoothSprite_T;

typedef struct {
    int x, y;               // world pixels
    uint16_t tile;
} SmoothTile_T;

typedef struct {
    bool exists, matchesPage;
    int64_t time;
    Path_T camera;
    int spriteCount, tileCount;
    SmoothSprite_T sprites[MAX_SPRITES];
    SmoothTile_T tiles[MAX_TILES];
    int gridX, gridY, animation;
    uint16_t grid[GRID_H][GRID_W];
} Picture_T;

static Picture_T pictures[2];
static Picture_T *shown = &pictures[0], *before = &pictures[1];

// The list being placed
static SmoothSprite_T placed[MAX_SPRITES];
static SmoothTile_T placedTiles[MAX_TILES];
static int placedCount, placedTileCount;
static int nextOwner = -1;
static int32_t nextOffsetX, nextOffsetY;
static int generations[MAX_OBJECTS];

static bool isMoving, isEndShown;
static int64_t duration;
static int64_t syncTime;
static bool hasSyncTime;
static int64_t lastPresent;

static uint8_t page[VIEW_W * VIEW_H];                                // the picture as the game drew it
static uint8_t canvas[VIEW_W * MAX_SCALE * VIEW_H * MAX_SCALE];
#if SDL_VERSION_ATLEAST(2,0,0)
static SDL_Texture *texture;
#endif
static int textureScale;

static struct {
    unsigned pictures, matching, moving, presents, between;
    int64_t composeTime;
} stats;

static bool isEnabled(void) {
#if SDL_VERSION_ATLEAST(2,0,0)
    return engine_arguments.smoothMotion
        && CVort_engine_isOutputTexture() && engine_screen.client.currVidMode == CVORT_VIDEO_MODE_GRAPHICS;
#else
    return false;
#endif
}

// SDL_GetTicks in microseconds, on the clock the engine's timing uses. The
// fraction comes from the performance counter: their smallest difference is
// the one seen right when a millisecond begins.
static int64_t getTime(void) {
    static bool started;
    static int64_t difference;
    int64_t frequency = (int64_t)SDL_GetPerformanceFrequency(), counter = (int64_t)SDL_GetPerformanceCounter();
    int64_t precise = counter / frequency * 1000000 + counter % frequency * 1000000 / frequency;
    int64_t now = precise - 1000 * (int64_t)SDL_GetTicks();
    if (!started || now < difference) {
        difference = now;
        started = true;
    }
    return precise - difference;
}

static int floorDiv(int value, int by) {
    return value >= 0 ? value / by : -((by - 1 - value) / by);
}

/*** What the game places ***/

void CVort_smooth_setOwner(int object, int32_t offsetX, int32_t offsetY) {
    if (object < 0 || object >= MAX_OBJECTS)
        return;
    nextOwner = generations[object] * MAX_OBJECTS + object;
    nextOffsetX = offsetX;
    nextOffsetY = offsetY;
}

void CVort_smooth_newObject(int object) {
    if (object >= 0 && object < MAX_OBJECTS)
        generations[object] = (generations[object] + 1) & 0xFFFFF;
}

void CVort_smooth_startList(void) {
    placedCount = placedTileCount = 0;
    nextOwner = -1;
    nextOffsetX = nextOffsetY = 0;
}

void CVort_smooth_noteSync(void) {
    syncTime = CVort_engine_convertMomentFromGameTicksToMicroSec(ticks_sync);
    hasSyncTime = true;
}

void CVort_smooth_noteSprite(int32_t posX, int32_t posY, uint16_t frame) {
    if (placedCount < MAX_SPRITES) {
        SmoothSprite_T *sprite = &placed[placedCount++];
        memset(sprite, 0, sizeof(*sprite));
        sprite->path.x = posX;
        sprite->path.y = posY;
        sprite->frame = frame;
        sprite->owner = nextOwner;
        sprite->offsetX = nextOffsetX;
        sprite->offsetY = nextOffsetY;
    }
    nextOwner = -1;
    nextOffsetX = nextOffsetY = 0;
}

void CVort_smooth_noteSpriteListed(void) {
    if (placedCount)
        placed[placedCount - 1].listed = true;
}

void CVort_smooth_noteTile(int32_t pixelX, int32_t pixelY, uint16_t tile) {
    if (placedTileCount < MAX_TILES) {
        SmoothTile_T *noted = &placedTiles[placedTileCount++];
        noted->x = pixelX;
        noted->y = pixelY;
        noted->tile = tile;
    }
}

/*** From one picture to the next ***/

// Whatever rests is shown on whole pixels, as in the original. What moves keeps
// its exact place (less half a pixel, the average of what rounding takes away).
static int32_t endOfWay(int32_t from, int32_t to) {
    return from == to ? to & ~0xFF : to - 0x80;
}

static bool isNear(int32_t a, int32_t b) {
    return a - b <= JUMP && b - a <= JUMP;
}

// a: the same thing one picture earlier, offset by (dx, dy); NULL if it is new
static void setPath(Path_T *path, const Path_T *a, int32_t dx, int32_t dy) {
    if (a && isNear(a->x + dx, path->x) && isNear(a->y + dy, path->y)) {
        path->toX = endOfWay(a->x + dx, path->x);
        path->toY = endOfWay(a->y + dy, path->y);
        path->fromX = a->toX + dx;
        path->fromY = a->toY + dy;
    } else {
        path->fromX = path->toX = path->x & ~0xFF;
        path->fromY = path->toY = path->y & ~0xFF;
    }
}

static int countUnowned(const Picture_T *picture) {
    int count = 0;
    for (int i = 0; i < picture->spriteCount; i++)
        count += picture->sprites[i].owner < 0;
    return count;
}

static void setSpritePaths(Picture_T *picture, const Picture_T *earlier) {
    // Scenes place their sprites without an owner: there the order tells them
    // apart, as long as there are equally many.
    bool useOrder = countUnowned(picture) == countUnowned(earlier);
    int position = 0;
    for (int i = 0; i < picture->spriteCount; i++) {
        SmoothSprite_T *sprite = &picture->sprites[i];
        const SmoothSprite_T *same = NULL, *carrier = NULL;
        if (sprite->owner >= 0) {
            for (int j = 0; j < earlier->spriteCount; j++) {
                const SmoothSprite_T *other = &earlier->sprites[j];
                if (other->owner != sprite->owner)
                    continue;
                if (other->offsetX == sprite->offsetX && other->offsetY == sprite->offsetY)
                    same = other;
                else if (!other->offsetX && !other->offsetY)
                    carrier = other;
            }
        } else if (useOrder) {
            while (position < earlier->spriteCount && earlier->sprites[position].owner >= 0)
                position++;
            if (position < earlier->spriteCount)
                same = &earlier->sprites[position++];
        }
        if (same)
            setPath(&sprite->path, &same->path, 0, 0);
        else if (carrier) // e.g. a halo that has just appeared around Keen
            setPath(&sprite->path, &carrier->path, sprite->offsetX, sprite->offsetY);
        else
            setPath(&sprite->path, NULL, 0, 0);
    }
}

static void keepGrid(Picture_T *picture) {
    picture->gridX = floorDiv(scroll_x, 0x1000) - MARGIN;
    picture->gridY = floorDiv(scroll_y, 0x1000) - MARGIN;
    picture->animation = anim_plane_i;
    for (int y = 0; y < GRID_H; y++) {
        int mapY = picture->gridY + y;
        mapY = mapY < 0 ? 0 : mapY >= map_height_tile ? map_height_tile - 1 : mapY;
        for (int x = 0; x < GRID_W; x++) {
            int mapX = picture->gridX + x;
            mapX = mapX < 0 ? 0 : mapX >= map_width_tile ? map_width_tile - 1 : mapX;
            uint16_t tile = (uint16_t)map_data_tiles[mapY * map_width_tile + mapX];
            picture->grid[y][x] = tile < engine_egaHeadGeneral.tileNum ? tile : 0;
        }
    }
}

/*** Drawing, at `scale` steps to a pixel ***/

typedef struct {
    int scale, cameraX, cameraY; // in steps
} View_T;

// One original pixel as a square: keep the bits in `keep`, then add `add`.
static inline void putPixel(int scale, int x, int y, uint8_t keep, uint8_t add) {
    int right = x + scale, bottom = y + scale, width = VIEW_W * scale;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (right > width) right = width;
    if (bottom > VIEW_H * scale) bottom = VIEW_H * scale;
    for (; y < bottom; y++)
        for (int i = x; i < right; i++)
            canvas[y * width + i] = (canvas[y * width + i] & keep) | add;
}

static void drawBackground(const Picture_T *picture, const View_T *view) {
    static uint8_t line[(VIEW_W + 32) * MAX_SCALE];
    int scale = view->scale, width = VIEW_W * scale, lastRow = 0;
    int firstTile = floorDiv(view->cameraX, 16 * scale), skip = view->cameraX - firstTile * 16 * scale;
    bool isLineReady = false;
    for (int y = 0; y < VIEW_H * scale; y++) {
        int row = floorDiv(view->cameraY + y, scale);
        if (!isLineReady || row != lastRow) {
            int tileY = floorDiv(row, 16), gridY = tileY - picture->gridY;
            gridY = gridY < 0 ? 0 : gridY >= GRID_H ? GRID_H - 1 : gridY;
            uint8_t *out = line;
            for (int x = 0; x < VIEW_W / 16 + 1; x++) {
                int gridX = firstTile + x - picture->gridX;
                gridX = gridX < 0 ? 0 : gridX >= GRID_W ? GRID_W - 1 : gridX;
                const uint8_t *in = engine_egaTiles[anim_plane[picture->animation][picture->grid[gridY][gridX]]] + 16 * (row - 16 * tileY);
                for (int i = 0; i < 16; i++, in++)
                    for (int j = 0; j < scale; j++)
                        *out++ = *in;
            }
            lastRow = row;
            isLineReady = true;
        }
        memcpy(canvas + y * width, line + skip, width);
    }
}

// x, y: steps from the view's corner
static void drawSprite(const View_T *view, int x, int y, uint16_t frame) {
    int scale = view->scale;
    const MaskedSpriteEntry_T *entry = &engine_maskedSpriteEntry[4 * frame];
    const uint8_t *in = engine_egaSprites[frame];
    for (int row = 0; row < entry->height; row++)
        for (int column = 0; column < 8 * entry->width; column++, in++)
            if (*in != 16)
                putPixel(scale, x + column * scale, y + row * scale, (*in & 16) ? 15 : 0, *in & 15);
}

static void drawTile(const View_T *view, int x, int y, const uint8_t *in, bool isMasked) {
    int scale = view->scale;
    if (x <= -16 * scale || y <= -16 * scale || x >= VIEW_W * scale || y >= VIEW_H * scale)
        return;
    for (int row = 0; row < 16; row++)
        for (int column = 0; column < 16; column++, in++) {
            uint8_t keep = isMasked ? in[256] & 15 : 0;
            if (keep != 15)
                putPixel(scale, x + column * scale, y + row * scale, keep, *in & ~keep & 15);
        }
}

// The parts of the map in front of a sprite (its corner in steps on the map)
static void drawForeground(const Picture_T *picture, const View_T *view, int x, int y, uint16_t frame) {
    int scale = view->scale, pixelX = floorDiv(x, scale), pixelY = floorDiv(y, scale);
    const MaskedSpriteEntry_T *entry = &engine_maskedSpriteEntry[4 * frame];
    int left = floorDiv(pixelX, 16), top = floorDiv(pixelY, 16);
    int right = floorDiv(pixelX + 8 * entry->width - (pixelX * scale == x), 16);
    int bottom = floorDiv(pixelY + entry->height - (pixelY * scale == y), 16);
    // The original counts in bytes, with the width of the copy shifted to fit
    int byteRight = floorDiv(floorDiv(pixelX, 8) + entry[(pixelX & 7) / 2].width - 1, 2);
    if (byteRight > right)
        right = byteRight;
    for (int tileY = top; tileY <= bottom; tileY++)
        for (int tileX = left; tileX <= right; tileX++) {
            int gridX = tileX - picture->gridX, gridY = tileY - picture->gridY;
            if (gridX < 0 || gridY < 0 || gridX >= GRID_W || gridY >= GRID_H)
                continue;
            uint16_t tile = picture->grid[gridY][gridX];
            int type = TILEINFO_Type[tile];
            if (type >= 0)
                continue;
            drawTile(view, tileX * 16 * scale - view->cameraX, tileY * 16 * scale - view->cameraY,
                     engine_egaTiles[type == -2 ? tile : anim_plane[picture->animation][tile]], type == -2);
        }
}

static uint16_t safeFrame(uint16_t frame) {
    return frame < engine_egaHeadGeneral.spriteNum ? frame : 0;
}

static void drawPlacedTiles(const Picture_T *picture, const View_T *view) {
    for (int i = 0; i < picture->tileCount; i++) {
        uint16_t tile = picture->tiles[i].tile;
        if (tile >= engine_egaHeadGeneral.tileNum)
            tile = 0;
        drawTile(view, picture->tiles[i].x * view->scale - view->cameraX, picture->tiles[i].y * view->scale - view->cameraY,
                 engine_egaTiles[anim_plane[picture->animation][tile]], false);
    }
}

// The picture exactly as the original draws it: sprites on even pixels only
static void composeOriginal(const Picture_T *picture) {
    View_T view = {1, scroll_x >> 8, scroll_y >> 8};
    int positions[MAX_SPRITES][2];
    drawBackground(picture, &view);
    for (int i = 0; i < picture->spriteCount; i++) {
        const SmoothSprite_T *sprite = &picture->sprites[i];
        // Like the engine: rounded towards zero, then on 16 pixels of the camera
        positions[i][0] = (sprite->path.x / 0x100) & ~1;
        positions[i][1] = sprite->path.y / 0x100;
        if (sprite->listed)
            drawSprite(&view, positions[i][0] - view.cameraX, positions[i][1] - view.cameraY, safeFrame(sprite->frame));
    }
    for (int i = 0; i < picture->spriteCount; i++)
        if (picture->sprites[i].listed)
            drawForeground(picture, &view, positions[i][0], positions[i][1], safeFrame(picture->sprites[i].frame));
    drawPlacedTiles(picture, &view);
}

static int64_t along(int32_t from, int32_t to, int way) {
    return (int64_t)from * ONE + (int64_t)(to - from) * way;
}

static int toSteps(int64_t position, int scale) {
    return (int)((position * scale) >> 24); // 8 bits of units, 16 of the way
}

// way: 0 the start, ONE the end
static void composeBetween(const Picture_T *picture, int scale, int way) {
    int64_t cameraX = along(picture->camera.fromX, picture->camera.toX, way);
    int64_t cameraY = along(picture->camera.fromY, picture->camera.toY, way);
    View_T view = {scale, toSteps(cameraX, scale), toSteps(cameraY, scale)};
    int positions[MAX_SPRITES][2];
    drawBackground(picture, &view);
    for (int i = 0; i < picture->spriteCount; i++) {
        const Path_T *path = &picture->sprites[i].path;
        int64_t x = along(path->fromX, path->toX, way), y = along(path->fromY, path->toY, way);
        // What moves is rounded on the screen, so that Keen does not shake
        // while the camera follows; what rests is rounded with the map.
        positions[i][0] = path->fromX != path->toX ? toSteps(x - cameraX, scale) : toSteps(x, scale) - view.cameraX;
        positions[i][1] = path->fromY != path->toY ? toSteps(y - cameraY, scale) : toSteps(y, scale) - view.cameraY;
        drawSprite(&view, positions[i][0], positions[i][1], safeFrame(picture->sprites[i].frame));
    }
    for (int i = 0; i < picture->spriteCount; i++)
        drawForeground(picture, &view, positions[i][0] + view.cameraX, positions[i][1] + view.cameraY, safeFrame(picture->sprites[i].frame));
    drawPlacedTiles(picture, &view);
}

static const uint8_t *getPageLine(int y) {
    return engine_screen.client.byteEgaMemory + engine_screen.client.currEgaStartAddr + engine_screen.client.currPanning + y * ENGINE_EGA_GFX_SCANLINE_LEN;
}

static bool isPageUnchanged(const uint8_t *picture) {
    for (int y = 0; y < VIEW_H; y++)
        if (memcmp(picture + y * VIEW_W, getPageLine(y), VIEW_W))
            return false;
    return true;
}

/*** Called by the engine ***/

static bool isPathMoving(const Path_T *path) {
    return path->fromX != path->toX || path->fromY != path->toY;
}

void CVort_smooth_pictureDrawn(void) {
    stats.pictures++;
    if (!isEnabled()) {
        shown->exists = isMoving = hasSyncTime = false;
        return;
    }
    Picture_T *earlier = shown, *picture = before;
    before = earlier;
    shown = picture;

    int64_t now = getTime();
    picture->exists = true;
    picture->time = hasSyncTime && now - syncTime < 100000 && syncTime - now < 100000 ? syncTime : now;
    hasSyncTime = false;
    picture->spriteCount = placedCount;
    memcpy(picture->sprites, placed, placedCount * sizeof(*placed));
    picture->tileCount = placedTileCount;
    memcpy(picture->tiles, placedTiles, placedTileCount * sizeof(*placedTiles));
    keepGrid(picture);

    composeOriginal(picture);
    memcpy(page, canvas, sizeof(page));
    picture->matchesPage = isPageUnchanged(page);

    duration = picture->time - earlier->time;
    bool isFollowing = earlier->exists && duration > 0 && duration <= MAX_GAP
        && isNear(earlier->camera.x, scroll_x) && isNear(earlier->camera.y, scroll_y);
    static Picture_T nothing;
    picture->camera.x = scroll_x;
    picture->camera.y = scroll_y;
    setPath(&picture->camera, isFollowing ? &earlier->camera : NULL, 0, 0);
    setSpritePaths(picture, isFollowing ? earlier : &nothing);

    isMoving = isPathMoving(&picture->camera);
    for (int i = 0; i < picture->spriteCount && !isMoving; i++)
        isMoving = isPathMoving(&picture->sprites[i].path);
    isMoving = isMoving && picture->matchesPage;
    isEndShown = false;

    stats.matching += picture->matchesPage;
    stats.moving += isMoving;
}

// Is it time for a picture in between?
bool CVort_smooth_wantsPresent(void) {
    if (!isMoving || isEndShown || !isEnabled())
        return false;
#if SDL_VERSION_ATLEAST(2,0,0)
    static int64_t interval;
    if (!interval) {
        SDL_DisplayMode mode;
        int rate = !SDL_GetWindowDisplayMode(engine_screen.sdl.window, &mode) && mode.refresh_rate > 0 ? mode.refresh_rate : 60;
        interval = 1000000 / rate;
    }
    return getTime() - lastPresent >= interval - 2000;
#else
    return false;
#endif
}

void CVort_smooth_freeTexture(void) {
#if SDL_VERSION_ATLEAST(2,0,0)
    if (texture)
        SDL_DestroyTexture(texture);
    texture = NULL;
#endif
}

#if SDL_VERSION_ATLEAST(2,0,0)
static bool prepareTexture(void) {
    // Enough steps for one per screen pixel, as far as allowed
    int scale = (engine_screen.dims.viewportRect.h + VIEW_H - 1) / VIEW_H;
    scale = scale < 1 ? 1 : scale > MAX_SCALE ? MAX_SCALE : scale;
    if (texture && textureScale == scale)
        return true;
    CVort_smooth_freeTexture();
    char *oldHint = SDL_GetHint(SDL_HINT_RENDER_SCALE_QUALITY) ? SDL_strdup(SDL_GetHint(SDL_HINT_RENDER_SCALE_QUALITY)) : NULL;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, engine_arguments.bilinearInterpolation ? "linear" : "nearest");
    texture = SDL_CreateTexture(engine_screen.sdl.renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, VIEW_W * scale, VIEW_H * scale);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, oldHint ? oldHint : "nearest");
    SDL_free(oldHint);
    textureScale = scale;
    return texture != NULL;
}
#endif

// Shows the current moment. False: not for this module, show the page as usual.
bool CVort_smooth_present(void) {
    if (!isEnabled())
        return false;
#if SDL_VERSION_ATLEAST(2,0,0)
    if (!prepareTexture())
        return false;
    int64_t now = getTime();
    lastPresent = now;
    int scale = textureScale;
    if (shown->exists && shown->matchesPage && isPageUnchanged(page)) {
        int64_t passed = now - shown->time;
        int way = !isMoving || passed >= duration ? ONE : passed <= 0 ? 0 : (int)(passed * ONE / duration);
        composeBetween(shown, scale, way);
        if (way == ONE)
            isEndShown = true;
        else
            stats.between++;
    } else { // something was drawn on the page itself
        isMoving = false;
        for (int y = 0; y < VIEW_H; y++) {
            const uint8_t *in = getPageLine(y);
            uint8_t *line = canvas + y * scale * VIEW_W * scale, *out = line;
            for (int x = 0; x < VIEW_W; x++)
                for (int i = 0; i < scale; i++)
                    *out++ = in[x];
            for (int i = 1; i < scale; i++)
                memcpy(line + i * VIEW_W * scale, line, VIEW_W * scale);
        }
    }

    uint32_t colors[16];
    for (int i = 0; i < 16; i++)
        colors[i] = 0xFF000000 | engine_egaRGBColorTable[engine_screen.client.currParsedPalette[i]];
    void *pixels;
    int pitch;
    if (SDL_LockTexture(texture, NULL, &pixels, &pitch))
        return false;
    const uint8_t *in = canvas;
    for (int y = 0; y < VIEW_H * scale; y++) {
        uint32_t *out = (uint32_t *)((uint8_t *)pixels + y * pitch);
        for (int x = 0; x < VIEW_W * scale; x++)
            *out++ = colors[*in++ & 15];
    }
    SDL_UnlockTexture(texture);
    stats.composeTime += getTime() - now;
    stats.presents++;

    uint32_t border = engine_egaRGBColorTable[engine_screen.client.currParsedBorderColor];
    SDL_RenderClear(engine_screen.sdl.renderer);
    SDL_SetRenderDrawColor(engine_screen.sdl.renderer, border >> 16, (border >> 8) & 0xFF, border & 0xFF, 0xFF);
    SDL_RenderFillRect(engine_screen.sdl.renderer, &engine_screen.dims.borderedViewportRect);
    SDL_SetRenderDrawColor(engine_screen.sdl.renderer, 0, 0, 0, 0xFF);
    SDL_RenderCopy(engine_screen.sdl.renderer, texture, NULL, &engine_screen.dims.viewportRect);
    SDL_RenderPresent(engine_screen.sdl.renderer);
    return true;
#else
    return false;
#endif
}

void CVort_smooth_printStats(void) {
    if (getenv("KEEN_SMOOTH_STATS"))
        CVort_engine_cross_logMessage(CVORT_LOG_MSG_NORMAL,
            "Smooth motion: %u game pictures, %u as the original, %u moving; %u shown, %u in between, %u us each\n",
            stats.pictures, stats.matching, stats.moving, stats.presents, stats.between,
            stats.presents ? (unsigned)(stats.composeTime / stats.presents) : 0);
}
