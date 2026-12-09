/* $Id: damage_impl.cpp,v 1.1.2.6 2009/11/08 17:46:27 rufina Exp $
 * 
 * ruffina, 2004
 */
#include "damage_impl.h"
#include "damageflags.h"

#include "logstream.h"
#include "inflectedstring.h"

#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"

#include "affect.h"
#include "affecthandler.h"
#include "skillreference.h"
#include "skillmanager.h"
#include "skillcommand.h"
#include "wearlocation.h"
#include "spell.h"
#include "skillgroup.h"
#include "npcharacter.h"
#include "configurable.h"
#include "multiinflectedstring.h"
#include "merc.h"
#include "def.h"
#include "l10n.h"

#include <map>

GSN(resistance);
GSN(mental_knife);
GSN(dragons_breath);
GSN(shield_block);
GSN(backstab);
GSN(dual_backstab);
GSN(circle);
GSN(ambush);
GSN(assassinate);
GSN(iaido);
GSN(lunge);
WEARLOC(shield);
GROUP(draconian);

/*-----------------------------------------------------------------------------
 * Self Damage
 *---------------------------------------------------------------------------*/
SelfDamage::SelfDamage( Character *ch, int dam_type, int dam ) : Damage( ch, ch, dam_type, dam )
{
}

void SelfDamage::calcDamage( )
{
    protectRazer( );
}
    
/*-----------------------------------------------------------------------------
 * Raw Damage
 *---------------------------------------------------------------------------*/
RawDamage::RawDamage( Character *ch, Character *victim, int dam_type, int dam, const DLString &deathReason )
    : Damage( ch, victim, dam_type, dam )
{
    this->deathReason = deathReason;
}

void RawDamage::message( )
{
    if( ch == victim ) {
        msgRoom( _("%2$^C1\6себя"), dam, ch );
        msgChar( _("Ты\5себя"), dam );
        return;
    }

    if ( dam == 0 ) {
       msgRoom( "%2$^C1\6%3$C2", dam, ch, victim);
       msgChar( _("Ты\5%3$C2"), dam, ch, victim);
    }
    else {
        msgRoom( "%2$^C1\6%3$C4", dam, ch, victim );
        msgChar( _("Ты\5%3$C4"), dam, ch, victim );
    }

    msgVict( _("%2$^C1\6тебя"), dam, ch );
}

bool RawDamage::canDamage( )
{
    return true;
}

/*-----------------------------------------------------------------------------
 * SkillDamage 
 *----------------------------------------------------------------------------*/
SkillDamage::SkillDamage( Character *ch, Character *victim, 
                          int sn, int dam_type, int dam, bitstring_t dam_flag )
            : Damage( ch, victim, dam_type, dam, dam_flag )
{
    this->sn = sn;
    this->deathReason = skillManager->find(sn)->getName();
}

SkillDamage::SkillDamage( Affect *paf, Character *victim, int sn, int dam_type, int dam, bitstring_t dam_flag )
            : Damage( paf, victim, dam_type, dam, dam_flag )
{
    this->sn = sn;
    this->deathReason = skillManager->find(sn)->getName();
}

bool SkillDamage::canDamage( )
{
    // Read before Damage::canDamage: adjustFighting starts the fight right there.
    bool opener = !paf && ch && ch != victim && victim->fighting == 0;

    if (!Damage::canDamage( ))
        return false;

    if (opener && iaidoDraws( ))
        return false;

    return !shieldBlocks( );
}

/*
 * A contact skill aimed at a samurai outside a fight, landed or missed, gets the
 * same draw from the scabbard as the first landed blow of an engagement
 * (UndefinedOneHit::canDamage, Fenia skillcommand/iaido/apply). True cancels it.
 */
