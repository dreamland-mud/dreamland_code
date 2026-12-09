/* $Id: commands.cpp,v 1.1.2.8 2010-09-01 21:20:44 rufina Exp $ 
 *
 * ruffina, 2004
 */
/***************************************************************************
 * Все права на этот код 'Dream Land' пренадлежат Igor {Leo} и Olga {Varda}*
 * Некоторую помощь в написании этого кода, а также своими идеями помогали:*
 *    Igor S. Petrenko     {NoFate, Demogorgon}                            *
 *    Koval Nazar          {Nazar, Redrum}                                 *
 *    Doropey Vladimir     {Reorx}                                         *
 *    Kulgeyko Denis       {Burzum}                                        *
 *    Andreyanov Aleksandr {Manwe}                                         *
 *    и все остальные, кто советовал и играл в этот MUD                    *
 ***************************************************************************/

#include "commandtemplate.h"

#include "pcharacter.h"
#include "npcharacter.h"
#include "room.h"
#include "clanreference.h"
#include "wearlocation.h"
#include "skillreference.h"
#include "affect.h"
#include "msgformatter.h"
#include "follow_utils.h"
#include "loadsave.h"
#include "interp.h"
#include "screenreader.h"
#include "player_utils.h"

#include "act.h"
#include "merc.h"
#include "def.h"
#include "l10n.h"
#include "transferlog.h"

CLAN(battlerager);
CLAN(ruler);
GSN(manacles);
GSN(charm_person);
PROF(mobile);

/* A pet's class for the group list: the first real profession its act
 * flags or prototype give it (MobileProfession::toVector), null if none. */
static Profession * npc_profession( Character *gch )
{
    GlobalBitvector profs = gch->getProfession( )->toVector( gch );
    for (int p = 0; p < professionManager->size( ); p++)
        if (p != prof_mobile->getIndex( ) && profs.isSet( p ))
            return professionManager->find( p );
    return 0;
}

/* One group member as a sentence for screen readers: no columns to line up,
 * the class in full and every number named. charmLeft is a pet's charm timer
 * in hours, negative when there is no countdown, as in the column view. */
static void group_line_sr( Character *ch, Character *gch, Profession *prof, int charmLeft )
{
    lang_t lang = Player::displayLang( ch );
    DLString line = ch->sees( gch, '1' ).upperFirstCharacter( ) + "{x, ";

    line += fmt( ch, lmsg( lang, "level %d", "уровень %d", "рівень %d" ), gch->getRealLevel( ) );
    if (prof && prof->isValid( ))
        line += " " + prof->getNameFor( ch ).ruscase( '1' );

    line += fmt( ch, lmsg( lang, ", health %d of %d, mana %d of %d, moves %d of %d",
                                 ", здоровье %d из %d, мана %d из %d, шаги %d из %d",
                                 ", здоров'я %d з %d, мана %d з %d, кроки %d з %d" ),
                 gch->hit.getValue( ), gch->max_hit.getValue( ),
                 gch->mana.getValue( ), gch->max_mana.getValue( ),
                 gch->move.getValue( ), gch->max_move.getValue( ) );

    // Heroes and immortals have no next level to count down to.
    if (!gch->is_npc( ) && gch->getRealLevel( ) < LEVEL_HERO - 1)
        line += fmt( ch, lmsg( lang, ", %1$d experience point%1$gs||s to level",
                                     ", до уровня %1$d очк%1$Iо|а|ов опыта",
                                     ", до рівня %1$d очк%1$Iо|а|ів досвіду" ),
                     gch->getPC( )->getExpToLevel( ) );

    if (charmLeft >= 0)
        line += fmt( ch, lmsg( lang, ", charmed for %1$d more hour%1$gs||s",
                                     ", очарование ещё %1$d час%1$I|а|ов",
                                     ", зачарування ще %1$d годин%1$Iу|и|" ), charmLeft );

    ch->pecho( "%s", line.c_str( ) );
}

