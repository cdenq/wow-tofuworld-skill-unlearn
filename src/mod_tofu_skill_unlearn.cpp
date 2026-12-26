// wow-tofuworld-skill-unlearn: keeps the skill window's Unlearn button on professions after a relog, lets players abandon Cooking, First Aid, and Fishing, and makes Lockpicking a skill that is trained. It also tells mod-forever-journal when a player gives up a profession at 450 or more, for the achievement Forget Everything I Know.
//
// The 3.3.5a client shows Unlearn for a skill only when its SkillRaceClassInfo row has flag 0x20 and the server sent a non-zero rank step for it (Wow.exe GetSkillLineInfo).
// The core's Player::_LoadSkills computes that step with SkillTiers Value[skillStep] instead of Value[i], so after every login a profession whose cap is above 75 gets step 0 and loses its Unlearn button.
// FixLoginSteps recomputes the step of each profession skill at login the way the core meant to. SecondarySkills handles CMSG_UNLEARN_SKILL for Cooking, First Aid, and Fishing, which the stock handler ignores (primary professions only).
// The client also needs flag 0x20 on the secondary skills' SkillRaceClassInfo rows (Tofu client patch-z, internal repo client-patches step 1j).
// TrainLockpicking undoes what AlwaysMaxWeaponSkill = 1 does to Lockpicking: the core maxes every skill that is not a profession or riding when it is learned and at each level-up, and Lockpicking also at every login, because loading Pick Lock runs LearnDefaultSkill again.

#include "Config.h"
#include "DBCStores.h"
#include "Log.h"
#include "Opcodes.h"
#include "Player.h"
#include "PlayerbotAIConfig.h"
#include "ScriptMgr.h"
#include "SharedDefines.h"
#include "SpellMgr.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>

// Mod-forever-journal's achievement for giving up a profession at 450; without that module, or with an older one, nothing is reported.
#if __has_include("JournalTofuGoalsProfessions.h")
#include "JournalTofuGoalsProfessions.h"
#define TOFU_HAS_JOURNAL_PROFESSIONS
#endif

namespace
{
    bool sFixLoginSteps = false;
    bool sSecondarySkills = false;
    bool sTrainLockpicking = false;

    // The Lockpicking value from before a level-up. Player::GiveLevel calls OnPlayerCanGiveLevel first and OnPlayerLevelChanged last, on one thread, so one slot per map thread is enough.
    struct PendingLockpicking
    {
        ObjectGuid guid;
        uint16 value = 0;
    };
    thread_local PendingLockpicking tPending;

#ifdef TOFU_HAS_JOURNAL_PROFESSIONS
    // The profession at 450 or more that a player's CMSG_UNLEARN_SKILL is about to remove. Player::SetSkill runs in the same packet's handling, on the same thread. A GM's or a bot's removal sends no packet, so it is not reported.
    struct PendingUnlearn
    {
        ObjectGuid guid;
        uint32 skillId = 0;
    };
    thread_local PendingUnlearn tUnlearn;
#endif

    // Characters on the random-bot and addclass accounts are left alone: playerbots sets their Lockpicking itself.
    bool TrainsLockpicking(Player const* player)
    {
        return sTrainLockpicking && player && player->GetSession() && !sPlayerbotAIConfig.IsInRandomAccountList(player->GetSession()->GetAccountId());
    }

    bool IsSecondarySkill(uint32 skillId)
    {
        return skillId == SKILL_COOKING || skillId == SKILL_FIRST_AID || skillId == SKILL_FISHING;
    }

    // Rank step the core means to send: the 1-based index of the skill tier whose value equals the skill's cap, or 0 when none does.
    uint16 ExpectedStep(Player const* player, uint32 skillId, uint16 maxValue)
    {
        SkillRaceClassInfoEntry const* rcEntry = GetSkillRaceClassInfo(skillId, player->getRace(), player->getClass());
        if (!rcEntry)
            return 0;

        SkillTiersEntry const* tier = sSkillTiersStore.LookupEntry(rcEntry->SkillTierID);
        if (!tier)
            return 0;

        for (uint32 i = 0; i < MAX_SKILL_STEP; ++i)
            if (tier->Value[i] == maxValue)
                return uint16(i + 1);

        return 0;
    }
}

class tofu_skill_unlearn_player : public PlayerScript
{
public:
    tofu_skill_unlearn_player() : PlayerScript("tofu_skill_unlearn_player", { PLAYERHOOK_ON_LOGIN, PLAYERHOOK_ON_SET_SKILL, PLAYERHOOK_ON_CAN_GIVE_LEVEL, PLAYERHOOK_ON_LEVEL_CHANGED }) { }

    void OnPlayerLogin(Player* player) override
    {
        if (!sFixLoginSteps || !player)
            return;

        for (uint32 i = 0; i < PLAYER_MAX_SKILLS; ++i)
        {
            uint32 const info = player->GetUInt32Value(PLAYER_SKILL_INDEX(i));
            uint32 const skillId = PAIR32_LOPART(info);
            if (!skillId || !IsProfessionSkill(skillId))
                continue;

            uint16 const step = PAIR32_HIPART(info);
            uint16 const maxValue = SKILL_MAX(player->GetUInt32Value(PLAYER_SKILL_VALUE_INDEX(i)));
            uint16 const expected = ExpectedStep(player, skillId, maxValue);
            if (expected && expected != step)
                player->SetUInt32Value(PLAYER_SKILL_INDEX(i), MAKE_PAIR32(skillId, expected));
        }
    }

