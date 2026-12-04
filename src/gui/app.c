/**
 * Implementation of gui.h interface.
 */

#include "gui/app.h"
#include "SDL3/SDL_init.h"
#include "SDL3/SDL_keycode.h"
#include "SDL3/SDL_mouse.h"
#include "gui/cursor.h"
#include "gui/brush.h"
#include "gui/event_buffer.h"
#include "gui/sdl_utils.h"
#include "sim/tile.h"
#include "sim/sandbox.h"
#include "utils.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_render.h>
#include <SDL3_image/SDL_image.h>

#include <stdlib.h>
#include <assert.h>
#include <stdint.h>

const char *TILE_TEXTURE_FILENAMES[] = {
    [AIR] = "assets/tiles/air.png",
    [SAND] = "assets/tiles/sand.png",
    [WATER] = "assets/tiles/water.png",
    [WOOD] = "assets/tiles/wood.png",
    [STEAM] = "assets/tiles/steam.png",
    [FIRE] = "assets/tiles/fire.png",
    [FUEL] = "assets/tiles/fuel.png",
};
const char *PANEL_TEXTURE_FILENAMES[] = {
    [AIR] = "assets/panels/air_panel.png",
    [SAND] = "assets/panels/sand_panel.png",
    [WATER] = "assets/panels/water_panel.png",
    [WOOD] = "assets/panels/wood_panel.png",
    [STEAM] = "assets/panels/steam_panel.png",
    [FIRE] = "assets/panels/fire_panel.png",
    [FUEL] = "assets/panels/fuel_panel.png",
};

/**
 * Array to primary colors of all tiles, indexed by enum tile_type.
 */
static SDL_Color TILE_COLORS[NUM_TILE_TYPES] = {};

/**
 * Constants which determine what tile color variations looks like. 
 *
 * Each color variation has its color modulated by an empirically chosen value
 * for each sand tile color variant code.
 * Ex: For a color mod factor of 10, Color code 0 of a sand tile is modulated 
 * by 0*10=0,Color code 3 is modulated by 3*10=30.
 */
static constexpr unsigned char COLOR_MOD_FACTOR = 10;


/**
 * Array of pointers to all textures used by tiles and panels, indexed by
 * enum tile_type.
 */
static SDL_Texture *TILE_TEXTURES[NUM_TILE_TYPES] = {};
static SDL_Texture *PANEL_TEXTURES[NUM_TILE_TYPES] = {};


// ----- PRIVATE FUNCTIONS -----


/**
 * Loads into memory all textures used by tiles in the sandbox.
 * 
 * This function is idempotent, initializing textures several times does 
 * nothing.
 *
 * @param app Owning GUI application holding renderer to load textures onto.
 */
static void init_textures(const struct Application *app)
{
    if (*TILE_TEXTURES != nullptr || *PANEL_TEXTURES != nullptr)
    {
        return;
    }

    // Load all tile, panel, and highlight textures.
    for (int i = 0; i < NUM_TILE_TYPES; i++)
    {
        TILE_TEXTURES[i] = load_texture(app->renderer, TILE_TEXTURE_FILENAMES[i]);
        PANEL_TEXTURES[i] = load_texture(app->renderer, PANEL_TEXTURE_FILENAMES[i]);

        // Use nearest interpolation to scale resolution for pixel-perfect tiles.
        SDL_CHECK(SDL_SetTextureScaleMode(TILE_TEXTURES[i], SDL_SCALEMODE_PIXELART));
        SDL_CHECK(SDL_SetTextureScaleMode(PANEL_TEXTURES[i], SDL_SCALEMODE_PIXELART));
    }
}


/**
 * Initialize GUI application data relevant to blitting tile particles: colors,
 * pixel formats, and tile window dimensions.
 *
 * This function is idempotent, initializing several times does nothing.
 */
