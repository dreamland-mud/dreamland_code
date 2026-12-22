/* $Id: basicskill.cpp,v 1.1.2.8.6.20 2010-09-05 13:57:10 rufina Exp $
 *
 * ruffina, 2005
 */
#include <math.h>

#include "basicskill.h"
#include "skillsflags.h"
#include "logstream.h"

#include "wrapperbase.h"
#include "register-impl.h"
#include "lex.h"
#include "feniamanager.h"
#include "player_exp.h"
#include "stringlist.h"
#include "dlscheduler.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "room.h"
#include "affect.h"
#include "skillreference.h"
#include "skill_utils.h"
#include "skillgroup.h"
#include "desire.h"
#include "hometown.h"
#include "feniaskillaction.h"
#include "defaultspell.h"
#include "defaultskillcommand.h"
#include "affecthandler.h"
#include "command.h"
#include "player_utils.h"
#include "fight.h"
#include "magic.h"
#include "affectflags.h"
#include "commandflags.h"
#include "stats_apply.h"
#include "math_utils.h"
#include "act.h"
#include "dreamland.h"

#include "merc.h"
#include "material.h"
#include "immunity.h"
#include "def.h"
#include "l10n.h"

GSN(learning);
GSN(anathema);
DESIRE(drunk);
BONUS(learning);
BONUS(mana);
HOMETOWN(frigate);

// Defined in plug-ins/loadsave/creation.cpp: the passive-grant list caches
// which passive skills grant which affects; skill (re)load invalidates it.
void markPassiveGrantsDirty();

BasicSkill::BasicSkill()
                : negative( false ),
                  autobuff( false ),
                  align( 0, &align_table ),
                  ethos( 0, &ethos_table ),
                  bodyNeeds( 0, &skill_req_flags ),
                  grants( skillManager )
{

}

GlobalBitvector & BasicSkill::getGrants()
{
    return grants;
}

void BasicSkill::loaded( )
{
    skillManager->registrate( Pointer( this ) );

    if (spell) 
        spell->setSkill( Pointer( this ) );

    if (affect) 
        affect->setSkill( Pointer( this ) );

    if (command) 
        command->setSkill( Pointer( this ) );

    if (help) 
        help->setSkill( Pointer( this ) );

    if (spell)
        FeniaSkillActionHelper::linkWrapper(*spell);

    if (affect)
        FeniaSkillActionHelper::linkWrapper(*affect);

    if (command)
        FeniaSkillActionHelper::linkWrapper(*command);

    markPassiveGrantsDirty();
}

void BasicSkill::unloaded( )
{
    markPassiveGrantsDirty();

    if (command)
        FeniaSkillActionHelper::extractWrapper(*command);

    if (affect)
        FeniaSkillActionHelper::extractWrapper(*affect);

    if (spell)
        FeniaSkillActionHelper::extractWrapper(*spell);

    if (spell)
        spell->unsetSkill( );

    if (affect) 
        affect->unsetSkill( );

    if (command) 
        command->unsetSkill( );

    if (help) 
        help->unsetSkill( );

    skillManager->unregistrate( Pointer( this ) );
}

static void mprog_skill( Character *ch, Character *actor, const char *skill, bool success, Character *victim )
{
    FENIA_VOID_CALL( ch, "Skill", "CsiC", actor, skill, success, victim );
    FENIA_NDX_VOID_CALL( ch->getNPC( ), "Skill", "CCsiC", ch, actor, skill, success, victim );
}

static void rprog_skill( Room *room, Character *actor, const char *skill, bool success, Character *victim )
{
    FENIA_VOID_CALL( room, "Skill", "CsiC", actor, skill, success, victim );

    for (Character *rch = room->people; rch; rch = rch->next_in_room)
        mprog_skill( rch, actor, skill, success, victim );
}

/*
 * A newbie who keeps failing a barely learned skill gets told to spend
 * practice sessions on it. hint_fmt itself skips everyone past newbie age.
 */