    // Runs at the end of Player::SetSkill. Undoes the core's maxing when Pick Lock is learned (no skill before: value 0) and while the character loads (not in the world yet). In the world, a character who has the skill can still be raised, for example by .setskill.
    void OnPlayerSetSkill(Player* player, uint32 skillId, uint32 value, uint32 max, uint32 step, uint32 newValue) override
    {
#ifdef TOFU_HAS_JOURNAL_PROFESSIONS
        if (tUnlearn.skillId == skillId && tUnlearn.guid == player->GetGUID() && !newValue)
        {
            tUnlearn = PendingUnlearn();
            Journal::ProfessionGoals::OnProfessionUnlearned(player, skillId);
        }
#endif

        if (skillId != SKILL_LOCKPICKING || !TrainsLockpicking(player) || (value && player->IsInWorld()))
            return;

        uint32 const wanted = std::max<uint32>(value, 1);
        if (newValue > wanted) // false in the nested call below, so it does not repeat
            player->SetSkill(SKILL_LOCKPICKING, uint16(step), uint16(wanted), uint16(max));
    }

    bool OnPlayerCanGiveLevel(Player* player, uint8 /*newLevel*/) override
    {
        tPending = PendingLockpicking();
        if (TrainsLockpicking(player) && player->HasSkill(SKILL_LOCKPICKING))
        {
            tPending.guid = player->GetGUID();
            tPending.value = player->GetPureSkillValue(SKILL_LOCKPICKING);
        }

        return true;
    }

    void OnPlayerLevelChanged(Player* player, uint8 /*oldLevel*/) override
    {
        if (!player || !tPending.value || tPending.guid != player->GetGUID())
            return;

        uint16 const max = player->GetPureMaxSkillValue(SKILL_LOCKPICKING);
        uint16 const wanted = std::min(tPending.value, max);
        tPending = PendingLockpicking();
        if (wanted && player->GetPureSkillValue(SKILL_LOCKPICKING) != wanted)
            player->SetSkill(SKILL_LOCKPICKING, player->GetSkillStep(SKILL_LOCKPICKING), wanted, max);
    }
};

class tofu_skill_unlearn_server : public ServerScript
{
public:
    tofu_skill_unlearn_server() : ServerScript("tofu_skill_unlearn_server", { SERVERHOOK_CAN_PACKET_RECEIVE }) { }

    // Runs in WorldSession::Update right before the opcode handler, with the player in the world (STATUS_LOGGEDIN).
    bool CanPacketReceive(WorldSession* session, WorldPacket const& packet) override
    {
        if (packet.GetOpcode() != CMSG_UNLEARN_SKILL || packet.size() < sizeof(uint32))
            return true;

        uint32 const skillId = packet.read<uint32>(0);
        Player* player = session ? session->GetPlayer() : nullptr;
#ifdef TOFU_HAS_JOURNAL_PROFESSIONS
        tUnlearn = PendingUnlearn();
        if (player && player->IsInWorld() && IsProfessionSkill(skillId) && player->GetPureSkillValue(skillId) >= Journal::ProfessionGoals::UNLEARN_AT)
        {
            tUnlearn.guid = player->GetGUID();
            tUnlearn.skillId = skillId;
        }
#endif

        if (!sSecondarySkills || !IsSecondarySkill(skillId))
            return true; // primary professions: the stock handler

        if (!player || !player->IsInWorld() || !player->HasSkill(skillId))
            return false;

        player->SetSkill(skillId, 0, 0, 0); // same removal as the stock handler: the skill and every spell of its skill line
        if (skillId == SKILL_FISHING)
            player->removeSpell(43308, SPEC_MASK_ALL, false); // Find Fish (Weather-Beaten Journal) goes with Fishing; nothing happens when the skill line removal already took it
        LOG_INFO("module", "mod-tofu-skill-unlearn: {} (guid {}) unlearned skill {}.", player->GetName(), player->GetGUID().GetCounter(), skillId);
        return false;
    }
};

class tofu_skill_unlearn_world : public WorldScript
{
public:
    tofu_skill_unlearn_world() : WorldScript("tofu_skill_unlearn_world", { WORLDHOOK_ON_AFTER_CONFIG_LOAD }) { }

    void OnAfterConfigLoad(bool /*reload*/) override
    {
        sFixLoginSteps = sConfigMgr->GetOption<bool>("TofuSkillUnlearn.FixLoginSteps", false);
        sSecondarySkills = sConfigMgr->GetOption<bool>("TofuSkillUnlearn.SecondarySkills", false);
        sTrainLockpicking = sConfigMgr->GetOption<bool>("TofuSkillUnlearn.TrainLockpicking", false);

        LOG_INFO("module", "mod-tofu-skill-unlearn: login step fix {}, secondary skill unlearn {}, lockpicking training {}.", sFixLoginSteps ? "on" : "off", sSecondarySkills ? "on" : "off", sTrainLockpicking ? "on" : "off");
    }
};

void AddSC_mod_tofu_skill_unlearn()
{
    new tofu_skill_unlearn_player();
    new tofu_skill_unlearn_server();
    new tofu_skill_unlearn_world();
}