static void init_tile_colors(void)
{
    // If colors have been loaded already, do not reload.
    if (TILE_COLORS[1].a != NO_COLOR.a)
    {
        return;
    }

    // Initialize all colors used by tiles. 
    // Take pixel RGB at (0, 0) as representative of color of whole tile.
    SDL_Point topleft = {.x = 0, .y = 0};

    for (int i = 0; i < NUM_TILE_TYPES; i++)
    {
        SDL_Surface *tile_surface = SDL_CHECK(IMG_Load(TILE_TEXTURE_FILENAMES[i]));
        TILE_COLORS[i] = get_pixel(tile_surface, topleft);
        SDL_DestroySurface(tile_surface);
    }
}


/**
 * Unload all tile textures from memory, destroying them and freeing the array
 * of tile_textures.
 */
static void destroy_textures(void)
{
    // Strictly speaking, it's not an error to destroy NULL, but not good either.
    if (*TILE_TEXTURES == nullptr || *PANEL_TEXTURES == nullptr)
    {
        SDL_Log("\nWARNING: %s:%d\nReason: Attempted to destroy NULL textures!\n", __FILE__, __LINE__);
    }

    for (int i = 0; i < NUM_TILE_TYPES; i++)
    {
        SDL_DestroyTexture(TILE_TEXTURES[i]);
        SDL_DestroyTexture(PANEL_TEXTURES[i]);

        TILE_TEXTURES[i] = nullptr;
        PANEL_TEXTURES[i] = nullptr;
    }
}


/**
 * Draw the given SDL texture on the given app at the given screen coordinates
 *
 * @param app Application to draw texture on.
 * @param texture Loaded texture to draw.
 * @param window_coords x,y screen coordinates to draw texture at.
 */
static void draw_texture(const struct Application *app, SDL_Texture *texture, SDL_FPoint window_coords)
{
    // Setup rectangle to draw texture.
    SDL_FRect dest;
    dest.x = window_coords.x;
    dest.y = window_coords.y;

    // Fill in rectangle dimension data by querying the texture.
    SDL_CHECK(SDL_GetTextureSize(texture, &dest.w, &dest.h));

    // Draw texture, passing in NULL to copy whole texture.
    SDL_CHECK(SDL_RenderTexture(app->renderer, texture, nullptr, &dest));
}


/**
 * Draw a rectangle of the given dimensions and RGBA value to the screen of
 * the given GUI application at the rectangle's (x,y) window coordinates.
 * 
 * @param app Application to draw rectangle on.
 * @param rect Dimensions of rectangle to draw packed in an SDL_FRect.
 * @param color RGBA color of rectangle packed as an SDL_Color.
 * @param do_fill If true, rectangle is filled with color. If false, only
 * outline of rectangle with color is drawn.
 */
static void draw_rectangle(const struct Application *app, SDL_FRect rect, SDL_Color color, bool do_fill)
{
    // Draw a fill rectangle or rectangle outline, depending on parameter.
    SDL_CHECK(SDL_SetRenderDrawColor(app->renderer, color.r, color.g, color.b, color.a));
    bool (*blitter)(SDL_Renderer *, const SDL_FRect *) = do_fill ? &SDL_RenderFillRect : &SDL_RenderRect;
    SDL_CHECK(blitter(app->renderer, &rect));
}


/**
 * Set up a black background on the given application.
 *
 * This background can be used as a base for further blitting.
 *
 * @param app App whose background to set.
 */
static void set_black_background(const struct Application *app)
{
    SDL_CHECK(SDL_SetRenderDrawColor(app->renderer, BLACK.r, BLACK.g, BLACK.b, BLACK.a));
    SDL_CHECK(SDL_RenderClear(app->renderer));
}


/**
 * Draw the tile located at the given sandbox coordinates which lives inside
 * the passed GUI application's owned sandbox to the application's screen.
 * 
 * If the tile located at the given indices is empty, this function does
 * nothing.
 * 
 * @param app GUI application to draw tile on.
 * @param coords Coordinates of some tile located inside the sandbox owned by
 * the passed app.
 */
