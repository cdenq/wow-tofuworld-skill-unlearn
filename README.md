# mod-tofu-skill-unlearn

Fixes the Unlearn button in the skills window, which disappears from professions (trade skills) after every login and never appears for Cooking, First Aid, and Fishing.

<!-- screenshot: The Unlearn button on Fishing in the skills window (docs/mod-tofu-skill-unlearn.png) -->

- Restores the button at login by sending the rank step the core computes wrongly.
- Lets players unlearn Cooking, First Aid, and Fishing.
- Optionally makes Lockpicking rise by use when `AlwaysMaxWeaponSkill = 1` would max it.

## Install

Clone into `modules/` of your AzerothCore source, re-run CMake, and rebuild. Copy `conf/mod_tofu_skill_unlearn.conf.dist` to `mod_tofu_skill_unlearn.conf`; every option is off by default.

Requires mod-playerbots, and a client patch that sets flag 0x20 on the Cooking, First Aid, and Fishing rows of `SkillRaceClassInfo.dbc` (not included).

MIT License. Part of [Tofu Worldview](https://github.com/Tofu-Worldview-AzerothCore).