void BasicSkill::hintPractice( PCharacter *pch, int learned ) const
{
    static map<long long, time_t> lastHint;
    const time_t HINT_DELAY = 10 * Date::SECOND_IN_MINUTE;

    if (learned >= 50 || learned >= getAdept( pch ) || pch->practice <= 0)
        return;

    time_t now = dreamland->getCurrentTime( );
    time_t &last = lastHint[pch->getID( )];
    if (last > now - HINT_DELAY)
        return;
    last = now;

    hint_fmt( pch, _("У тебя пока плохо получается {y%1$s{x. Потрать на это сессии практики у гильдмастера: {y{hcпрактиковать{x."),
              getNameFor( pch ).c_str( ) );
}

// Aging: young learn, old do. Constants, not config/aging.json: that file is
// loaded by the communication plugin, which skills_impl does not link.
// A life this short is still young: fresh chars and fresh remorts learn faster.
static const int YOUNG_LIFE_HOURS = 100;
// Young improve chance, permille of the normal one.
static const int YOUNG_IMPROVE_PERMILLE = 1100;
// An account this old (all lives of all its chars) is a seasoned veteran.
static const int VETERAN_ACCOUNT_HOURS = 5000;
// The veteran's edge on every skill they actually have, before the 100 clamp.
static const int VETERAN_SKILL_BONUS = 2;

void 
BasicSkill::improve( Character *ch, bool success, Character *victim, int dam_type, int dam_flags ) const 
{
    PCharacter *pch;
    int chance, xp;
    const Skill *thiz = static_cast<const Skill *>(this);
    
    if (ch->is_npc( ))
        return;

    pch = ch->getPC( );
    PCSkillData &data = pch->getSkillData( getIndex( ) );
    
    /* skill is beyond reach */
    if (!usable( pch, false )) 
        return;     

    // Before the learned <= 1 cut: a never practiced skill is the newbie case.
    if (!success && !data.isTemporary( ))
        hintPractice( pch, data.learned );

    if (data.learned <= 1)
        return;
    
    rprog_skill( ch->in_room, ch, getName( ).c_str( ), success, victim );

    // No improvement from beating up your own crew: a charmed follower never
    // fights back, which makes it a risk-free skill trainer.
    if (victim && victim->is_npc( ) && victim->master == ch)
        return;

    if (data.isTemporary())
        return;

    data.timer = 0;

    if (pch->getRealLevel( ) > 19  && !IS_SET( pch->act, PLR_CONFIRMED ))
        return;

    if (pch->getRealLevel() > 19  && pch->getHometown() == home_frigate)
        return;
  
    if (data.learned >= getMaximum( pch ))
        return;
  
    /* check to see if the character has a chance to learn */
    chance = 10 * get_int_app( pch ).learn;
    chance /= max( 1, hard.getValue( ) ) * getRating( pch ) * 4;
    chance += pch->getRealLevel( );
    
    /* little victim - small chance */
    if (victim) {
        int diff = victim->getRealLevel( ) - pch->getModifyLevel( );
        
        if (diff < -10)
            chance += 20 * (diff + 10);
    }

    if (chance > 0 && pch->getPlayedHours( ) < YOUNG_LIFE_HOURS)
        chance = (chance * YOUNG_IMPROVE_PERMILLE + 500) / 1000;

    //humans always have bonus learning. does not stack with other bonuses
    bool fBonus = (bonus_learning->isActive(pch, time_info) || ch->getRace()->getName() == "human");

    if (fBonus)
        chance *= 2;
    if (number_range(1, 1000) > chance)
        return;

    /* no improve in safe rooms or mansions */
    if ( IS_SET(pch->in_room->room_flags, ROOM_SAFE|ROOM_MANSION) ) {
        pch->pecho(_("{WТишина и покой в этой местности расслабляют тебя, препятствуя прокачке умений.{x"));
        return;
    }
    
    /* no improve on immune mobiles */
    if (victim) {
        if (dam_type != -1 && immune_check( victim, dam_type, dam_flags ) == RESIST_IMMUNE) {
            // TODO: show message to pch
            return;
        }
    }
      
    /* now that the character has a CHANCE to learn, see if they really have */        
    if (success) {
        int learned = data.learned;
        if (fBonus)
            learned = min(learned, 60);
        chance = URANGE(5, 100 - learned, 95);
        
        if (number_percent( ) >= chance)
            return;

        pch->pecho(_("{GТеперь ты гораздо лучше владеешь искусством '%K1'!{x"), thiz);
            
        data.learned++;
    }
    else {
        int wis_mod = get_wis_app( ch ).learn;
        
        if (wis_mod <= 0)
            return;

        chance = URANGE(5, data.learned / 2, wis_mod * 15);
            
        if (number_percent( ) >= chance)
            return;

        pch->pecho(_("{GТы учишься на своих ошибках, и твое умение '%K1' совершенствуется.{x"), thiz);
        
        data.learned += number_range( 1, wis_mod );
        data.learned = min( (int)data.learned, getMaximum( pch ) );
    }

    pch->updateSkills( );
    xp = 2 * getRating( pch );

    if (pch->isAffected(gsn_learning ))
        xp += data.learned / 4;

    if (data.learned >= getMaximum( pch )) {
        pch->pecho(_("{WТеперь ты {Cмастерски{W владеешь искусством {C%K1{W!{x"), thiz);
        
        xp += 98 * getRating( pch );
    }
    
    Player::gainExp(pch, xp);
}