static bool check_mutual_induct( Character *ch, Character *victim, ClanReference &clan )
{
    if (ch->is_npc( ))
        return true;
    
    bool isClanMember = (ch->getClan( ) == clan);
    bool isNotAllowed = (!isClanMember && !clan->canInduct( ch->getPC( ) ));

    for (Character *gch = char_list; gch; gch = gch->next) {
        if (gch->is_npc( ))
            continue;

        if (!is_same_group( gch, victim ))
            continue;

        if (isClanMember && !clan->canInduct( gch->getPC( ) ))
            return false;

        if (isNotAllowed && gch->getClan( ) == clan)
            return false;
    }

    return true;
}

CMDRUN( follow )
{
/* RT changed to allow unlimited following and follow the NOFOLLOW rules */
    Character *victim;
    DLString arg;
    DLString arguments = constArguments;;
    
    arg = arguments.getOneArgument( );

    if (arg.empty( )) {
        ch->pecho(_("Следовать за кем?"));
        return;
    }

    if ( ( victim = get_char_room( ch, arg ) ) == 0 ) {
        ch->pecho(_("Ты не находишь этого здесь."));
        return;
    }

    if ( ch->is_npc( ) && ch->getNPC( )->switchedFrom ) {
        ch->pecho(_("Находясь в чужом теле, ты не можешь ни за кем следовать."));
        return;
    }

    if ( IS_CHARMED(ch)) {
        oldact(_("Но тебе хочется следовать за $C5!"), ch, 0, ch->master, TO_CHAR);
        return;
    }

    if (victim == ch)
    {
        if ( ch->master == 0 )
        {
            ch->pecho(_("Ты уже следуешь за собой."));
            return;
        }
        follower_stop(ch);
        return;
    }
    
    if (!(ch->isAffected( gsn_manacles ) && victim->getClan() == clan_ruler) && !check_mutual_induct( ch, victim, clan_battlerager )) {
        oldact(_("Ты не сможешь следовать за $C5."), ch, 0, victim, TO_CHAR);
        return;
    }

    if( !victim->is_npc() &&
        IS_SET( victim->act, PLR_NOFOLLOW ) &&
        !ch->is_immortal() ) 
    {
        oldact_p(_("$C1 не желает ходить с кем-либо.\n\r"),
             ch,0,victim, TO_CHAR,POS_RESTING);
        return;
    }

    REMOVE_BIT(ch->act,PLR_NOFOLLOW);

    if (ch->master != 0)
        follower_stop(ch);

    follower_add( ch, victim );
}

