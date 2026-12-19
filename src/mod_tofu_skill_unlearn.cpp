// wow-tofuworld-skill-unlearn: keeps the skill window's Unlearn button on professions after a relog, and lets players abandon Cooking, First Aid, and Fishing.
//
// The 3.3.5a client shows Unlearn for a skill only when its SkillRaceClassInfo row has flag 0x20 and the server sent a non-zero rank step for it (Wow.exe GetSkillLineInfo).
// The core's Player::_LoadSkills computes that step with SkillTiers Value[skillStep] instead of Value[i], so after every login a profession whose cap is above 75 gets step 0 and loses its Unlearn button.
// FixLoginSteps recomputes the step of each profession skill at login the way the core meant to. SecondarySkills handles CMSG_UNLEARN_SKILL for Cooking, First Aid, and Fishing, which the stock handler ignores (primary professions only).
// The client also needs flag 0x20 on the secondary skills' SkillRaceClassInfo rows (Tofu client patch-z, internal repo client-patches step 1g).

#include "Config.h"
#include "DBCStores.h"
#include "Log.h"
#include "Opcodes.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "SharedDefines.h"
#include "SpellMgr.h"
#include "WorldPacket.h"
#include "WorldSession.h"

namespace
{
    bool sFixLoginSteps = false;
    bool sSecondarySkills = false;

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
    tofu_skill_unlearn_player() : PlayerScript("tofu_skill_unlearn_player", { PLAYERHOOK_ON_LOGIN }) { }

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
};

class tofu_skill_unlearn_server : public ServerScript
{
public:
    tofu_skill_unlearn_server() : ServerScript("tofu_skill_unlearn_server", { SERVERHOOK_CAN_PACKET_RECEIVE }) { }

    // Runs in WorldSession::Update right before the opcode handler, with the player in the world (STATUS_LOGGEDIN).
    bool CanPacketReceive(WorldSession* session, WorldPacket const& packet) override
    {
        if (!sSecondarySkills || packet.GetOpcode() != CMSG_UNLEARN_SKILL || packet.size() < sizeof(uint32))
            return true;

        uint32 const skillId = packet.read<uint32>(0);
        if (!IsSecondarySkill(skillId))
            return true; // primary professions: the stock handler

        Player* player = session ? session->GetPlayer() : nullptr;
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

        LOG_INFO("module", "mod-tofu-skill-unlearn: login step fix {}, secondary skill unlearn {}.", sFixLoginSteps ? "on" : "off", sSecondarySkills ? "on" : "off");
    }
};

void AddSC_mod_tofu_skill_unlearn()
{
    new tofu_skill_unlearn_player();
    new tofu_skill_unlearn_server();
    new tofu_skill_unlearn_world();
}
