"""Case preset names for the card builder and the installer.

The names and aliases must match src/frontend/bbc_case.c; test_case_presets
compares them against that file.
"""

PRESETS = ("none", "retroflag", "retroflag-gpi", "geekworm-xc1", "argon-one",
           "pi5", "fan", "custom")

ALIASES = {
    "megapi": "retroflag", "nespi": "retroflag", "nespi+": "retroflag",
    "nespi4": "retroflag", "superpi": "retroflag", "gpi": "retroflag-gpi",
    "naspi": "geekworm-xc1", "x-c1": "geekworm-xc1", "xc1": "geekworm-xc1",
    "argon": "argon-one",
}

# The power-hold pins a case needs high before the kernel starts, as
# `gpio=N=op,dh` lines in config.txt. The firmware drives them from the
# first moment, so a case that cuts power without a latch does not do so while
# the kernel loads. Must match the hold pin in src/frontend/bbc_case.c.
BOOT_HOLD = {"retroflag": 4, "retroflag-gpi": 27, "geekworm-xc1": 17}

# `custom` takes its pins from acorn.ini keys, which a card build cannot set.
CARD_PRESETS = tuple(p for p in PRESETS if p != "custom")


def canonical(name: str) -> str:
    """The preset a name or alias stands for, or ValueError."""
    key = name.strip().lower()
    key = ALIASES.get(key, key)
    if key not in CARD_PRESETS:
        raise ValueError("case must be one of " + ", ".join(CARD_PRESETS))
    return key
