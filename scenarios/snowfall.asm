# Repeatedly move three cool-white snow points toward higher pixel indices.
BRIGHTNESS 64
LOOP 0
    CLEAR
    SET_PIXEL 0 255 255 255
    SET_PIXEL 5 96 160 255
    SET_PIXEL 11 255 255 255
    SHOW
    WAIT 150

    LOOP 16
        SHIFT 1
        SHOW
        WAIT 150
    END_LOOP
END_LOOP
END
