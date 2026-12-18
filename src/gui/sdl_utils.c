#include "gui/sdl_utils.h"
#include "utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

#include <SDL3/SDL.h>
#include <spng.h>

#define SPNG_CHECK(spng_code) spng_check_code(spng_code, __FILE__, __LINE__)

// Internal SPNG image loading will only accept RGBA8 format images.
// Below globals constitute an invariant that must represent the same PNG format.
// If they are inconsistent, UB will occur.
static constexpr int SPNG_FORMAT = SPNG_FMT_RGBA8;
static constexpr SDL_PixelFormat SDL_FORMAT = SDL_PIXELFORMAT_RGBA32;
static constexpr int BYTES_PER_PIXEL = 4;

// Maximum allowable resolution size of image loaded by SDL+spng.
static constexpr uint32_t MAX_IMAGE_DIM = 256;
static constexpr uint32_t MAX_IMAGE_SIZE = MAX_IMAGE_DIM * MAX_IMAGE_DIM;

// Maximum memory footprint which spng is permitted to use.
// Allow decoding of 1 additional pixel to take at most another 64 bytes of memory.
static constexpr uint32_t MAX_IMAGE_MEMORY_USAGE = MAX_IMAGE_SIZE * 64;


/**
 * Wrapper for all spng calls which can fail on returning non-zero error code.
 *
 * Not intended to be called on anything other than spng API results.
 *
 * @param spng_code Return value of spng API call, with the exception of `spng_ctx_new()`.
 * @param file The expanded value of __FILE__ when API call is made.
 * @param line The expanded value of __LINE__ when API call is made.
 * @return spng_code as it is passed to this function.
 */
static int spng_check_code(int spng_code, const char *file, int line)
{
    if (spng_code != 0)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "\nSPNG FAILURE: %s:%d\nReason: %s\n",
                     file,
                     line,
                     spng_strerror(spng_code));
        exit(EXIT_FAILURE);
    }
    return spng_code;
}


/**
 * Create and allocate new internal spng context for use by SDL utility functions.
 *
 * This function configures spng context options to handle potentially malicious images.
 * The return value of this function must be freed by `spng_ctx_free()`.
 *
 * @return Initialized spng_ctx for use by spng API calls. Return NULL on failure.
 */
static spng_ctx *create_spng_ctx()
{
    constexpr int spng_flags = 0;
    spng_ctx *ctx = spng_ctx_new(spng_flags);

    // ctx_new() is the only spng API call which fails on NULL.
    if (ctx == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "\nSPNG FAILURE: %s:%d\nReason: %s\n",
                     __FILE__,
                     __LINE__,
                     "Unable to create SPNG context");
        return nullptr;
    }

    // Limit memory footprint of any decoded chunk, and limit cache size.
    // Limit allowed image sizes declared in PNG IDHR.
    SPNG_CHECK(spng_set_chunk_limits(ctx, MAX_IMAGE_MEMORY_USAGE, MAX_IMAGE_MEMORY_USAGE));
    SPNG_CHECK(spng_set_image_limits(ctx, MAX_IMAGE_SIZE, MAX_IMAGE_SIZE));

    return ctx;
}


SDL_Color get_pixel(SDL_Surface *surface, SDL_Point surface_coords)
{
    SDL_Color result;
    SDL_CHECK(SDL_ReadSurfacePixel(surface, 
                                   surface_coords.x, 
                                   surface_coords.y, 
                                   &result.r, 
                                   &result.g, 
                                   &result.b, 
                                   &result.a)
                                  );
    return result;
}


bool is_vsync_enabled(SDL_Renderer *renderer)
{
    int vsync_flags;
    SDL_CHECK(SDL_GetRenderVSync(renderer, &vsync_flags));
    return vsync_flags != SDL_RENDERER_VSYNC_DISABLED;
}