bool SkillDamage::iaidoDraws( )
{
    static const char *contact[] = { "dirt kicking", "bash", "trip", "kick", "crush", "tail", 0 };
    Skill *skill = skillManager->find( sn );

    if (!skill)
        return false;

    for (int i = 0; contact[i]; i++)
        if (skill->getName( ) == contact[i])
            return gsn_iaido->getCommand( )->apply( ch, victim, 0 );

    return false;
}

/*
 * A raised shield has a small chance to take a spell, breath or combat skill
 * hit in full. The chance, messages and the wear on the shield live in Fenia,
 * skillcommand/shield block/run; a negative level there means "not a melee
 * blow, worth -level damage". Damage over time, self-inflicted damage, blows
 * from behind, the fencer's lunge and damage a shield cannot stop never ask.
 */
bool SkillDamage::shieldBlocks( )
{
    if (paf || !ch || ch == victim || dam <= 0)
        return false;

    if (!wear_shield->find( victim ))
        return false;

    switch (dam_type) {
    case DAM_BASH: case DAM_PIERCE: case DAM_SLASH:
    case DAM_FIRE: case DAM_COLD: case DAM_LIGHTNING: case DAM_ACID:
    case DAM_ENERGY: case DAM_LIGHT:
        break;
    default:
        return false;
    }

    // Blows from behind, and the fencer's lunge, a thrust past the rim.
    if (sn == gsn_backstab || sn == gsn_dual_backstab || sn == gsn_circle
        || sn == gsn_ambush || sn == gsn_assassinate || sn == gsn_lunge)
        return false;

    return gsn_shield_block->getCommand( )->apply( ch, victim, -dam );
}

int SkillDamage::msgNoSpamBit( )
{
    return CONFIG_SKILLSPAM;
}

/*-----------------------------------------------------------------------------
 * Trilingual skill damage nouns (Trello 2594)
 *
 * A skill's damage noun (dammsg, e.g. "струя кислоты") is stored RU-only as an
 * XMLInflectedString. The en/ua forms live in config/fight/skill_dammsg.json,
 * keyed by the RU fullForm; a skill with no entry falls back to RU. Same engine
 * (MultiInflectedString) as the attack_table nouns in onehit_undef.cpp.
 *----------------------------------------------------------------------------*/
static std::map<DLString, std::pair<DLString, DLString> > skillDammsg;

CONFIGURABLE_LOADED(fight, skill_dammsg)
{
    skillDammsg.clear();
    Json::Value::Members keys = value.getMemberNames();
    for (Json::Value::Members::const_iterator k = keys.begin(); k != keys.end(); k++) {
        const Json::Value &v = value[*k];
        skillDammsg[DLString(k->c_str())] = std::make_pair(
            DLString(v["en"].asString().c_str()), DLString(v["ua"].asString().c_str()));
    }
}

/*-----------------------------------------------------------------------------
 * Trilingual damage-class nouns (Trello AXqNSTVz)
 *
 * damage_table (damageflags.conf) keeps the RU inflected noun byte-identical;
 * the en/ua nominative forms live in config/fight/damage_nouns.json, indexed
 * 1:1 with the enumeration. The spell immune/resist lines in magic.cpp route
 * the noun through damage_noun() so a non-RU viewer sees the damage type in
 * their own language instead of the Russian fallback.
 *----------------------------------------------------------------------------*/
struct DamageNounRow {
    DLString en, ua;
    void fromJson(const Json::Value &v)
    {
        en = v["en"].asString();
        ua = v["ua"].asString();
    }
};
static json_vector<DamageNounRow> damageNouns;

CONFIGURABLE_LOADED(fight, damage_nouns)
{
    damageNouns.fromJson(value);
}

DLString damage_noun(int dam_type, lang_t lang)
{
    if (dam_type >= 0 && dam_type < (int)damageNouns.size()) {
        if (lang == LANG_EN && !damageNouns[dam_type].en.empty())
            return damageNouns[dam_type].en;
        if (lang == LANG_UA && !damageNouns[dam_type].ua.empty())
            return damageNouns[dam_type].ua;
    }

    // RU, or a missing translation: fall back to the inflected RU noun.
    return damage_table.message(dam_type);
}

