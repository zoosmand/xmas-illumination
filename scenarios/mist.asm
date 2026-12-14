# Floating Mist: a faint leading wisp and a broad blue-grey crest.
# Keep brightness fixed so that moving one pixel never rescales the whole
# strip. At 64/255, four logical units here round to one transmitted step.
# Even across the loop seam, each channel changes by at most one per frame.
BRIGHTNESS 64
LOOP 0
    # Leading wisp.
    SHIFT 1
    SET_PIXEL 0 0 0 0
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 0 4 4
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 4 4 8
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 4 8 12
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 8 12 16
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 8 12 16
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 4 8 12
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 4 4 8
    SHOW
    WAIT 72

    # Gradual rise into cool white.
    SHIFT 1
    SET_PIXEL 0 4 4 8
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 4 8 12
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 8 12 16
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 8 12 20
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 12 16 24
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 16 20 28
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 16 24 32
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 20 24 36
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 24 28 40
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 24 32 44
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 28 36 48
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 32 40 52
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 36 44 56
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 40 48 60
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 44 52 64
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 44 52 64
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 44 56 68
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 44 56 68
    SHOW
    WAIT 72

    # Fade back through blue-grey to black.
    SHIFT 1
    SET_PIXEL 0 44 56 68
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 44 52 64
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 40 48 60
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 36 44 56
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 32 40 52
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 28 36 48
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 24 32 44
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 24 28 40
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 20 24 36
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 16 24 32
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 16 20 28
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 12 16 24
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 8 12 20
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 8 12 16
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 4 8 12
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 4 4 8
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 0 4 4
    SHOW
    WAIT 72

    SHIFT 1
    SET_PIXEL 0 0 0 0
    SHOW
    WAIT 72
END_LOOP
END