static void draw_tile(const struct Application *app, struct SandboxPoint coords)
{
    Tile tile = get_tile(app->sandbox, coords);

    if (is_tile_empty(tile))
    {
        return;
    }

    // Compute the screen coordinates that a tile should be blitted at.
    SDL_FPoint window_coords = scale_sandbox_coords(coords);

    // Grab the associated tile texture, apply tile color variation, then blit.
    SDL_Texture *tile_texture = TILE_TEXTURES[get_tile_type(tile)];

    uint8_t color_mod = COLOR_MOD_FACTOR * get_tile_color(tile);
    SDL_Color variant = {
        .r = WHITE.r - color_mod, 
        .g = WHITE.g - color_mod, 
        .b = WHITE.b - color_mod,
        .a = WHITE.a,
    };
    SDL_CHECK(SDL_SetTextureColorMod(tile_texture, variant.r, variant.g, variant.b));
    draw_texture(app, tile_texture, window_coords);
}


/**
 * Draw the target area highlight for the single tile located at the given 
 * sandbox coordinates. 
 * 
 * @param app GUI application to draw a single tile of target area highlight.
 * @param coords Sandbox coordinates of tile to draw highlight for.
 */
static void draw_tile_highlight(const struct Application *app, struct SandboxPoint coords)
{
    SDL_FPoint highlight_coords = scale_sandbox_coords(coords);

    // Do not show highlight ontop of non-empty tiles when placing.
    if (!is_tile_empty(get_tile(app->sandbox, coords)) 
     && app->brush->mode == PLACE)
    {
        return;
    }

    // Draw square of highlight as big as a tile.
    SDL_FRect highlight_rect;
    highlight_rect.x = highlight_coords.x;
    highlight_rect.y = highlight_coords.y;
    highlight_rect.w = TILE_SCALE;
    highlight_rect.h = TILE_SCALE;

    // Show a red outline ontop of tiles about to be deleted, otherwise show
    // color of selected tile. Have highlight be half opaque.
    bool is_delete_mode = app->brush->mode == DELETE;
    SDL_Color selected_color = TILE_COLORS[app->brush->selected_type];
    SDL_Color highlight_color = is_delete_mode ? RED : selected_color;
    highlight_color.a = SDL_ALPHA_OPAQUE / 2;

    draw_rectangle(app, highlight_rect, highlight_color, !is_delete_mode);
}


/**
 * Draw the drawing-area highlight showing tiles around the mouse that are about
 * to be placed/replaced/deleted.
 * 
 * The pixels drawn by this function must be displayed by SDL_RenderPresent()
 * to show to screen.
 * 
 * @param app GUI Application to draw drawing-area highlight for.
 */
static void draw_highlight(const struct Application *app)
{
    // Get target area and draw a single tile highlight over all coordinates.
    int target_area_size = get_target_size(MAX_TARGET_RADIUS);
    struct SandboxPoint target_area[target_area_size + 1];
    get_brush_target_area(app->brush, app->sandbox, target_area);
    
    for (int i = 0; target_area[i].row != -1; i++)
    {
        draw_tile_highlight(app, target_area[i]);
    }
}


/**
 * Draw a passed GUI application's currently owned sandbox, where each tile 
 * represents one pixel onscreen, scaled in size according to TILE_SCALE.
 *
 * SDL_RenderPresent() is NOT called inside this function.
 *
 * @param app App whose owned sandbox will be drawn.
 */
static void draw_sandbox(const struct Application *app)
{
    for (int row = 0; row < app->sandbox->height; row++)
    {
        for (int col = 0; col < app->sandbox->width; col++)
        {
            struct SandboxPoint sandbox_coords = {row, col};
            draw_tile(app, sandbox_coords);
        }
    }
}


/**
 * Render sand-sim UI elements to the given app which display ontop of sandbox
 * simulation render.
 *
 * @param app App to render UI elements to.
 */
static void draw_ui(const struct Application *app)
{
    draw_highlight(app);

    // Draw panel texture and blit to topleft of screen.
    SDL_Texture *panel_texture = PANEL_TEXTURES[app->brush->selected_type];
    SDL_FPoint topleft = {.x = 0, .y = 0};
    draw_texture(app, panel_texture, topleft);
}