int BasicSkill::getAdept( PCharacter *ch ) const
{
    int adept;

    adept  = ch->getProfession( )->getSkillAdept( );
    adept -= ch->getRemorts( ).size( ) * 3;
    
    return max( 50, adept );
}

int BasicSkill::getMaximum( Character *ch ) const
{
    return 100;
}

void BasicSkill::practice( PCharacter *ch ) const
{
    int delta;
    PCSkillData &data = ch->getSkillData( getIndex( ) );
    int &learned = data.learned;
    
    delta  = get_int_app( ch ).learn;
    delta /= max( getRating( ch ), 1 );
    delta  = max( 1, delta * 3 / 4 );
    
    learned = URANGE( 1, learned + delta, getAdept( ch ) );

    data.timer = 0;
}

int BasicSkill::getEffective( Character *ch ) const
{
    int result = getLearned( ch );

    // Don't apply bonuses/antibonuses to unavailable skills.
    // Available but not yet learned skills (1%) can receive a bonus.
    if (result < 1)
        return result;

    // Influence by worn items and affects.
    if (!ch->is_npc())
        result += skill_learned_from_affects(this, ch->getPC());

    if (!ch->is_npc() && pc_account_hours(ch->getPC()) >= VETERAN_ACCOUNT_HOURS)
        result += VETERAN_SKILL_BONUS;

    // Daze state makes everything worse.
    if (ch->daze > 0) {
        if (getSpell( ))
            result /= 2;
        else
            result = 2 * result / 3;
    }
    
    // Being drunk would makes everything worse.
    if (!ch->is_npc( )) 
        if (desire_drunk->isActive( ch->getPC( ) ))
            result = 9 * result / 10;

    result = URANGE(0, result, 100);
    
    return result;
}


const DLString & BasicSkill::getName( ) const
{
    return name.get(EN);
}

void BasicSkill::setName( const DLString &name ) 
{
    this->name[EN] = name;
    this->elementName = name;
}

const DLString & BasicSkill::getRussianName( ) const
{
    return name.get(RU);
}

bool BasicSkill::matchesStrict( const DLString &str ) const 
{
    return name.matchesStrict(str);
}

bool BasicSkill::matchesUnstrict( const DLString &str ) const 
{
    return name.matchesUnstrict(str);
}

bool BasicSkill::matchesSubstring( const DLString &str ) const 
{
    return name.matchesSubstring(str);
}