CMDRUN( group )
{
    Character *victim;
    DLString argument = constArguments;
    DLString arg = argument.getOneArgument( );

    if ( ch->is_npc( ) && ch->getNPC( )->switchedFrom ) {
        ch->pecho(_("Находясь в чужом теле, ты не можешь распоряжаться группой."));
        return;
    }

    if (arg.empty( ))
    {
        Character *leader;

        leader = (ch->leader != 0) ? ch->leader : ch;
        ch->pecho( _("Группа %s:"), ch->sees(leader,'2').c_str( ) );
        bool sr = uses_screenreader( ch );

        for (Character *gch = char_list; gch != 0; gch = gch->next )
            if (is_same_group( gch, ch )) {
                // Show how long a charmed pet stays charmed (its charm timer).
                int charmLeft = -1;
                if (gch->is_npc( ))
                    for (auto &paf: gch->affected)
                        if (paf->type.getName( ) == gsn_charm_person->getName( )) {
                            charmLeft = paf->duration.getValue( );
                            break;
                        }

                Profession *prof = gch->is_npc( ) ? npc_profession( gch ) : &*gch->getProfession( );
                if (sr) {
                    group_line_sr( ch, gch, prof, charmLeft );
                    continue;
                }

                if (gch->is_npc( )) {
                    DLString whoName = prof ? prof->getWhoNameFor( ch ) : "";
                    if (charmLeft >= 0)
                        ch->pecho( "[%3d %3s] %-16.16s{x %5d/%-5d hp %5d/%-5d mana %4d/%-4d mv  charm:%d",
                            gch->getRealLevel( ),
                            whoName.c_str( ),
                            ch->sees( gch, '1' ).c_str( ),
                            gch->hit.getValue( ), gch->max_hit.getValue( ),
                            gch->mana.getValue( ), gch->max_mana.getValue( ),
                            gch->move.getValue( ), gch->max_move.getValue( ),
                            charmLeft );
                    else
                        ch->pecho( "[%3d %3s] %-16.16s{x %5d/%-5d hp %5d/%-5d mana %4d/%-4d mv",
                            gch->getRealLevel( ),
                            whoName.c_str( ),
                            ch->sees( gch, '1' ).c_str( ),
                            gch->hit.getValue( ), gch->max_hit.getValue( ),
                            gch->mana.getValue( ), gch->max_mana.getValue( ),
                            gch->move.getValue( ), gch->max_move.getValue( ) );
                }
                else
                    ch->pecho( "[%3d %3s] %-16.16s %5d/%-5d hp %5d/%-5d mana %4d/%-4d mv %5d xp",
                        gch->getRealLevel( ), 
                        prof->getWhoNameFor( ch ).c_str( ),
                        ch->sees( gch, '1' ).c_str( ),
                        gch->hit.getValue( ), gch->max_hit.getValue( ), 
                        gch->mana.getValue( ), gch->max_mana.getValue( ),
                        gch->move.getValue( ), gch->max_move.getValue( ),
                        gch->getPC( )->getExpToLevel( ) );
            }

        return;
    }

    if ( ( victim = get_char_room( ch, arg ) ) == 0 )
    {
        ch->pecho(_("Этого нет здесь."));
        return;
    }

    if (victim == ch) {
        ch->pecho( _("А смысл?") );
        return;
    }

    if ( ch->master != 0 || ( ch->leader != 0 && ch->leader != ch ) )
    {
        ch->pecho(_("Но ты следуешь за кем-то еще!"));
        return;
    }

    if (victim->master != ch) {
        oldact(_("$C1 не следует за тобой."), ch, 0, victim, TO_CHAR);
        return;
    }

    if (IS_CHARMED(victim)) {
        ch->pecho(_("Ты не можешь исключить очарованных монстров из своей группы."));
        return;
    }

    if (IS_CHARMED(ch)) {
        oldact(_("Ты любишь своего мастера так сильно, что не можешь покинуть $s!"),ch,0,victim,TO_VICT);
        return;
    }


    if (is_same_group( victim, ch )) {        
        guarding_nuke( ch, victim );

        victim->leader = 0;
        oldact(_("$c1 исключает $C4 из $s группы."),ch,0,victim,TO_NOTVICT);
        oldact_p(_("$c1 исключает тебя из $s группы."),ch,0,victim,TO_VICT,POS_SLEEPING);
        oldact_p(_("Ты исключаешь $C4 из своей группы."),ch,0,victim,TO_CHAR,POS_SLEEPING);
        
        guarding_assert( victim );
        return;
    }

    if ( abs(ch->getModifyLevel() - victim->getModifyLevel()) > GROUP_RANGE)
    {
        oldact_p(_("$C1 не может присоединиться к группе $c2."),
                ch,0,victim,TO_NOTVICT,POS_RESTING );
        oldact_p(_("Ты не можешь присоединиться к группе $c2."),
                ch,0,victim,TO_VICT,POS_SLEEPING );
        oldact_p(_("$C1 не может присоединиться к твоей группе."),
                ch,0,victim,TO_CHAR,POS_SLEEPING );
        return;
    }

    if (IS_GOOD(ch)
        && IS_EVIL(victim)
        && ( ch->getClan() != victim->getClan()
             || ch->getClan( )->isDispersed( ) ))
    {
        oldact_p(_("Ты слишком пло$Gхое|хой|хая для группы $c2."), ch, 0, victim,
                TO_VICT,POS_SLEEPING);
        oldact_p(_("$C1 слишком пло$Gхое|хой|хая для твоей группы!"), ch, 0, victim,
                TO_CHAR,POS_SLEEPING);
        return;
    }

    if ( IS_GOOD(victim)
            && IS_EVIL(ch)
            && ( ch->getClan() != victim->getClan()
                    || ch->getClan()->isDispersed( ) ) )
    {
        oldact_p(_("Ты слишком хоро$Gшее|ший|шая для группы $c2!"), ch, 0, victim,
                TO_VICT,POS_SLEEPING);
        oldact_p(_("$C1 слишком хоро$Gшее|ший|шая для твоей группы!"), ch, 0, victim,
                TO_CHAR,POS_SLEEPING);
        return;
    }

    if (!victim->is_npc( ) 
        && (ch->getClan( )->isEnemy( *victim->getClan( ) )
            || victim->getClan( )->isEnemy( *ch->getClan( ) )))
    {
        oldact_p(_("Ты же ненавидишь клан $c2, как ты можешь присоединиться к $s группе?!"), ch,
                0, victim,TO_VICT,POS_SLEEPING);
        oldact_p(_("Ты же ненавидишь клан $C2, как ты можешь предлагать $M присоединиться к твоей группе?!"),
                ch, 0, victim, TO_CHAR,POS_SLEEPING);
        return;
    }

    if (!check_mutual_induct( ch, victim, clan_battlerager )) {
        oldact_p(_("Ты не сможешь вступить в группу $C2."), ch, 0, victim, TO_VICT, POS_SLEEPING);
        oldact(_("$C1 не сможет вступить в твою группу."), ch, 0, victim, TO_CHAR);
        return;
    }

    victim->leader = ch;
    oldact(_("$C1 присоединил$Gось|ся|ась к группе $c2."), ch, 0, victim,TO_NOTVICT);
    oldact_p(_("Ты присоединил$Gось|ся|ась к группе $c2."), ch, 0, victim,TO_VICT, POS_SLEEPING);
    oldact_p(_("$C1 присоединил$Gось|ся|ась к твоей группе."), ch, 0, victim, TO_CHAR, POS_SLEEPING);
}


