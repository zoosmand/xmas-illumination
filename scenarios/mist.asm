# Slow floating mist.
#
# Every frame shifts the retained strip image toward higher pixel indices and
# injects one new cool white/blue-grey sample at pixel 0. Broad, asymmetric
# intensity peaks form overlapping wisps instead of a single chase point. The
# samples continue moving across the strip while global brightness rises from
# 12/255 to 64/255 and falls again over a roughly six-second cycle.
#
# The brightest logical sample is deliberately modest, and global brightness
# further limits the transmitted level. WAIT 180 plus the SHOW completion
# barrier gives slow, continuous movement without blocking the main loop.
LOOP 0
    BRIGHTNESS 12
    SHIFT 1
    SET_PIXEL 0 0 0 0
    SHOW
    WAIT 180

    BRIGHTNESS 14
    SHIFT 1
    SET_PIXEL 0 6 9 14
    SHOW
    WAIT 180

    BRIGHTNESS 16
    SHIFT 1
    SET_PIXEL 0 14 20 30
    SHOW
    WAIT 180

    BRIGHTNESS 18
    SHIFT 1
    SET_PIXEL 0 28 38 52
    SHOW
    WAIT 180

    BRIGHTNESS 20
    SHIFT 1
    SET_PIXEL 0 50 64 82
    SHOW
    WAIT 180

    BRIGHTNESS 22
    SHIFT 1
    SET_PIXEL 0 76 92 116
    SHOW
    WAIT 180

    BRIGHTNESS 24
    SHIFT 1
    SET_PIXEL 0 110 128 152
    SHOW
    WAIT 180

    BRIGHTNESS 28
    SHIFT 1
    SET_PIXEL 0 76 92 116
    SHOW
    WAIT 180

    BRIGHTNESS 32
    SHIFT 1
    SET_PIXEL 0 50 64 82
    SHOW
    WAIT 180

    BRIGHTNESS 36
    SHIFT 1
    SET_PIXEL 0 28 38 52
    SHOW
    WAIT 180

    BRIGHTNESS 40
    SHIFT 1
    SET_PIXEL 0 14 20 30
    SHOW
    WAIT 180

    BRIGHTNESS 44
    SHIFT 1
    SET_PIXEL 0 6 9 14
    SHOW
    WAIT 180

    BRIGHTNESS 48
    SHIFT 1
    SET_PIXEL 0 0 0 0
    SHOW
    WAIT 180

    BRIGHTNESS 52
    SHIFT 1
    SET_PIXEL 0 4 7 12
    SHOW
    WAIT 180

    BRIGHTNESS 56
    SHIFT 1
    SET_PIXEL 0 12 18 28
    SHOW
    WAIT 180

    BRIGHTNESS 60
    SHIFT 1
    SET_PIXEL 0 26 36 50
    SHOW
    WAIT 180

    BRIGHTNESS 64
    SHIFT 1
    SET_PIXEL 0 48 62 80
    SHOW
    WAIT 180

    BRIGHTNESS 60
    SHIFT 1
    SET_PIXEL 0 72 90 112
    SHOW
    WAIT 180

    BRIGHTNESS 56
    SHIFT 1
    SET_PIXEL 0 96 116 140
    SHOW
    WAIT 180

    BRIGHTNESS 52
    SHIFT 1
    SET_PIXEL 0 72 90 112
    SHOW
    WAIT 180

    BRIGHTNESS 48
    SHIFT 1
    SET_PIXEL 0 48 62 80
    SHOW
    WAIT 180

    BRIGHTNESS 44
    SHIFT 1
    SET_PIXEL 0 26 36 50
    SHOW
    WAIT 180

    BRIGHTNESS 40
    SHIFT 1
    SET_PIXEL 0 12 18 28
    SHOW
    WAIT 180

    BRIGHTNESS 36
    SHIFT 1
    SET_PIXEL 0 4 7 12
    SHOW
    WAIT 180

    BRIGHTNESS 32
    SHIFT 1
    SET_PIXEL 0 0 0 0
    SHOW
    WAIT 180

    BRIGHTNESS 28
    SHIFT 1
    SET_PIXEL 0 2 4 8
    SHOW
    WAIT 180

    BRIGHTNESS 24
    SHIFT 1
    SET_PIXEL 0 8 12 20
    SHOW
    WAIT 180

    BRIGHTNESS 22
    SHIFT 1
    SET_PIXEL 0 20 28 42
    SHOW
    WAIT 180

    BRIGHTNESS 20
    SHIFT 1
    SET_PIXEL 0 38 50 68
    SHOW
    WAIT 180

    BRIGHTNESS 18
    SHIFT 1
    SET_PIXEL 0 60 74 94
    SHOW
    WAIT 180

    BRIGHTNESS 16
    SHIFT 1
    SET_PIXEL 0 38 50 68
    SHOW
    WAIT 180

    BRIGHTNESS 14
    SHIFT 1
    SET_PIXEL 0 14 20 30
    SHOW
    WAIT 180
END_LOOP
END