/**
 * Update app state in response to mouse button press events.
 *
 * @param app App with state to update.
 * @param event Mouse event containing mouse data to extract.
 * @return AppResult indicating next app state after reacting to event.
 */
static SDL_AppResult do_mouse_button_down(struct Application *app, const SDL_MouseButtonEvent *event)
{
    unsigned char mouse_button = event->button;

    switch (mouse_button)
    {
        case SDL_BUTTON_LEFT:
            app->cursor->is_holding_interact = true;
            return SDL_APP_CONTINUE;
        
        case SDL_BUTTON_MIDDLE:
            app->cursor->is_holding_pan = true;
            return SDL_APP_CONTINUE;
        
        default:
            return SDL_APP_CONTINUE;
    }

    return SDL_APP_CONTINUE;
}


/**
 * Update app state in response to mouse button lift-up event.
 *
 * @param app App with state to update.
 * @param event Mouse event containing mouse data to extract.
 * @return AppResult indicating next app state after reacting to event.
 */
static SDL_AppResult do_mouse_button_up(struct Application *app, const SDL_MouseButtonEvent *event)
{
    unsigned char mouse_button = event->button;

    switch (mouse_button)
    {
        case SDL_BUTTON_LEFT:
            app->cursor->is_holding_interact = false;
            return SDL_APP_CONTINUE;
        
        // Loop through brush placement modes on RMB press.
        case SDL_BUTTON_RIGHT:
            brush_increment_mode(app->brush);
            SDL_CHECK(SDL_SetCursor(app->cursor->icons[app->brush->mode]));
            return SDL_APP_CONTINUE;

        // Do nothing on unhandled mouse press.
        default:
            return SDL_APP_CONTINUE;
    }
}


/**
 * Update app state in response to pressing or scrolling mouse wheel.
 * 
 * @param app App with state to update as a result of mousewheel motion.
 * @param event Mouse wheel event containing data on wheel motion.
 * @return AppResult indicating next app state after reacting to event.
 */
static SDL_AppResult do_mouse_wheel_motion(struct Application *app, const SDL_MouseWheelEvent *event)
{
    float vertical_scroll = event->y;

    // Holding lctrl while scrolling changes brush target size.
    int current_radius = app->brush->target_radius;
    if (app->cursor->is_holding_lctrl)
    {
        app->brush->target_radius = (vertical_scroll > 0) ? current_radius + 1 : current_radius - 1;
        app->brush->target_radius = clamp(app->brush->target_radius, 0, MAX_TARGET_RADIUS);
        return SDL_APP_CONTINUE;
    }

    // Switch type when scrolling mouse.
    // Rollover type depending on scroll direction when result would exceed valid type bounds. 
    enum TileType current_type = app->brush->selected_type;
    enum TileType new_type;
    if (vertical_scroll > 0)
    {
        new_type = current_type >= NUM_TILE_TYPES - 1 ? SAND : current_type + 1;
    }
    else
    {
        new_type = current_type <= SAND ? NUM_TILE_TYPES - 1 : current_type - 1;
    }

    brush_switch_type(app->brush, new_type);
    return SDL_APP_CONTINUE;
}


/**
 * Update app state in response to keyboard key press.
 *
 * @param app App with state to update as a result of keypress.
 * @param event Keyboard event containing data on what key was pressed.
 * @return AppResult indicating next app state after reacting to event.
 */