const DLString& BasicSkill::getNameFor( Character *ch ) const
{
    // Delegate rather than call name.get() directly: a raw get returns an empty
    // string for a language the skill has no name in, and 79 skills still have no
    // Ukrainian name. The lang_t overload falls back UA -> RU -> EN.
    return getNameFor( Player::lang(ch) );
}

const DLString& BasicSkill::getNameFor( lang_t lang ) const
{
    return name.getForLang(lang);
}

const DLString & BasicSkill::getWebColumn( ) const
{
    return webColumn;
}

DLString BasicSkill::getWebLabel( lang_t lang ) const
{
    return webLabel.getForLang(lang);
}

AffectHandlerPointer BasicSkill::getAffect( ) const 
{
    return affect;
}
SpellPointer BasicSkill::getSpell( ) const 
{
    return spell;
}
SkillCommandPointer BasicSkill::getCommand( ) const 
{
    if (command.isEmpty( ))
        return Skill::getCommand( );
    else
        return command;
}
HelpArticlePointer BasicSkill::getSkillHelp( ) const
{
    return help;
}

int BasicSkill::getBeats(Character *ch) const
{
    return ch ? percentage(beats, skill_beats_mod(ch->mod_beats)) : beats.getValue();
}

int BasicSkill::getMana(Character *ch) const
{
    // The web help dump renders skills for a classless level-1 dummy, which must
    // show the configured cost (the level-50 price), not a level-1 discount.
    if (!ch)
        return mana;

    if (!available(ch))
        return mana;

    if (mana <= 0)
        return 0;

    // The configured cost is the price at level 50, scaled by the character's own
    // level only (skill_cost_curve). A ROM-era formula used to raise this to
    // 100/(2 + level - skillLevel) -- 50 right after learning, then 33, then 25 --
    // which overrode the configured cost of every skill cheaper than 50, and pinned
    // an item-granted skill at 50 forever, since getLevel() returns the wearer's own
    // level for those. The curve multiplies the configured number and never reads
    // the skill's level, so neither can come back. slook shows this same number.
    int cost = skill_cost_curve(ch, mana.getValue(), SKILL_COST_MANA);

    // Spells and prayers only: cheaper melee and agile skills are not what this buys.
    if (ch->mod_mana_cost != 0 && getSpell() && getSpell()->isCasted())
        cost = max(1, percentage(cost, mana_cost_mod(ch->mod_mana_cost)));

    if (!ch->is_npc() && bonus_mana->isActive(ch->getPC(), time_info))
        cost /= 2;

    return cost;
}

int BasicSkill::getMoves(Character *ch) const
{
    // Same guard as getMana.
    if (!ch || !available(ch))
        return move;

    // The same level curve as mana; slook shows this same number.
    int cost = skill_cost_curve(ch, move.getValue(), SKILL_COST_MOVES);

    // The altar mana blessing covers stamina too, so it also helps melee.
    if (!ch->is_npc() && bonus_mana->isActive(ch->getPC(), time_info))
        cost /= 2;

    return cost;
}

int BasicSkill::getHealthPenalty() const
{
    return healthPenalty;
}
int BasicSkill::getMovesPenalty() const
{
    return movesPenalty;
}
int BasicSkill::getManaPenalty() const
{
    return manaPenalty;
}

const InflectedString &BasicSkill::getDammsg( ) const
{
    return dammsg;
}
int BasicSkill::getRating( PCharacter * ) const
{
    return 1;
}

MobSkillData *BasicSkill::getMobSkillData()
{
    return 0;
}

bool BasicSkill::isPassive() const
{
    if (spell && spell->isCasted())
        return false;

    Command::Pointer cmd = command.getDynamicPointer<Command>();
    if (cmd && !cmd->getExtra().isSet(CMD_NO_INTERPRET))
        return false;

    return true;
}

bool BasicSkill::isNegative() const
{
    return negative.getValue();
}

bool BasicSkill::isAutobuff() const
{
    return autobuff.getValue();
}


