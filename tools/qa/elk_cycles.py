"""Independent cycle model of the Electron contention test program.

It walks the bus cycles of the counting loop in the synthetic Electron OS
image (build_elk_contention_os in tools/build_synthetic_fixtures.py) with the
ULA's timing rules written out again here, and returns the number of loop
passes between two real time clock interrupts for a display mode.
"""

LINE = 128
FIELD = 312 * LINE
FETCH = 80
RTC_TICK = 100 * LINE

LINES = [256, 256, 256, 250, 256, 256, 250]

ROM, RAM, ULA = "rom", "ram", "ula"


def cost(mode, t, kind):
    if kind != RAM:
        return 1
    line, tick = divmod(t % FIELD, LINE)
    if mode < 4 and line < LINES[mode] and tick < FETCH:
        return FETCH - tick + 2
    return 2 + (tick & 1)


def count(mode, fields=4):
    # Bus cycles: INC abs (the assembler picks absolute for $70), BNE taken, then the poll LDA abs, AND #, BEQ taken.
    inc = [ROM, ROM, ROM, RAM, RAM, RAM]
    inc_page = inc
    bne_taken = [ROM, ROM, ROM]
    bne_not = [ROM, ROM]
    poll = [ROM, ROM, ROM, ULA, ROM, ROM]
    beq_taken = [ROM, ROM, ROM]
    beq_not = [ROM, ROM]
    t = 0
    flag_at = RTC_TICK
    flag = False
    results = []
    passes = 0
    seen = 0
    while len(results) < fields:
        for kind in inc:
            t += cost(mode, t, kind)
        passes += 1
        wrap = passes % 256 == 0
        if wrap:
            for kind in bne_not + inc_page:
                t += cost(mode, t, kind)
        else:
            for kind in bne_taken:
                t += cost(mode, t, kind)
        for kind in poll[:4]:
            t += cost(mode, t, kind)
        # The status is read on the fourth cycle, which just finished.
        if not flag and t >= flag_at:
            flag = True
        for kind in poll[4:]:
            t += cost(mode, t, kind)
        if flag:
            results.append(passes)
            for kind in beq_not:
                t += cost(mode, t, kind)
            passes = 0
            flag = False
            flag_at += FIELD
            seen += 1
        else:
            for kind in beq_taken:
                t += cost(mode, t, kind)
    return results[1:]


if __name__ == "__main__":
    for m in range(7):
        print(m, count(m))