static SDL_AppResult do_keyboard_press(struct Application *app, const SDL_KeyboardEvent *event)
{
    // Gather information about the key pressed.
    SDL_Keycode keycode = event->key;

    switch (keycode)
    {
        // In the event of keys 0 - 9, switch mouse tile to appropriate type.
        case SDLK_1:
            brush_switch_type(app->brush, SAND);
            return SDL_APP_CONTINUE;

        case SDLK_2:
            brush_switch_type(app->brush, WATER);
            return SDL_APP_CONTINUE;

        case SDLK_3:
            brush_switch_type(app->brush, WOOD);
            return SDL_APP_CONTINUE;

        case SDLK_4:
            brush_switch_type(app->brush, STEAM);
            return SDL_APP_CONTINUE;

        case SDLK_5:
            brush_switch_type(app->brush, FIRE);
            return SDL_APP_CONTINUE;
        
        case SDLK_6:
            brush_switch_type(app->brush, FUEL);
            return SDL_APP_CONTINUE;

        case SDLK_LCTRL:
            app->cursor->is_holding_lctrl = true;
            return SDL_APP_CONTINUE;

        case SDLK_LSHIFT:
            app->cursor->is_holding_lshift = true;
            return SDL_APP_CONTINUE;

        // In the case of pressing ESC, the app will quit.
        case SDLK_ESCAPE:
            return SDL_APP_SUCCESS;

        // In an unhandled keypress, do nothing.
        default:
            return SDL_APP_CONTINUE;
    }
}


/**
 * Update app state in response to keyboard key release.
 *
 * @param app App with state to update as a result of key release.
 * @param event Keyboard event containing data on what key was released.
 * @return AppResult indicating next app state after reacting to event.
 */
static SDL_AppResult do_keyboard_release(struct Application *app, const SDL_KeyboardEvent *event)
{
    // Gather information about the key released.
    SDL_Keycode keycode = event->key;

    switch (keycode)
    {
        case SDLK_LCTRL:
            app->cursor->is_holding_lctrl = false;
            return SDL_APP_CONTINUE;
        
        case SDLK_LSHIFT:
            app->cursor->is_holding_lshift = false;
            return SDL_APP_CONTINUE;

        // In an unhandled key release, do nothing.
        default:
            return SDL_APP_CONTINUE;
    }
}


/**
 * Perform any application updates that occur due to any changes in the window
 * size.
 * 
 * @param app App to mutate due to change in window state.
 * @return AppResult indicating next app state after resizing.
 */
static SDL_AppResult do_window_resize(struct Application *app)
{
    // SDL handles window resizing automatically, and with the logical 
    // renderer size set, will handle resizing content automatically too.
    //
    // Cover window with black to prevent resizing causing ugly stretching 
    // of content at border. 
    set_black_background(app);
    return SDL_APP_CONTINUE;
}


// ----- PUBLIC FUNCTIONS -----


struct Application *create_app(const char *title, struct Sandbox *sandbox)
{
    init_tile_colors();
    struct Application *app = SAFE_MALLOC(sizeof(*app));

    // Initialize window screen dimensions as a scale of the sandbox dimensions.
    app->sandbox = sandbox;
    app->min_window_width = sandbox->width * (int) TILE_SCALE;
    app->min_window_height = sandbox->height * (int) TILE_SCALE;

    uint64_t window_flags = SDL_WINDOW_RESIZABLE;

    // Init all SDL subsystems and library extensions.
    SDL_CHECK(SDL_Init(SDL_INIT_VIDEO));

    app->window = SDL_CHECK(SDL_CreateWindow(title, 
                                             app->min_window_width,
                                             app->min_window_height,
                                             window_flags
                                            ));
    SDL_CHECK(SDL_SetWindowMinimumSize(app->window, app->min_window_width, app->min_window_height));

    // Set a logical drawing area for automatic resolution scaling of rendered contents.
    // (Logical area is big enough to render sandbox at full resolution.)
    // TODO: Handle failure of SetRenderVSync() for platforms which do not support VSync.
    app->renderer = SDL_CHECK(SDL_CreateRenderer(app->window, nullptr));
    SDL_CHECK(SDL_SetRenderVSync(app->renderer, true));
    SDL_CHECK(SDL_SetRenderLogicalPresentation(app->renderer, app->min_window_width, app->min_window_height, SDL_LOGICAL_PRESENTATION_LETTERBOX));

    // Initialize members which track GUI user interaction.
    app->cursor = create_cursor();
    app->brush = create_brush();

    app->event_buffer = create_event_buffer();

    // Enable alpha blending for transparent textures on renderer and allocate
    // all textures.
    SDL_CHECK(SDL_SetRenderDrawBlendMode(app->renderer, SDL_BLENDMODE_BLEND));
    init_textures(app);