/*
 * 'Split' originally by Gnort, God of Chaos.
 */
CMDRUN( split )
{
    DLString arg1, arg2;
    Character *gch;
    int members;
    int amount_gold = 0, amount_silver = 0;
    int share_gold, share_silver;
    int extra_gold, extra_silver;
    DLString msgGroup;
    DLString argument = constArguments;
    
    arg1 = argument.getOneArgument( );
    arg2 = argument.getOneArgument( );

    if (arg1.empty( ))
    {
        ch->pecho(_("Разделить? Сколько?"));
        return;
    }

    amount_silver = atoi( arg1.c_str() );

    if (!arg2.empty())
        amount_gold = atoi(arg2.c_str());

    if ( amount_gold < 0 || amount_silver < 0)
    {
        ch->pecho(_("Твоей группе это не понравится."));
        return;
    }

    if ( amount_gold == 0 && amount_silver == 0 )
    {
        ch->pecho(_("Ты не взял ни одной монеты, но никому об этом не сказал."));
        return;
    }

    if ( ch->gold <  amount_gold || ch->silver < amount_silver)
    {
        ch->pecho(_("У тебя нет столько, чтоб поделиться."));
        return;
    }

    members = 0;
    for ( gch = ch->in_room->people; gch != 0; gch = gch->next_in_room )
    {
        if ( is_same_group( gch, ch ) && !IS_CHARMED(gch))
            members++;
    }

    if ( members < 2 )
    {
        ch->pecho(_("Можешь забрать себе все."));
        return;
    }
        
    share_silver = amount_silver / members;
    extra_silver = amount_silver % members;

    share_gold   = amount_gold / members;
    extra_gold   = amount_gold % members;

    if ( share_gold == 0 && share_silver == 0 )
    {
         ch->pecho(_("Очень мудро."));
        return;
    }

    ch->silver        -= amount_silver;
    ch->silver        += share_silver + extra_silver;
    ch->gold         -= amount_gold;
    ch->gold         += share_gold + extra_gold;

    if (share_silver > 0)
    {
        ch->pecho(
            _("Ты делишь %1$d серебрянн%1$Iую|ые|ых монет%1$Iу|ы|. Ты получаешь %2$d серебра."),
             amount_silver, share_silver + extra_silver);
    }

    if (share_gold > 0)
    {
        ch->pecho(
            _("Ты делишь %1$d золот%1$Iую|ые|ых монет%1$Iу|ы|. Ты получаешь %2$d золота."),
             amount_gold, share_gold + extra_gold);
    }

    for ( gch = ch->in_room->people; gch != 0; gch = gch->next_in_room )
    {
        if ( gch != ch && is_same_group(gch,ch) && !IS_CHARMED(gch))
        {
            // Formatted per recipient, not once for the group: both the frame
            // and the plural forms inside it depend on who is reading.
            if (share_gold == 0)
                msgGroup = fmt(gch, _("$c1 делит %1$d серебрянн%1$Iую|ые|ых монет%1$Iу|ы|. Ты получаешь %2$d серебра."),
                        amount_silver, share_silver);
            else if (share_silver == 0)
                msgGroup = fmt(gch, _("$c1 делит %1$d золот%1$Iую|ые|ых монет%1$Iу|ы|. Ты получаешь %2$d золота."),
                        amount_gold, share_gold);
            else
                msgGroup = fmt(gch, _("$c1 делит %d серебра и %d золота, дает тебе %d серебра и %d золота."),
                        amount_silver, amount_gold, share_silver, share_gold);

            oldact( msgGroup.c_str(), ch, 0, gch, TO_VICT);
            gch->gold += share_gold;
            gch->silver += share_silver;

            Json::Value coins;
            coins["gold"] = share_gold;
            coins["silver"] = share_silver;
            TransferLog::record( "split", ch, gch, 0, coins );
        }
    }

}