SDL_Surface *load_surface(const char *filename)
{
    if (filename == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
            "\nIO FAILURE: %s:%d\nReason: Attempted to load image file with NULL name.\n",
            __FILE__,
            __LINE__);
        exit(EXIT_FAILURE);
    }

    spng_ctx *ctx = create_spng_ctx();
    FILE *loaded_filestream = fopen(filename, "rb");
    if (loaded_filestream == nullptr)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                    "\nIO FAILURE: %s:%d\nReason: Unable to load image file '%s'\n",
                    __FILE__,
                    __LINE__,
                    filename);
        exit(EXIT_FAILURE);
    }

    // Point spng to input image file and query PNG header.
    SPNG_CHECK(spng_set_png_file(ctx, loaded_filestream));
    struct spng_ihdr image_header;
    SPNG_CHECK(spng_get_ihdr(ctx, &image_header));

    // Check both the image's declared size and its true memory footprint.
    uint32_t declared_image_size = image_header.width * image_header.height;
    if (declared_image_size > MAX_IMAGE_SIZE)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                    "\nSPNG FAILURE: %s:%d\nReason: Image '%s' has header with too large declared size.\n",
                    __FILE__,
                    __LINE__,
                    filename);
        exit(EXIT_FAILURE);
    }

    size_t image_bytesize;
    SPNG_CHECK(spng_decoded_image_size(ctx, SPNG_FORMAT, &image_bytesize));

    if (image_bytesize > MAX_IMAGE_MEMORY_USAGE)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                    "\nSPNG FAILURE: %s:%d\nReason: Image '%s' is too large.\n",
                    __FILE__,
                    __LINE__,
                    filename);
        exit(EXIT_FAILURE);
    }

    // Decode image in 1 shot and store raw image byte data.
    int decode_flags = 0;
    uint8_t *image_data = SAFE_MALLOC(image_bytesize);
    SPNG_CHECK(spng_decode_image(ctx, image_data, image_bytesize, SPNG_FORMAT, decode_flags));

    // Copy raw image byte data into SDL surface.
    // Width and height are of size at most MAX_IMAGE_DIM, which can always be held in an int.
    SDL_Surface *temp_surface = SDL_CHECK(SDL_CreateSurfaceFrom((int) image_header.width,
                                                      (int) image_header.height,
                                                      SDL_FORMAT,
                                                      image_data,
                                                      (int) image_header.width * BYTES_PER_PIXEL));

    // Dupe surface so we can decouple heap allocated pixel data and surface metadata.
    SDL_Surface *surface = SDL_CHECK(SDL_DuplicateSurface(temp_surface));
    SDL_DestroySurface(temp_surface);
    free(image_data);
    fclose(loaded_filestream);
    spng_ctx_free(ctx);

    return surface;
}


SDL_Texture *load_texture(SDL_Renderer *renderer, const char *filename)
{
    // Surface loading logic does error handling on our behalf.
    SDL_Surface *temp_surface = load_surface(filename);
    SDL_Texture *texture = SDL_CHECK(SDL_CreateTextureFromSurface(renderer, temp_surface));
    SDL_CHECK(SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND));
    SDL_DestroySurface(temp_surface);

    return texture;
}


bool sdl_check_bool(bool result, const char *file, int line)
{
    if (!result)
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "\nSDL FAILURE: %s:%d\nReason: %s\n",
                     file,
                     line,
                     SDL_GetError());
        exit(EXIT_FAILURE);
    }
    return result;
}


void *sdl_check_ptr(void *sdl_ptr, const char *file, int line)
{
   if (sdl_ptr == nullptr)
   {
       SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                    "\nSDL FAILURE: %s:%d\nReason: %s\n",
                    file,
                    line,
                    SDL_GetError());
       exit(EXIT_FAILURE);
   }
   return sdl_ptr;
}


const void *sdl_check_ptr_to_const(const void *sdl_ptr, const char *file, int line)
{
   if (sdl_ptr == nullptr)
   {
       SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                    "\nSDL FAILURE: %s:%d\nReason: %s\n",
                    file,
                    line,
                    SDL_GetError());
       exit(EXIT_FAILURE);
   }
   return sdl_ptr;
}
