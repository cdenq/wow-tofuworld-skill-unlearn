# wow-tofuworld-skill-unlearn

AzerothCore module for the Tofu Worldview server (mod-playerbots fork of azerothcore-wotlk, WotLK 3.3.5a). It keeps the skill window's Unlearn button on professions after a relog, lets players abandon Cooking, First Aid, and Fishing, and makes Lockpicking a skill that is trained.

## Why

The 3.3.5a client shows Unlearn for a skill only when its SkillRaceClassInfo row has flag 0x20 and the server sent a non-zero rank step for it. The core's `Player::_LoadSkills` looks up the step with `skillTier->Value[skillStep]` (always the first tier) instead of `Value[i]`, so after every login a profession capped above 75 gets step 0 and its Unlearn button disappears. The stock `CMSG_UNLEARN_SKILL` handler also accepts primary professions only.

## What it does

- `TofuSkillUnlearn.FixLoginSteps`: at login (`PlayerScript` `OnPlayerLogin`), each profession skill (primary, Cooking, First Aid, Fishing) gets the step of the skill tier whose value equals its cap, the step a trainer or tome gives it in the session it is learned.
- `TofuSkillUnlearn.SecondarySkills`: the client's unlearn request for Cooking (185), First Aid (129), and Fishing (356) runs `Player::SetSkill(skill, 0, 0, 0)`, the stock handler's removal: the skill and every spell of its skill line, recipes included. Primary professions are left to the stock handler.
- `TofuSkillUnlearn.TrainLockpicking`: Lockpicking starts at 1 and keeps its trained value, although `AlwaysMaxWeaponSkill = 1` in worldserver.conf makes the core max it when Pick Lock is learned, at each level-up, and at every login. Weapon skills and Defense stay maxed. Random and addclass bots are not changed. This part needs mod-playerbots in the build.
- When mod-forever-journal is in the build (`JournalTofuGoalsProfessions.h`), a player's own unlearning of a profession at 450 or more is reported to it for the achievement Forget Everything I Know.
- The client also needs flag 0x20 on the secondary skills' SkillRaceClassInfo rows; the Tofu client patch carries it.

## Install

1. Clone into the deploy set `WoW Projects\modules` as `mod-tofu-skill-unlearn` (loader `Addmod_tofu_skill_unlearnScripts`) and run Update Source.
2. Copy `mod_tofu_skill_unlearn.conf.dist` to `mod_tofu_skill_unlearn.conf` in `C:\Build\bin\RelWithDebInfo\configs\modules` and set the keys you want to 1.
3. Start the servers. Startup log: `mod-tofu-skill-unlearn: login step fix on|off, secondary skill unlearn on|off, lockpicking training on|off.`

## Configuration

See `conf/mod_tofu_skill_unlearn.conf.dist`. Every key reloads with `.reload config`.