CMDRUN( nofollow )
{   
    if (ch->is_npc())
        return;

    if ( IS_CHARMED(ch) )  {
        ch->pecho(_("Ты не можешь покинуть своего повелителя."));
        return;
    }

    if (IS_SET(ch->act,PLR_NOFOLLOW))
    {
      ch->pecho(_("Теперь ты разрешаешь следовать за собой."));
      REMOVE_BIT(ch->act,PLR_NOFOLLOW);
    }
    else
    {
      // Dismissing followers mid-fight would un-charm them in place (nuke refuses
      // in combat, follower_die still strips the charm), turning a charmie into a
      // free mob that keeps fighting with its full skill set.
      if (ch->fighting) {
        ch->pecho(_("Ты сражаешься!"));
        return;
      }

      ch->pecho(_("Теперь ты не разрешаешь следовать за собой."));
      SET_BIT(ch->act,PLR_NOFOLLOW);
      // Dismiss followers the same way 'выгнать всех' (nuke) does, rather than a
      // bare un-follow: timered summons (golems, zombies) vanish, charmed creatures
      // are un-charmed and recalled home, PC followers leave the group. Then
      // follower_die drops any residual master/leader links and stops us following
      // anyone. Summon detection lives on the Fenia side (mob.creator), so route
      // through the nuke command rather than reimplementing it in C++.
      interpret_raw(ch, "nuke", "all");
      follower_die(ch);
    }
}