bool BasicSkill::accessFromString(const DLString &newValue, ostringstream &errBuf)
{
    errBuf << "Этому умению невозможно задать классовые или другие ограничения." << endl;
    return false;
}

DLString BasicSkill::accessToString() const
{
    return "n/a";
}

map<DLString, int> BasicSkill::parseAccessTokens(const DLString &newValue, const GlobalRegistryBase *registry, ostringstream &errBuf) const
{
    // Split string "cleric 10, warrior 33, witch 15" by comma, into a list of tokens.
    auto tokens = newValue.split(", ");
    map<DLString, int> entriesWithLevels, empty;

    // Empty restrictions: all entries will be flushed in the calling method.
    if (tokens.empty())
        return empty;

    for (auto &t: tokens) {
        // Split "cleric 10" into cleric/10 pair, validate and remember in a map.
        DLString token(t);
        DLString entryName  = token.getOneArgument();
        DLString levelName = token.getOneArgument();

        if (!registry->hasElement(entryName)) {
            errBuf << "Не могу найти '" << entryName << "', проверьте написание." << endl;
            return empty;
        }

        Integer level;
        if (!Integer::tryParse(level, levelName)) {
            errBuf << "Уровень для " << entryName << " должен быть числом." << endl;
            return empty;
        }

        if (level < 1 || level > MAX_LEVEL) {
            errBuf << "Уровень для " << entryName << " должен быть не меньше 0 и не больше максимального уровня." << endl;
            return empty;
        }

        entriesWithLevels[entryName] = level;
    }

    return entriesWithLevels;
}

DLString BasicSkill::printLevelBonus(PCharacter *ch) const
{
    ostringstream buf;

    int bonus = skill_level_bonus(const_cast<Skill &>(*(Skill*)this), ch);

    if (bonus > 0)
        buf << SKILL_INFO_PAD << fmt(ch, _("У тебя бонус {C%1$d{x уров%1$Iень|ня|ней на это умение."), bonus) << endl;
    else if (bonus < 0)
        buf << SKILL_INFO_PAD << fmt(ch, _("У тебя штраф {r%1$d{x уров%1$Iень|ня|ней на это умение."), bonus) << endl;

    buf << printSpellLevel(ch);
    return buf.str();
}

/** The real level the reader casts this spell at, without the random procs, and for an
 *  attack spell how that level moves a same-level target's save. */
DLString BasicSkill::printSpellLevel(PCharacter *ch) const
{
    ostringstream buf;
    Skill *self = const_cast<Skill *>(static_cast<const Skill *>(this));

    if (!ch || !skill_is_spell(this) || !spell->isCasted() || !available(ch))
        return "";

    int mlevel = ch->getModifyLevel();
    int slevel = spell_level_steady(ch, self, mlevel);
    if (slevel <= 0)
        return "";

    int edge = slevel - mlevel;
    if (edge == 0 || spell->getSpellType() != SPELL_OFFENSIVE) {
        buf << SKILL_INFO_PAD << fmt(ch, _("Уровень этого заклинания у тебя: {C%1$d{x."), slevel) << endl;
        return buf.str();
    }

    DLString pct = saves_permille_text(saves_edge_permille(edge));
    if (edge > 0)
        buf << SKILL_INFO_PAD << fmt(ch, _("Уровень этого заклинания у тебя: {C%1$d{x, на %2$d выше твоего. Противник твоего уровня устоит перед ним на {C%3$s%%{x реже."),
                                     slevel, edge, pct.c_str()) << endl;
    else
        buf << SKILL_INFO_PAD << fmt(ch, _("Уровень этого заклинания у тебя: {C%1$d{x, на %2$d ниже твоего. Противник твоего уровня устоит перед ним на {C%3$s%%{x чаще."),
                                     slevel, -edge, pct.c_str()) << endl;
    return buf.str();
}

