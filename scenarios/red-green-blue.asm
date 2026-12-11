# Simple repeating red, green, blue Christmas scenario.
# Brightness 64/255 keeps the strip comfortably dim for bench testing.
BRIGHTNESS 64
# Start from an explicitly cleared working framebuffer.
CLEAR
LOOP 0
    FILL 255 0 0
    SHOW
    WAIT 1000

    FILL 0 255 0
    SHOW
    WAIT 1000

    FILL 0 0 255
    SHOW
    WAIT 1000
END_LOOP
END