    // Start tracking time since app has started.
    app->logical_time = SDL_GetTicks();
    return app;
}


void destroy_app(struct Application *app)
{
    if (app == nullptr)
    {
        return;
    }

    SDL_DestroyWindow(app->window);
    SDL_DestroyRenderer(app->renderer);
    destroy_sandbox(app->sandbox);
    destroy_brush(app->brush);
    destroy_cursor(app->cursor);
    destroy_event_buffer(app->event_buffer);
    free(app);
    destroy_textures();
}


SDL_AppResult app_update(struct Application *app)
{
    if (app == nullptr)
    {
        SDL_Log("\nWARNING: %s:%d\nReason: Attempted to update NULL app!\n", __FILE__, __LINE__);
        return SDL_APP_FAILURE;
    }

    // Step forward once in simulation.
    process_sandbox(app->sandbox);

    // Copy and empty-out event buffer contents for processing.
    struct EventBuffer buffer_copy;
    event_buffer_flush(app->event_buffer, &buffer_copy);

    // Update app to reflect all input events, then update sandbox for inputs.
    // If app signaled to quit, stop early and signal shutdown.
    SDL_AppResult result = SDL_APP_CONTINUE;
    for (int i = 0; i < buffer_copy.size; ++i)
    {
        result = process_input_event(app, &buffer_copy.events[i]);
        if (result == SDL_APP_SUCCESS || result == SDL_APP_FAILURE)
        {
            return result;
        }
    }
    do_input_update(app);
    return result;
}


void app_render(const struct Application *app)
{
    if (app == nullptr)
    {
        SDL_Log("\nWARNING: %s:%d\nReason: Attempted to display NULL app!\n", __FILE__, __LINE__);
        return;
    }

    // Clear canvas, draw sandbox, then draw UI above sandbox.
    set_black_background(app);
    draw_sandbox(app);
    draw_ui(app);

    // Display all rendered graphics.
    SDL_CHECK(SDL_RenderPresent(app->renderer));
}


SDL_AppResult process_input_event(struct Application *app, SDL_Event *event)
{
    switch (event->type)
    {
    // On pressing X-out buttton (or any other termination), signal shutdown.
    case SDL_EVENT_QUIT:
        return SDL_APP_SUCCESS;
    
    // We obtain mouse coordinates in an event, as unlike SDL_GetMouseState(),
    // mouse coordinates captured this way can be auto-scaled to match
    // logical render size, transformed from window space.
    case SDL_EVENT_MOUSE_MOTION:
        // TODO: Move this logic into a do_mouse_motion() function.
        SDL_CHECK(SDL_ConvertEventToRenderCoordinates(app->renderer, event));
        app->cursor->coords = (SDL_FPoint) {.x = event->motion.x, .y = event->motion.y};
        app->brush->coords = scale_screen_coords(app->cursor->coords, app->sandbox);
        return SDL_APP_CONTINUE;

    // Record player holding down mouse button by keeping track of
    // when it is pressed down and up.
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        return do_mouse_button_down(app, &event->button);
    case SDL_EVENT_MOUSE_BUTTON_UP:
        return do_mouse_button_up(app, &event->button);

    // React to scrolling of mouse wheel.
    case SDL_EVENT_MOUSE_WHEEL:
        return do_mouse_wheel_motion(app, &event->wheel);

    // When a key gets pressed/released, perform any keyboard updates.
    case SDL_EVENT_KEY_DOWN:
        return do_keyboard_press(app, &event->key);
    case SDL_EVENT_KEY_UP:
        return do_keyboard_release(app, &event->key);

    case SDL_EVENT_WINDOW_RESIZED:
        return do_window_resize(app);

    default:
        return SDL_APP_CONTINUE;
    }
}


void do_input_update(struct Application *app)
{
    // Interacting places/deletes tiles on the owned sandbox.
    if (app->cursor->is_holding_interact)
    {
        brush_alter_tile(app->brush, app->sandbox);
    }
}
