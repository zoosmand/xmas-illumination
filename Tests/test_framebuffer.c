#include <assert.h>
#include <stdbool.h>
#include "framebuffer.h"
#include "effects.h"

int main(void)
{
    RgbFramebuffer_TypeDef framebuffer;
    RgbColor_TypeDef color;
    RgbColor_TypeDef red = {255U, 0U, 0U};

    RgbFramebuffer_Init(&framebuffer, 3U);
    assert(framebuffer.pixelCount == 3U);
    assert(RgbFramebuffer_SetPixel(&framebuffer, 0U, red));
    assert(RgbFramebuffer_GetPixel(&framebuffer, 0U, &color));
    assert(color.red == 255U && color.green == 0U && color.blue == 0U);
    assert(!RgbFramebuffer_SetPixel(&framebuffer, 3U, red));
    assert(!RgbFramebuffer_GetPixel(&framebuffer, 0U, 0));

    RgbFramebuffer_ApplyBrightness(&framebuffer, 128U);
    assert(framebuffer.pixels[0].red == 128U);

    Effects_Breathe(&framebuffer, red, 64U);
    assert(framebuffer.pixels[0].red == 64U);
    assert(framebuffer.pixels[2].red == 64U);

    Effects_Rainbow(&framebuffer, 0U);
    assert(framebuffer.pixels[0].red != framebuffer.pixels[1].red
           || framebuffer.pixels[0].green != framebuffer.pixels[1].green
           || framebuffer.pixels[0].blue != framebuffer.pixels[1].blue);

    RgbFramebuffer_Clear(&framebuffer);
    assert(framebuffer.pixels[0].red == 0U);
    return 0;
}
