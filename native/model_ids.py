# SPDX-License-Identifier: GPL-3.0-or-later
"""Public hardware IDs and historical command-line compatibility."""

MODELS = ("Neo", "Neo2", "3000")
MAME_IDS = dict(zip(MODELS, ("asmaneo", "asmaneo2", "asma3k")))


def model_id(value):
    aliases = {"neo": "Neo2", "as3000": "3000", "asneo": "Neo2", "asneo1": "Neo"}
    aliases.update({driver: model for model, driver in MAME_IDS.items()})
    value = aliases.get(value, value)
    if value not in MODELS:
        raise ValueError("Expected model Neo, Neo2 or 3000")
    return value
