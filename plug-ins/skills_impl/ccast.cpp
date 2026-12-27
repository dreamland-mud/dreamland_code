/* $Id: ccast.cpp,v 1.1.2.35.6.17 2010-09-01 21:20:45 rufina Exp $
 *
 * ruffina, 2004
 * logic based on 'do_cast' from DreamLand 2.0
 */
#include "profflags.h"
#include "commandtemplate.h"
#include "fadeopener.h"
#include "skillreference.h"
#include "spellmanager.h"
#include "skill.h"
#include "spell.h"
#include "spelltarget.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "room.h"

#include "dreamland.h"
#include "clanreference.h"
#include "rageoath.h"
#include "fight.h"
#include "fight_exception.h"
#include "damage.h"
#include "magic.h"
#include "act.h"
#include "interp.h"
#include "merc.h"

#include "loadsave.h"
#include "def.h"

#include "logstream.h"
#include "l10n.h"
#define log(x) LogStream::sendNotice() << x << endl


CLAN(battlerager);
GSN(shielding);
GSN(garble);
GSN(deafen);

// Percent, rolled once for the voice and once for the hands: 44% of casts fail in all.
static const int UNDERWATER_FUMBLE_CHANCE = 25;

bool mprog_spell( Character *victim, Character *caster, Skill::Pointer skill, bool before );
void mprog_cast( Character *caster, SpellTarget::Pointer target, Skill::Pointer skill, bool before );
void player_help_note( PCharacter *helper, PCharacter *helped, const char *kind );

// A beneficial spell that ran tells the alt scorer who helped whom
// (player_help_note, fight_exp.cpp): the target, or the player who owns a
// targeted pet; a room-wide spell, every other player of the caster's group
// in the room. Players casting only.
static void cast_help_note( Character *ch, Spell::Pointer &spell, SpellTarget::Pointer &target )
{
    if (ch->is_npc( ) || spell->getSpellType( ) != SPELL_DEFENSIVE)
        return;

    PCharacter *helper = ch->getPC( );

    if (target->type == SpellTarget::CHAR) {
        Character *victim = target->victim;
        if (!victim)
            return;

        Character *owner = victim->is_npc( ) ? victim->master : victim;
        if (owner && !owner->is_npc( ) && owner != ch)
            player_help_note( helper, owner->getPC( ), "cast" );
        return;
    }

    if (target->type != SpellTarget::ROOM || !ch->in_room)
        return;

    for (Character *rch = ch->in_room->people; rch; rch = rch->next_in_room)
        if (rch != ch && !rch->is_npc( ) && is_same_group( rch, ch ))
            player_help_note( helper, rch->getPC( ), "cast" );
}

static bool string_has_separator(const DLString &s)
{
    for (DLString::size_type i = 0; i < s.size(); i++)
        if (dl_is_arg_separator(s.at(i)))
            return true;

    return false;
}

// Replace a string like ', "" (with nothing but spaces and separators in it) with an empty string.
static DLString normalize_string(const DLString &s)
{
    for (DLString::size_type i = 0; i < s.size(); i++) {
        char c = s.at(i);
        if (!dl_is_arg_separator(c) && !dl_isspace(c))
            return s;
    }

    return DLString::emptyString;
}

static Spell::Pointer spell_lookup(Character *ch, const DLString &fullArguments, DLString &spellName, DLString &spellArgs)
{
    Spell::Pointer spell;

    // Player knows what they're doing, quotes added. Look up spell by the first argument.
    if (string_has_separator(fullArguments))
        return SpellManager::lookup(spellName, ch);

    // May be forgot the quotes (e.g. [cast create spring]). 
    // Try to match the whole argument, then cut off the last word & try again, and so on.
    StringList args(fullArguments);
    DLString offcuts;

    while (!args.empty()) {
        spell = SpellManager::lookup(args.toString(), ch);

        if (spell) {
            // Reset spell args to the remainder of the string.
            spellArgs = offcuts.stripWhiteSpace();
            return spell;
        }

        DLString lastWord = args.back();
        offcuts = lastWord + " " + offcuts;
        args.pop_back();
    }

    // Nothing found.
    return spell;
}