DLString BasicSkill::printPracticers(PCharacter *ch) const
{
    const char *pad = SKILL_INFO_PAD;
    ostringstream buf;
    std::set<MOB_INDEX_DATA *> practicers;
    bool isSpell = skill_is_spell(this);

    for (auto g: const_cast<BasicSkill *>(this)->getGroups().toArray()) {
        SkillGroup *group = skillGroupManager->find(g);
        if (group->getPracticer() <= 0)
            continue;

        MOB_INDEX_DATA *pMob = get_mob_index(group->getPracticer());
        if (pMob)
            practicers.insert(pMob);
    }

    // The noun for skill/spell is declined into the frame in Russian, which
    // neither English nor Ukrainian can do, so each variant is a whole sentence.
    if (practicers.empty()) {
        // '...в твоей гильдии' - с гипер-ссылкой на справку.
        if (isSpell)
            buf << pad << l(ch, "Это заклинание можно выучить в твоей {g{hh44гильдии{x.") << endl;
        else
            buf << pad << l(ch, "Это умение можно выучить в твоей {g{hh44гильдии{x.") << endl;
    } else {
        // 'Это заклинание можно выучить у Маршала Дианы (зона Новый Офкол)' - с гипер-ссылкой на зону
        lang_t lang = viewerLang(ch);
        auto teacher = [ch, lang](MOB_INDEX_DATA *mob) {
            return fmt(ch, _("{g%1$s{x (зона {g{hh%2$s{x)"),
                       mob->short_descr.getForLang(lang).ruscase('2').c_str(),
                       mob->area->getName(lang).c_str());
        };

        auto p = practicers.begin();
        DLString teachers = teacher(*p);

        // For multi-groups show two teachers only.
        if (practicers.size() > 1) {
            p++;
            teachers << l(ch, " или у ") << teacher(*p);
        }

        if (isSpell)
            buf << pad << fmt(ch, _("Это заклинание можно выучить у %1$s."), teachers.c_str()) << endl;
        else
            buf << pad << fmt(ch, _("Это умение можно выучить у %1$s."), teachers.c_str()) << endl;
    }

    if (ch->getHometown() == home_frigate)
        buf << pad << l(ch, "Пока ты на корабле, обращайся к {gКацману{x (Лазарет) или к {gЭткину{x (Арсенал).") << endl;
    else if (ch->getModifyLevel() < 20)
        buf << pad << l(ch, "Ты все еще можешь учиться у {gадепта{x ({g{hh1433Старая Школа Новичков{x).") << endl;

    return buf.str();
}