/*-----------------------------------------------------------------------------
 * Combat spell-proc values (gear advisor)
 *
 * A combat proc's value is expected damage. A clean damage nuke gets it from its
 * <tier> automatically (spell_proc_tier_value, feniaskillaction.cpp) discounted by
 * _save_factor; ga_score multiplies by proc chance, cast count, an item-level scale
 * and _global to replace the flat +50 those items used to get. Only spells whose
 * worth does NOT follow their tier carry an explicit value in the "overrides" map
 * of config/fight/spell_combat_value.json: %HP or HP-of-wearer damage, multi-hit,
 * DoT, align-gated anti-evil (the scorer is blind to the wearer's alignment), and
 * tierless effect/buff/heal spells. spell_combat_value() returns the override or 0.
 * An override is priced at _level_ref; the model scales it to the item level along
 * the spell's own tier curve, or linearly for a tierless spell (item_override_level_scale).
 * _global maps expected damage to gear-score currency, _level_ref is the reference
 * item level, _save_factor is the damage kept after an average save (derived values
 * only). COMBAT_PROC_SCORING.md.
 *----------------------------------------------------------------------------*/
static std::map<DLString, double> spellCombatValue;   // per-spell override, expected combat value at _level_ref
static double spellComboGlobal        = 1.0;
static double spellComboLevelRef      = 50.0;
static double spellComboSaveFactor    = 0.75;
static double spellComboHitValue      = 55.0;   // expected damage of one extra melee swing at _level_ref (rider-inclusive)
static double spellComboRoundAttacks  = 4.0;    // swings in one multi_hit (a whole extra round)

CONFIGURABLE_LOADED(fight, spell_combat_value)
{
    spellCombatValue.clear();
    spellComboGlobal       = 1.0;
    spellComboLevelRef     = 50.0;
    spellComboSaveFactor   = 0.75;
    spellComboHitValue     = 55.0;
    spellComboRoundAttacks = 4.0;

    for (auto i = value.begin(); i != value.end(); ++i) {
        DLString key = i.key().asString();
        if (key.empty())
            continue;

        if (key == "_global")        { spellComboGlobal       = (*i).asDouble(); continue; }
        if (key == "_level_ref")     { spellComboLevelRef     = (*i).asDouble(); continue; }
        if (key == "_save_factor")   { spellComboSaveFactor   = (*i).asDouble(); continue; }
        if (key == "_hit_value")     { spellComboHitValue     = (*i).asDouble(); continue; }
        if (key == "_round_attacks") { spellComboRoundAttacks = (*i).asDouble(); continue; }

        // The "overrides" object carries explicit per-spell values for spells
        // whose real combat worth does not follow their <tier>: %HP spells,
        // multi-hit/DoT damage, and tierless effect/buff/heal spells. Clean
        // damage nukes carry NO entry -- the scorer derives them from tier.
        // Any other top-level key (a "_doc" string, comments) is ignored.
        if (key == "overrides" && (*i).isObject()) {
            for (auto o = (*i).begin(); o != (*i).end(); ++o) {
                DLString sp = o.key().asString();
                if (!sp.empty())
                    spellCombatValue[sp] = (*o).asDouble();
            }
        }
    }

    // Never divide by zero when scaling by item level.
    if (spellComboLevelRef <= 0)
        spellComboLevelRef = 50.0;
}

double spell_combat_value(const DLString &spell)
{
    std::map<DLString, double>::const_iterator i = spellCombatValue.find(spell);
    return i == spellCombatValue.end() ? 0.0 : i->second;
}