CMDRUN( cast )
{
    std::basic_ostringstream<char> buf;
    Character *victim;
    bool offensive;
    Skill::Pointer skill;
    Spell::Pointer spell;
    SpellTarget::Pointer target;
    DLString fullArguments, spellName, spellArgs; 
    bool lateReveal = take_late_reveal( ch );

    if (ch->is_npc( ) && !( ch->desc != 0 || ch->master != 0 ))
        return;

    if (ch->is_npc( ) && IS_CHARMED(ch)) {
        if (!ch->getProfession( )->getFlags( ch ).isSet(PROF_CASTER | PROF_HYBRID)) {
            ch->master->pecho(_("%1$^C1 хотел%1$Gо||а|и бы помочь, но, к сожалению, совершенно не способ%1$Gно|ен|на|ны колдовать."), ch);
            return;
        }
    }
    
    if (!ch->is_npc( ) && !ch->move) {
        ch->pecho(_("У тебя нет сил даже пошевелить языком."));
        return;
    }

    // Split user input into spell name (potentially in quotes) and spell args (rest of the string).
    // Symbol '!' can act as a spell name separator, but replace it with quotes first.
    fullArguments = constArguments;
    fullArguments.stripWhiteSpace();
    fullArguments = fullArguments.replaces("!", "'");
    spellArgs = fullArguments;
    spellName = spellArgs.getOneArgument();
    
    if (spellName.empty( )) {
        ch->pecho(_("Колдовать что и на кого?"));
        return;
    }

    if (ch->getClan( ) == clan_battlerager && !ch->is_immortal( ) && !rage_divine( ch )) {
        ch->pecho(_("Ты вои{Smн{Sfтельница{Sx {RКлана Ярости{x, а не презренный маг!"));
        return;
    }

    if (ch->is_npc( ) && IS_CHARMED(ch) && ch->master->getClan( ) == clan_battlerager) {
        say_fmt(_("Хозя%2$Gин|ин|йка, я уважаю твои убеждения."), ch, ch->master);
        return;
    }
    
    // Find the spell and potentially adjust spell arguments.
    spell = spell_lookup(ch, fullArguments, spellName, spellArgs);
    spellArgs = normalize_string(spellArgs);

    // A cleric or paladin of the Battleragers keeps only the prayers the Rage gods answer.
    if (spell && rage_divine( ch ) && !rage_cast_allowed( ch, spell->getSkill( )->getName( ) )) {
        ch->pecho(_("Боги Ярости не ответят на эту молитву."));
        return;
    }
    
    if (!spell) {
        if (ch->is_npc( ) && IS_CHARMED(ch)) 
            say_fmt(_("Я не знаю такого заклинания."), ch, ch->master);
        else
            ch->pecho(_("Ты не знаешь такого заклинания."));

        return;
    }
    
    skill = spell->getSkill( );
    
    if (!spell->checkPosition( ch ))
        return;
    
    if (!skill->usable( ch, true ))
        return;
        
    if (IS_SET(ch->in_room->room_flags,ROOM_NO_CAST)) {
        ch->pecho(_("Эта местность поглощает и блокирует твое заклинание."));
        ch->recho(_("%1$^C1 пыта%1$nется|ются сотворить заклинание, но что-то в этой местности блокирует %1$P2."), ch);
        spell_fizzle_sound( ch );
        return;
    }

    int mana = skill->getMana(ch);
    if (mana > 0 && ch->mana < mana) {
        if (ch->is_npc( ) && IS_CHARMED(ch)) 
            say_fmt(_("Хозя%2$Gин|ин|йка, у меня мана кончилась!"), ch, ch->master);
        else 
            ch->pecho(_("У тебя не хватает энергии."));

        return;
    }

    int moves = skill->getMoves(ch);
    if (moves > 0 && ch->move < moves) {
        if (ch->is_npc( ) && IS_CHARMED(ch))
            say_fmt(_("Хозя%2$Gин|ин|йка, я слишком устал%1$Gо||а!"), ch, ch->master);
        else
            ch->pecho(_("Ты слишком уста%Gло|л|ла для этого."), ch);

        return;
    }

    target = spell->locateTargets( ch, spellArgs, buf );
    if (target->error != 0) {
        ch->pecho( buf.str() );
        if (ch->is_npc() && IS_CHARMED(ch) && !buf.str().empty())
            say_fmt(_("Хозя%2$Gин|ин|йка, у меня ничего не получится: %3$s"), ch, ch->master, buf.str().c_str());

        return;
    }

    victim = target->victim;
    offensive = spell->getSpellType( ) == SPELL_OFFENSIVE;
    bool fizzledFar = false;

    if (!spell->properOrder(ch)) {
        if (offensive && victim && !victim->is_npc( ))
            say_fmt(_("Хозя%2$Gин|ин|йка, я %3$Gего|его|её боюсь!"), ch, ch->master, victim);
        else
            do_say(ch, "Я не буду делать этого.");

        return;
    }

    // Let the spell refuse while nothing has been spent yet: no lag, no spoken words,
    // no violence flag, no mana and no skill improvement for a cast that never happens.
    // 'level' here is the caster's modify level: the real spell level is computed
    // further down and cannot be hoisted, because getSpellLevel() rolls and improves
    // 'spell craft' as a side effect.
    if (offensive && victim && groupmate_attack_held( ch, victim ))
        return;

    if (!spell->preRun( ch, target, ch->getModifyLevel( ) ))
        return;

    // Nothing can refuse the cast any more: only now does it break hiding.
    if (lateReveal)
        reveal_actor( ch );

    ch->setWait(spell->getBeats(ch) );

    if (ch->isAffected( gsn_shielding ) && number_percent( ) > 50) {
        ch->pecho(_("Ты пытаешься сотворить заклинание, но изолирующий экран блокирует тебя."));
        ch->recho(_("%1$^C1 пыта%1$nется|ются сотворить заклинание, но изолирующий экран блокирует %1$P2."), ch);
        spell_fizzle_sound( ch );
        return;
    }

    if (ch->isAffected( gsn_garble ) && number_percent( ) > 50) {
        ch->pecho(_("Твой язык заплетается, и ты не можешь как следует произнести заклинание."));
        ch->recho(_("Язык %1$C2 заплетается, и %1$P1 не мо%1$nжет|гут как следует произнести заклинание."), ch);        
        spell_fizzle_sound( ch );
        return;
    }
    
    if (ch->isAffected( gsn_deafen ) && number_percent( ) > 50) {
        ch->pecho(_("Глухота мешает тебе как следует произнести заклинание."));
        ch->recho(_("Глухота мешает %1$C3 как следует произнести заклинание."), ch);
        spell_fizzle_sound( ch );
        return;
    }

    // Water hurts both spell components, each with its own roll. Mobs are locals there.
    if (!ch->is_npc( ) && ch->in_room->getSectorType( ) == SECT_UNDERWATER) {
        if (number_percent( ) <= UNDERWATER_FUMBLE_CHANCE) {
            ch->pecho(_("Вода глушит твой голос, и заклинание срывается."));
            ch->recho(_("Вода глушит голос %1$C2, и заклинание срывается."), ch);
            spell_fizzle_sound( ch );
            return;
        }

        if (number_percent( ) <= UNDERWATER_FUMBLE_CHANCE) {
            ch->pecho(_("Под водой твои руки движутся слишком медленно, и заклинание срывается."));
            ch->recho(_("Руки %1$C2 под водой движутся слишком медленно, и заклинание срывается."), ch);
            spell_fizzle_sound( ch );
            return;
        }
    }

    if (HALF_SHADOW(ch)) {
        ch->pecho(_("Твоя тень поглощает всякую попытку сотворить заклинание."));
        ch->recho(_("%1$^C1 пыта%1$nется|ются сотворить заклинание, но тень не дает %1$P3 сосредоточиться."), ch);
        spell_fizzle_sound( ch );
        return;
    }

    if (ch->death_ground_delay > 0 && ch->trap.isSet( TF_NO_CAST )) {
        ch->pecho(_("Ловушка, в которой ты оказал%1$Gось|ся|ась, препятствует сотворению заклинаний."), ch);
        ch->recho(_("%1$^C1 пыта%1$nется|ются сотворить заклинание, но ловушка мешает %1$P3 сосредоточиться."), ch);
        spell_fizzle_sound( ch );
        return;
    }

    spell->utter( ch, victim );

    if (offensive) {
        UNSET_DEATH_TIME(ch);

        if (victim && is_safe( ch, victim ))
            return;

        if (victim)
            set_violent( ch, victim, false );
    }
     
    if (spell->spellbane( ch, victim )) {
        spell_fizzle_sound( ch );
        return;
    }

    // 'config nobuff': the target (or their pet's owner) refuses beneficial spells
    // from third-party players. Refuse after utter (words are spoken) but before
    // mana is spent, like spellbane.
    if (spell->blockedByNobuff( ch, victim )) {
        oldact(_("$C1 не принимает магической помощи от посторонних."), ch, 0, victim, TO_CHAR);
        if (victim != ch && !victim->is_npc( ))
            oldact(_("Ты не принимаешь магической помощи от посторонних."), ch, 0, victim, TO_VICT);
        return;
    }

    if (number_percent( ) > skill->getEffective( ch )) {
        ch->pecho(_("Ты пытаешься сотворить заклинание '{W%K1{x', но {rтеряешь концентрацию и терпишь неудачу{x."), *skill);
        ch->recho(_("%1$^C1 пыта%1$nется|ются сотворить заклинание, но теря%1$nет|ют концентрацию и терп%1$nит|ят неудачу."), ch);
        spell_fizzle_sound( ch );

        skill->improve( ch, false, victim );
        ch->mana -= mana / 2;
        ch->move -= moves / 2;

        // A cast at a target in another room that fizzles never gets there:
        // nothing is seen or heard on their side, and clearing castFar below
        // also drops the return shot, so the alarm yell would be its only
        // trace. Remember it and stay silent. A same-room fizzle still yells --
        // there the victim watched the attempt and hits back.
        fizzledFar = target->castFar;
        target->castFar = false;
    }
    else {
        int slevel = spell->getSpellLevel( ch, target );
        // Check if spell level penalty prevents from casting.
        if (slevel <= 0)
            return;

        try {
            bool fForbidCasting = false;
            bool fForbidReaction = false;

            ch->mana -= mana;
            ch->move -= moves;            
            
            if (victim)
                fForbidCasting = mprog_spell( victim, ch, skill, true );
            
            mprog_cast( ch, target, skill, true );

            // Baseline the caster's per-round damage so the immediate
            // fightspam-OFF summary below measures only THIS cast: roundDamage is
            // reset by violence_update, not by the round summary, so between
            // rounds it still holds last round's melee total, which the cast
            // would otherwise be added to and double-shown.
            ch->clearRoundDamage( );

            if (!fForbidCasting) {
                // Released on VictimDeathException too.
                struct CastDepthGuard {
                    CastDepthGuard( ) { fightspam_cast_depth++; fightspam_cast_serial++; }
                    ~CastDepthGuard( ) { fightspam_cast_depth--; }
                } castDepthGuard;

                SpellSound sound( spell.getPointer( ), ch, target );
                try {
                    spell->run( ch, target, slevel );
                } catch (const VictimDeathException &) {
                    sound.landed( true );
                    throw;
                }
                sound.landed( );
                cast_help_note( ch, spell, target );
            }

            if (victim)
                fForbidReaction = mprog_spell( victim, ch, skill, false );

            mprog_cast( ch, target, skill, false );
            skill->improve( ch, true, victim );

            // A fightspam-OFF caster's damage was suppressed per-hit and would be
            // wiped by the next round's reset -- show it now as one summary line.
            fightspam_flush_between_rounds( ch, victim );

            if (fForbidReaction)
                return;

        } catch (const VictimDeathException &ex) {
            // In the case when victim dies from the spell, the only thing
            // left to do is to improve knowledge for the caster. 
            skill->improve( ch, true, victim );
            return; 
        }
    }
    
    if (offensive && victim) {
        if (!fizzledFar)
            yell_panic(ch, victim, "Помогите! Кто-то напал на меня!", "Помогите! %1$^C1 напа%1$Gло|л|ла на меня!");

        if (target->castFar && target->door != -1) {
            ch->setLastFightTime( );
            victim->setLastFightTime( );

            if (victim->is_npc( ) && victim->getNPC( )->behavior)
                victim->getNPC( )->behavior->shot( ch, target->door );
        }
        else
            attack_caster( ch, victim );
    }
}


