# Flowing rainbow gradient.
#
# Each step shifts the strip one pixel toward higher indices and injects the
# next hue of a 12-step colour wheel (30 degrees per step) at pixel 0. The strip
# therefore shows 16 consecutive hues - a smooth gradient spanning about 1.3
# colour wheels - that flows continuously along the strip. On start the
# gradient wipes in from pixel 0 during the first 16 steps.
#
# Half-way hues use 64 instead of 128: WS2812 output is linear PWM and 128
# already looks almost full-bright, so 64 gives visibly even hue spacing
# (true orange, chartreuse, spring green, azure, violet and rose).
BRIGHTNESS 96
LOOP 0
    SHIFT 1
    SET_PIXEL 0 255 0 0
    SHOW
    WAIT 70

    SHIFT 1
    SET_PIXEL 0 255 64 0
    SHOW
    WAIT 70

    SHIFT 1
    SET_PIXEL 0 255 255 0
    SHOW
    WAIT 70

    SHIFT 1
    SET_PIXEL 0 64 255 0
    SHOW
    WAIT 70

    SHIFT 1
    SET_PIXEL 0 0 255 0
    SHOW
    WAIT 70

    SHIFT 1
    SET_PIXEL 0 0 255 64
    SHOW
    WAIT 70

    SHIFT 1
    SET_PIXEL 0 0 255 255
    SHOW
    WAIT 70

    SHIFT 1
    SET_PIXEL 0 0 64 255
    SHOW
    WAIT 70

    SHIFT 1
    SET_PIXEL 0 0 0 255
    SHOW
    WAIT 70

    SHIFT 1
    SET_PIXEL 0 64 0 255
    SHOW
    WAIT 70

    SHIFT 1
    SET_PIXEL 0 255 0 255
    SHOW
    WAIT 70

    SHIFT 1
    SET_PIXEL 0 255 0 64
    SHOW
    WAIT 70
END_LOOP
END