DLString BasicSkill::printWaitAndMana(PCharacter *ch) const
{
    const char *pad = SKILL_INFO_PAD;
    StringList outputLines;

    int beat = getBeats(ch) / dreamland->getPulsePerSecond();
    if (beat > 0) {
         outputLines.push_back(fmt(ch, _("Задержка при выполнении: {W%1$d{x секунд%1$Iу|ы|. "), beat));
    }
    
    // Collect move/mana/health costs and penalties into a string.
    {
        ostringstream buf;
        StringList cost, penalty; 
        
        int mana = getMana(ch);
        if (mana > 0)
            cost.push_back(fmt(ch, _("маны {W%1$d{x"), mana));

        int moves = getMoves(ch);
        if (moves > 0)
            cost.push_back(fmt(ch, _("шагов {W%1$d{x"), moves));

        if (manaPenalty > 0)
            penalty.push_back(fmt(ch, _("маны {C%1$d%%{x"), manaPenalty));

        if (movesPenalty > 0)
            penalty.push_back(fmt(ch, _("шагов {C%1$d%%{x"), movesPenalty));

        if (healthPenalty > 0)
            penalty.push_back(fmt(ch, _("здоровья {C%1$d%%{x"), healthPenalty));

        if (!cost.empty()) {
            buf << fmt(ch, _("Расход: %1$s. "), cost.join(", ").c_str());

            // getMana/getMoves fall back to the configured price, the one at the
            // reference level, for a reader without the skill and the web help dummy.
            if (!ch || !available(ch))
                buf << fmt(ch, _("Это расход на %1$d-м уровне: ниже он меньше, выше больше. "), skill_cost_ref_level());
        }

        if (!penalty.empty()) {
            buf << fmt(ch, _("Дополнительный расход: %1$s. "), penalty.join(", ").c_str());
        }

        if (!buf.str().empty())
            outputLines.push_back(buf.str());
    }

    DefaultSpell::Pointer dspell = spell.getDynamicPointer<DefaultSpell>();
    if (dspell && spell->isCasted()) { 
        const char *force_type = "";
        if (dspell->flags.isSet(SPELL_PRAYER)) {
            if (dspell->flags.isSet(SPELL_MAGIC))
                force_type = l(ch, " магия или молитва");
            else
                force_type = l(ch, " молитва");
        }
        else if (dspell->flags.isSet(SPELL_MAGIC))
            force_type = l(ch, " магия");

        outputLines.push_back(fmt(ch, _("Тип заклинания: {W%1$s%2$s{x. "),
                                  spell_types.message(spell->getSpellType(), '1', viewerLang(ch)).c_str(),
                                  force_type));
    }

    if (dspell && spell->isCasted() && spell->getTarget() != 0) {
        DLString targets = target_table.messages(spell->getTarget(), true, '1', viewerLang(ch));
        int range = dspell->getMaxRange(ch);
        if (range > 0)
            targets << fmt(ch, _(" или по направлению (дальнобойное, дальность %1$d)"), range);

        outputLines.push_back(fmt(ch, _("Цель: {W%1$s{x. "), targets.c_str()));

        if (range > 0)
            outputLines.push_back(fmt(ch, _("Формат: {W%1$s '%2$s' <%3$s>.<%4$s>{x. "),
                                      l(ch, "колдовать"), getNameFor(ch).c_str(),
                                      l(ch, "направление"), l(ch, "жертва")));
    }

    // A skill with its own command: the target its argument parser demands.
    if (!(dspell && spell->isCasted())) {
        DefaultSkillCommand::Pointer dcmd = command.getDynamicPointer<DefaultSkillCommand>();
        const char *target = 0;

        if (dcmd) {
            switch (dcmd->argtype.getValue()) {
            case ARG_OBJ_HERE:   target = l(ch, "предмет рядом"); break;
            case ARG_OBJ_CARRY:  target = l(ch, "предмет в инвентаре или экипировке"); break;
            case ARG_CHAR_ROOM:  target = l(ch, "персонаж рядом"); break;
            case ARG_CHAR_FIGHT: target = l(ch, "противник в бою или персонаж рядом"); break;
            case ARG_CHAR_SELF:  target = l(ch, "персонаж рядом или ты сам"); break;
            case ARG_EXIT:       target = l(ch, "выход или направление"); break;
            }
        }

        if (target)
            outputLines.push_back(fmt(ch, _("Цель: {W%1$s{x. "), target));
    }

    // Lasting effects that the two removal spells can strip.
    AffectHandler::Pointer ah = getAffect();
    if (ah) {
        bool dispel = ah->isDispelled(), cancel = ah->isCancelled();

        if (dispel && cancel)
            outputLines.push_back(l(ch, "Эффект снимают {hh808снятие воздействий{x и {hh821отмена{x."));
        else if (dispel)
            outputLines.push_back(l(ch, "Эффект снимает {hh808снятие воздействий{x."));
        else if (cancel)
            outputLines.push_back(l(ch, "Эффект снимает {hh821отмена{x."));
    }

    if (isPassive()) {
        outputLines.push_back(l(ch, "Это {Cпассивное умение{x, работает автоматически."));
    }

    // TODO: expose spell position and show it here.

    ostringstream output;
    for (auto &line: outputLines) {
        output << pad << line << endl;
    }

    return output.str();
}


void BasicSkill::show( PCharacter *ch, std::ostream & buf ) const
{
    buf << print_what(this, ch) << " "
        << print_names_for(this, ch)
        << ".{x" << endl
        << print_group_for(this, ch)
        << printWaitAndMana(ch);
}