double spell_combat_global()        { return spellComboGlobal; }
double spell_combat_level_ref()     { return spellComboLevelRef; }
double spell_combat_save_factor()   { return spellComboSaveFactor; }
double spell_combat_hit_value()     { return spellComboHitValue; }
double spell_combat_round_attacks() { return spellComboRoundAttacks; }

void SkillDamage::message( )
{
    const InflectedString &dammsg = skillManager->find(sn)->getDammsg( );

    DLString en, ua;
    std::map<DLString, std::pair<DLString, DLString> >::const_iterator i = skillDammsg.find(dammsg.getFullForm());
    if (i != skillDammsg.end()) {
        en = i->second.first;
        ua = i->second.second;
    }
    MultiInflectedString attack(dammsg.getFullForm(), en, ua, dammsg.getMultiGender());

    if (immune) {
        if (ch == victim) {
            msgRoom(_("%2$^O1 %3$C2 бессил%2$Gьно|ен|ьна|ьны против %3$P4 сам%3$Gого|ого|ой|их"), dam, &attack, ch);
            msgChar(_("Тебе повезло, у тебя иммунитет к этому"), dam);
        }
        else {
            msgRoom(_("%2$^O1 %3$C2 бессил%2$Gьно|ен|ьна|ьны против %4$C2"), dam, &attack, ch, victim);
            msgChar(_("%2$^T1 %2$O1 бессил%2$Gьно|ен|ьна|ьны против %3$C2"), dam, &attack, victim);
            msgVict(_("Против тебя %3$O1 %2$C2 бессил%3$Gьно|ен|ьна|ьны"), dam, ch, &attack);
        }
    }
    else {
        if (ch == victim) {
            msgRoom( _("%2$^O1 %3$C2\6%3$P2"), dam, &attack, ch );
            msgChar( _("%2$^T1 %2$O1\6тебя"), dam, &attack );
        }
        else {
            if ( dam == 0 )
            {
                msgRoom( _("%2$^O1 %3$C2\6%4$C2"), dam, &attack, ch, victim );
                msgChar( _("%2$^T1 %2$O1\6%3$C2"), dam, &attack, victim );
            }
            else {
                msgRoom( _("%2$^O1 %3$C2\6%4$C4"), dam, &attack, ch, victim );
                msgChar( _("%2$^T1 %2$O1\6%3$C4"), dam, &attack, victim );
            }

            msgVict( _("%2$^O1 %3$C2\6тебя"), dam, &attack, ch );
        }
    }
}


bool SkillDamage::mprog_immune()
{
    DLString damType = damage_table.name(dam_type);
    DLString sname = skillManager->find(sn)->getName();
    FENIA_NUM_CALL(victim, "Immune", dam, "CisOis", ch, dam, damType.c_str(), NULL, dam_flag, sname.c_str());
    FENIA_NDX_NUM_CALL(victim->getNPC(), "Immune", dam, "CCisOis", victim, ch, dam, damType.c_str(), NULL, dam_flag, sname.c_str());

    for (auto &paf: victim->affected.findAllWithHandler())
        if (paf->type->getAffect() && paf->type->getAffect()->onImmune(SpellTarget::Pointer(NEW, victim), paf, ch, dam, damType.c_str(), NULL, dam_flag, sname.c_str()))
            return true;

    return false; 
}

/*
 * 'resistance' reduces 50% of non-magical damage,
 * with the historical exception for 'mental knife' spell
 */
void SkillDamage::protectResistance( )
{
    if (!victim->isAffected(gsn_resistance))
        return;

    if (sn == gsn_mental_knife) {
        dam -= ( dam * 2 / 5 );
        return;
    }

    if (sn == gsn_dragons_breath) {
        return;
    }

    Skill *skill = skillManager->find( sn );
    Spell::Pointer spell = skill->getSpell( );

    if (!spell 
            || !spell->isCasted( ) 
            || spell->isPrayer( ch )
            || skill->hasGroup(group_draconian))
    {
        dam -= ( dam / 2 );
        return;
    }
}

