/* $Id: questor.cpp,v 1.1.2.2 2009/08/31 15:14:43 rufina Exp $
 *
 * ruffina, 2005
 */
#include "profiler.h"
#include "pcharacter.h"
#include "npcharacter.h"
#include "pcharactermanager.h"
#include "room.h"
#include "skill.h"
#include "skillmanager.h"
#include "bonus.h"
#include "wiznet.h"
#include "skill_utils.h"
#include "merc.h"
#include "loadsave.h"
#include "act.h"
#include "wearloc_utils.h"
#include "player_exp.h"
#include "clan.h"
#include "clantypes.h"
#include "player_utils.h"
#include "occupations.h"

#include "languagemanager.h"
#include "feniamanager.h"
#include "wrappermanagerbase.h"
#include "register-impl.h"
#include "subr.h"

#include "quest.h"
#include "questregistrator.h"
#include "questexceptions.h"
#include "xmlattributequestdata.h"
#include "objquestbehavior.h"

#include "questor.h"
#include "def.h"
#include "l10n.h"
#include "websocketrpc.h"
#include "fenia_utils.h"
#include "dreamland.h"
#include "msp.h"

#define OBJ_VNUM_QUEST_SCROLL 28109

RELIG(fili);
BONUS(experience);
CLAN(flowers);

/*--------------------------------------------------------------------------
 * A Guild fixer's voice
 *------------------------------------------------------------------------*/
// Set while a Guild fixer pays or drops a job through a throwaway Questor
// (fenia_quest_complete / fenia_quest_cancel below).
static bool desk_voice = false;

struct DeskVoice {
    DeskVoice( ) { desk_voice = true; }
    ~DeskVoice( ) { desk_voice = false; }
};

/** A stock questor line at a Guild fixer: Fenia
 *  .tmp.autoquest.gj_questorTell(giver, client, key, a, b) says it in the
 *  desk's own voice and answers true. False (a real questor, no helper, a
 *  throw, a line the desk does not keep) leaves the stock tell to the caller. */
static bool desk_tell( NPCharacter *giver, PCharacter *client, const char *key,
                       const Scripting::Register &a = Scripting::Register( 0 ),
                       const Scripting::Register &b = Scripting::Register( 0 ) )
{
    static Scripting::IdRef ID_TMP( "tmp" ), ID_AUTOQUEST( "autoquest" ), ID_TELL( "gj_questorTell" );
    Scripting::RegisterList regList;

    if (!desk_voice || !FeniaManager::wrapperManager)
        return false;

    try {
        Scripting::Register aq = *(*Scripting::Context::root[ID_TMP])[ID_AUTOQUEST];
        Scripting::Register fn = *aq[ID_TELL];
        if (fn.type != Scripting::Register::FUNCTION)
            return false;
        regList.push_back( FeniaManager::wrapperManager->getWrapper( giver ) );
        regList.push_back( FeniaManager::wrapperManager->getWrapper( client ) );
        regList.push_back( Scripting::Register( key ) );
        regList.push_back( a );
        regList.push_back( b );
        Scripting::Register rc = aq[ID_TELL]( regList );
        return rc.type == Scripting::Register::NUMBER && rc.toBoolean( );
    }
    catch (const Exception &ex) {
        FeniaManager::getThis()->croak(0, Scripting::Register(".tmp.autoquest.gj_questorTell"), ex);
        return false;
    }
}

/*--------------------------------------------------------------------------
 * Questor
 *------------------------------------------------------------------------*/
Questor::Questor( ) 
{
}

int Questor::getOccupation( )
{
    return (1 << OCC_QUEST_MASTER);
}

bool Questor::canGiveQuest( Character *ach )
{
    return !ach->is_npc( );
}

void Questor::doComplete( PCharacter *client, DLString &args ) 
{
    int time;
    QuestReward::Pointer reward;
    Quest::Pointer quest;
    XMLAttributes *attributes;
    XMLAttributeQuestData::Pointer qdata;
    DLString arg = args.getOneArgument( );

    oldact(_("$c1 информирует $C4 о выполнении задания."),client,0,ch,TO_ROOM);
    oldact(_("Ты информируешь $C4 о выполнении задания."),client,0,ch,TO_CHAR);

    attributes = &client->getAttributes( );
    quest = attributes->findAttr<Quest>( "quest" );

    if (!quest) {
        if (client->getAttributes( ).isAvailable( "quest" )) {
            if (!desk_tell( ch, client, "cant_complete" ))
                tell_raw( client, ch, _("Твое задание невозможно выполнить.") );
        }
        else if (!desk_tell( ch, client, "ask_first" ))
            tell_fmt( _("{1Тебе нужно сначала {yпопросить{2 задание, %1$C1."), client, ch );
            
        return;
    }
   
    if (!quest->isComplete( ) && !quest->hasPartialRewards()) {
        if (!desk_tell( ch, client, "not_done" ))
            tell_raw( client, ch,  _("Задание не выполнено! Но у тебя еще осталось немного времени!"));
        return;
    }

    // Same containment as CQuest::autoQuestInfo: a scenario missing from the
    // config throws out of getScenario and nothing up the stack catches it, so
    // an uncaught throw here would end the process. Congratulate only once the
    // reward has actually been computed, so nobody is congratulated and then
    // told their quest is broken.
    try {
        reward = quest->reward( client, ch );
    } catch (const ::Exception &e) {
        LogStream::sendError( ) << "Broken quest reward for " << client->getName( )
                                << ": " << e.what( ) << endl;
        if (!desk_tell( ch, client, "broken" ))
            tell_raw( client, ch, _("Что-то в твоем задании испорчено -- отмени его и возьми новое.") );
        return;
    }

    if (!desk_tell( ch, client, "congrats" ))
        tell_raw( client, ch,  _("Поздравляю с выполнением задания!") );
    msp_sound( client, "alert/quest", 100, 1, 60 );

    // Issue reward only for quests that allow players to gain quest points.
    if (reward->points > 0) {
        ostringstream buf;

        // Handle 'quest complete exp' syntax.
        bool fExpReward = arg_is(arg, "exp");

        // Experience would be thrown away by the account gate: pay points.
        if (fExpReward && Player::needsAccount(client)) {
            if (!desk_tell( ch, client, "exp_no_account" ))
                tell_raw( client, ch, _("Опыт тебе сейчас не впрок: персонаж не привязан к аккаунту. Держи квестовые единицы.") );
            fExpReward = false;
        }

        if (fExpReward)
            reward->points = 0;
        else
            reward->exp = 0;

        // Apply altar and calendar exp bonuses.
        if (reward->exp > 0 && bonus_experience->isActive(client, time_info)) {
            int xp = reward->exp;
            reward->exp = number_range(xp + xp / 2, xp * 2);
            bonus_experience->reportAction(client, buf);
        }

        giveReward(client, quest, reward);
        client->send_to(buf);

        quest->wiznet( "complete", "%s = %d Gold = %d Prac = %d WordChance = %d ScrollChance = %d",
                    (fExpReward ? "Exp" : "Qp"), (fExpReward ? reward->exp : reward->points), 
                    reward->gold, reward->prac, reward->wordChance, reward->scrollChance);
    } else {
        quest->wiznet("complete", "");
    }
    
    time = quest->getNextTime( client );
    qdata = attributes->getAttr<XMLAttributeQuestData>( "questdata" );

    // Quests taken before startTime existed have it at 0. Partial turn-ins
    // don't count: an empty hand-in right after taking would be free.
    if (quest->isComplete( ) && qdata->getStartTime( ) > 0
        && dreamland->getCurrentTime( ) - qdata->getStartTime( ) <= 30)
        achievement( client, "blitz_errand" );

    qdata->setTime( time );
    qdata->rememberVictory( quest->getName( ) );
    if (client->getClan() == clan_flowers)
        qdata->rememberPenalty(quest->getName());
    qdata->rememberLastQuest(quest->getName());
    
    attributes->eraseAttribute( "quest" );
    PCharacterManager::save( client );
    if (!desk_tell( ch, client, "next_time", time ))
        tell_fmt( _("Через {Y%3$d{G мину%3$Iту|ты|т ты сможешь получить новое задание."), client, ch, time );
}

void Questor::giveReward(PCharacter *client, Quest::Pointer &quest, QuestReward::Pointer &r)
{
    bool hinted = quest->hint.getValue( ) > 0 && !Player::isNewbie(client);
    int amount = r->exp > 0 ? r->exp : r->points;

    if (hinted && !desk_tell( ch, client, "hinted" ))
        tell_raw( client, ch,  _("Я припоминаю, что мне пришлось подсказать тебе путь."));

    // Four whole sentences instead of one assembled from fragments. The catalog is
    // keyed on the finished Russian line, so a composed string can never be found in
    // it and always reached non-Russian players in Russian.
    const char *rewardKey;
    if (hinted)
        rewardKey = r->exp > 0 ? "hinted_exp" : "hinted_qp";
    else
        rewardKey = r->exp > 0 ? "reward_exp" : "reward_qp";

    if (desk_tell( ch, client, rewardKey, amount, r->gold )) {
        // The desk said it.
    }
    else if (hinted) {
        if (r->exp > 0)
            tell_fmt( _("Но за настойчивость я даю тебе {Y%3$d{G очк%3$Iо|а|ов опыта и {Y%4$d{G золот%4$Iую|ые|ых моне%4$Iту|ты|т."),
                      client, ch, amount, r->gold );
        else
            tell_fmt( _("Но за настойчивость я даю тебе {Y%3$d{G квестов%3$Iую|ые|ых едини%3$Iцу|цы|ц и {Y%4$d{G золот%4$Iую|ые|ых моне%4$Iту|ты|т."),
                      client, ch, amount, r->gold );
    }
    else {
        if (r->exp > 0)
            tell_fmt( _("В награду я даю тебе {Y%3$d{G очк%3$Iо|а|ов опыта и {Y%4$d{G золот%4$Iую|ые|ых моне%4$Iту|ты|т."),
                      client, ch, amount, r->gold );
        else
            tell_fmt( _("В награду я даю тебе {Y%3$d{G квестов%3$Iую|ые|ых едини%3$Iцу|цы|ц и {Y%4$d{G золот%4$Iую|ые|ых моне%4$Iту|ты|т."),
                      client, ch, amount, r->gold );
    }

    if (client->getReligion() == god_fili && get_eq_char(client, wear_tattoo)) {
        int bonus = r->gold;
        tell_fmt(_("{YФили{G просил передать тебе еще {Y%3$d{G золот%3$Iую|ые|ых моне%3$Iту|ты|т."), client, ch, bonus);
        client->gold += bonus;
    }

    client->gold += r->gold;

    if (r->exp > 0) {
        Player::gainExp(client, r->exp);
    }
    else {
        client->addQuestPoints(r->points);
        if (!desk_tell( ch, client, "qp_now", client->getQuestPoints( ) ))
		    tell_fmt(_("Теперь у тебя {Y%3$d{G квестов%3$Iая|ые|ых едини%3$Iца|цы|ц."), client, ch, client->getQuestPoints());

        if (r->clanpoints > 0) {
            ClanData *cd = client->getClan( )->getData( );
            
            if (cd && cd->getBank( )) {
                if (!desk_tell( ch, client, "clan_qp", r->clanpoints ))
                    tell_fmt( _("Еще {Y%3$d{G квестов%3$Iая|ые|ых едини%3$Iца|цы|ц уходит на счет твоего клана."),
                              client, ch, r->clanpoints );
                
                cd->getBank( )->questpoints += r->clanpoints;
                cd->save( );
            }
        }
    }

    if (r->prac > 0) {
        if (!desk_tell( ch, client, "prac", r->prac ))
            tell_fmt( _("Тебе повезло! Ты получаешь {Y%3$d{G сесси%3$Iю|и|й практики!"),
                      client, ch, r->prac );
        client->practice += r->prac;
    }
    
    if (chance( r->wordChance ))
        rewardWord( client );
   
    if (chance( r->scrollChance ))
        rewardScroll( client );
	
}

void Questor::doCancel( PCharacter *client )  
{
    int time;
    XMLAttributes *attributes;
    Quest::Pointer quest;
    
    oldact(_("$c1 просит $C4 отменить $S задание."),client,0,ch,TO_ROOM);
    oldact(_("Ты просишь $C4 отменить $S задание."),client,0,ch,TO_CHAR);
    
    attributes = &client->getAttributes( );
    quest = attributes->findAttr<Quest>( "quest" );
    
    if (!quest) {
        if (attributes->isAvailable( "quest" )) {
            if (!desk_tell( ch, client, "cant_cancel" ))
                tell_raw( client, ch, _("Твое задание невозможно отменить.") );
        }
        else if (!desk_tell( ch, client, "no_quest" ))
            tell_raw( client, ch,  _("Но у тебя нет задания!"));

        return;
    }
    
    if ( client->getQuestPoints() < 3 )  {
        if (!desk_tell( ch, client, "no_qp" ))
            tell_raw( client, ch,  _("У тебя недостаточно квестовых единиц для отмены задания."));
        return;
    }
    
    quest->wiznet( "cancel" );

    time = quest->getCancelTime( client );
    quest->setTime( client, time );
    attributes->eraseAttribute( "quest" );
    client->addQuestPoints(-3);
    PCharacterManager::save( client );

    if (!desk_tell( ch, client, "lost_qp", 3 ))
        tell_raw( client, ch,  _("Ты теряешь {Y3{G квестовые единицы."));
    if (!desk_tell( ch, client, "qp_now", client->getQuestPoints( ) ))
	    tell_fmt(_("Теперь у тебя {Y%3$d{G квестов%3$Iая|ые|ых едини%3$Iца|цы|ц."), client, ch, client->getQuestPoints());
    if (!desk_tell( ch, client, "next_time", time ))
        tell_fmt( _("Через {Y%3$d{G мину%3$Iту|ты|т ты сможешь получить новое задание."),
                  client, ch, time );
}
            
void Questor::doFind( PCharacter *client ) 
{
    ostringstream buf;
    Quest::Pointer quest;
    
    oldact(_("$c1 просит помощи у $C2."),client,0,ch,TO_ROOM);
    oldact(_("Ты просишь помощи у $C2."),client,0,ch,TO_CHAR);

    quest = client->getAttributes( ).findAttr<Quest>( "quest" );

    if (!quest) {
        if (client->getAttributes( ).isAvailable( "quest" ))
            tell_raw( client, ch, _("Для невыполнимых заданий помощь не нужна.") );
        else
            tell_raw( client, ch,  _("Но у тебя нет задания."));

        return;
    }
     
    if (quest->help( client, ch )) 
        return;

    if (quest->hint >= 3 && !Player::isNewbie(client)) {
        tell_fmt( _("Извини, %1$C1, но теперь тебе придется искать путь самостоятельно."), client, ch );
        quest->wiznet( "find", "failure, too many hints" );
        return;
    }

    quest->helpMessage( buf, client );
    
    if (!makeSpeedwalk( ch->in_room, quest->helpLocation( ), buf, viewerLang( client ), client ))
    {
        tell_fmt( _("Извини, %1$C1, но я ничем не могу тебе помочь."), client, ch );
        quest->wiznet( "find", "failure, broken path" );
        return;
    }

    if (!Player::isNewbie(client))
        tell_raw( client, ch, _("Я помогу тебе, но награда будет не так велика."));

    // buf is already composed in the viewer's language (helpMessage via
    // fmt(ch,...), makeSpeedwalk via viewerLang). Send it through the
    // MultiMessage overload so the speech frame matches that language too --
    // the const char* twin would wrap EN/UA content in the RU "говорит тебе".
    DLString hint = buf.str( );
    tell_raw( client, ch, MultiMessage( hint, hint, hint ) );
    tell_raw( client, ch,  _("Но помни! Все дороги в этом мире изменчивы и опасны."));
    tell_raw( client, ch,  _("И не забывай открывать двери на своем пути."));
    
    quest->hint++;
    quest->wiznet( "find", "success, attempt #%d", quest->hint.getValue( ) );
}

bool Questor::canWander( Room *const room, EXIT_DATA *exit )
{
    if (!exit->u1.to_room->isCommon())
        return false;
        
    if (IS_SET(exit->u1.to_room->room_flags, ROOM_NO_QUEST))
        return false;

    return true;
}

bool Questor::canWander( Room *const room, EXTRA_EXIT_DATA *eexit )
{
    return true;
}

bool Questor::canWander( Room *const room, Object *portal )
{
    return true;
}

void Questor::rewardWord( PCharacter *client )
{
    Word word;
    
    languageManager->getRandomWord( word, client );

    if (!word.empty( )) {
        if (!desk_tell( ch, client, "word", Scripting::Register( DLString( word.toStr( ) ) ) ))
            tell_raw( client, ch, 
                      _("В награду я делюсь с тобой частицей древней мудрости "
                      "и сообщаю тебе слово {1{Y%s{2."), word.toStr( ) );
        ::wiznet( WIZ_LANGUAGE, 0, 0, "%^C1 узнает слово '%s' (%s).", client, word.toStr( ), word.effect.getValue( ).c_str( ) );
    }        
}

/** A skill scroll bound to client, not placed anywhere: 1-2 unfinished skills, +2-4% each.
 *  NULL when no skill qualifies. report gets "skill (gain%) " per skill. */
Object * make_quest_scroll( PCharacter *client, ostringstream &report )
{
    int sn, i, count;
    int learned, maximum;
    vector<int> skills;
    Object *scroll;
    QuestScrollBehavior::Pointer bhv;

    for (sn = 0; sn < skillManager->size( ); sn++) {
        Skill *skill = skillManager->find( sn );

        if (!skill->usable( client, false ))
            continue;

        if (temporary_skill_active(skill, client))
            continue;
        
        learned = skill->getLearned( client );
        maximum = skill->getMaximum( client );
        
        if (learned >= maximum)
            continue;
        
        if (number_percent( ) > learned * 100 / maximum) 
            continue;

        skills.push_back( sn );
    }
    
    if (skills.empty( ))
        return 0;

    bhv.construct( );
    count = number_range( 1, 2 );

    for (i = 0; i < count && !skills.empty( ); i++) {
        sn = number_range( 0, skills.size( ) - 1 );
        int gain = number_range(2, 4);
        bhv->addSkill(skills[sn], gain);
        report << skillManager->find(skills[sn])->getName() << " (" << gain << "%) ";
        skills.erase( skills.begin( ) + sn );
    }
    
    scroll = create_object( get_obj_index( OBJ_VNUM_QUEST_SCROLL ), 0 );
    scroll->behavior.setPointer( *bhv );
    bhv->setObj( scroll );
    bhv->setOwner( client );
    bhv->createDescription( client );
    return scroll;
}

/** A scroll for Fenia (tier loot drops): same roll as the questor's reward.
 *  quest_command's QuestScrollHookPlugin installs it as quest_scroll_hook. */
Object * fenia_quest_scroll( PCharacter *client )
{
    ostringstream report;
    Object *scroll = make_quest_scroll( client, report );
    if (scroll)
        ::wiznet( WIZ_QUEST, 0, 0, "%^C1 получает свиток познания (добыча) для умения %s", client, report.str().c_str() );
    return scroll;
}

/** The questor's turn-in for a quest some other mob gave (a Guild fixer):
 *  a throwaway Questor, never attached to giver, speaks with giver's mouth.
 *  Installed as quest_complete_hook / quest_cancel_hook. */
void fenia_quest_complete( PCharacter *client, NPCharacter *giver, const DLString &args )
{
    Questor::Pointer teller( NEW );
    DLString arg = args;
    DeskVoice voice;

    teller->setChar( giver );
    teller->doComplete( client, arg );
}

void fenia_quest_cancel( PCharacter *client, NPCharacter *giver, const DLString &args )
{
    Questor::Pointer teller( NEW );
    DeskVoice voice;

    teller->setChar( giver );
    teller->doCancel( client );
}

void Questor::rewardScroll( PCharacter *client )
{
    ostringstream report;
    Object *scroll = make_quest_scroll( client, report );

    if (!scroll)
        return;

    obj_to_char( scroll, client );
    if (!desk_tell( ch, client, "scroll" ))
        tell_raw( client, ch, _("Кроме того, я вручаю тебе свиток, внимательно изучив который, "
                              "ты сможешь усовершенствовать свои умения.") );
    oldact(_("$C1 дает тебе $o4."), client, scroll, ch, TO_CHAR );
    oldact(_("$C1 дает $c3 $o4."), client, scroll, ch, TO_ROOM );
    ::wiznet( WIZ_QUEST, 0, 0, "%^C1 получает свиток познания для умения %s", client, report.str().c_str());
}

/*--------------------------------------------------------------------------
 * QuestScrollBehavior 
 *------------------------------------------------------------------------*/
void QuestScrollBehavior::createDescription( PCharacter *ch )
{
    XMLMapBase<XMLInteger>::iterator s;
    std::vector<int> flavour;

    // Roll the wording ONCE, before the language loop. Rolling it inside would
    // have the same scroll promise three different things to three readers.
    for (s = skills.begin( ); s != skills.end( ); s++)
        if (skillManager->findExisting( s->first ))
            flavour.push_back( number_range( 1, 3 ) );

    // Hoisted out of the loop for clarity, not for safety: addProperDescription()
    // is idempotent (object.cpp:227 looks the description up by keyword first and
    // only allocates when there is none), so calling it per language would hand
    // back the same one. What DOES matter is that it stamps ed->keyword from the
    // object's current keyword at call time, so it must run after the object is
    // named -- it is, the scroll is created and dressed before we get here.
    ExtraDescription *ed = obj->addProperDescription( );

    for (int l = LANG_MIN; l < LANG_MAX; l++) {
        lang_t lang = (lang_t)l;
        ostringstream buf, bufSkill;
        unsigned int i = 0;

        for (s = skills.begin( ); s != skills.end( ); s++) {
            Skill *skill = skillManager->findExisting( s->first );

            if (!skill)
                continue;

            if (!bufSkill.str( ).empty( ))
                bufSkill << fmtLang( lang, _(" и ") );

            switch (flavour[i++]) {
            case 1:
                bufSkill << fmtLang( lang, _("секрет мастерства '%1$s'"),
                                     skill->getNameFor( lang ).ruscase( '1' ).c_str( ) );
                break;
            case 2:
                bufSkill << fmtLang( lang, _("неизвестный тебе ранее трюк в искусстве '%1$s'"),
                                     skill->getNameFor( lang ).ruscase( '1' ).c_str( ) );
                break;
            case 3:
                bufSkill << fmtLang( lang, _("кое-что новое о '%1$s'"),
                                     skill->getNameFor( lang ).ruscase( '1' ).c_str( ) );
                break;
            }
        }

        if (bufSkill.str( ).empty( ))
            buf << fmtLang( lang, _("Ты держишь в руках свиток из желтого пергамента, все надписи на котором размыты так, ") ) << endl
                << fmtLang( lang, _("что невозможно что-либо разобрать.") ) << endl;
        else
            buf << fmtLang( lang, _("Ты держишь в руках свиток из желтого пергамента, испещренный загадочными значками.") ) << endl
                << fmtLang( lang, _("Значки выведены аккуратным почерком, и, по-видимому, для их написания использовались особые чернила.") ) << endl
                << fmtLang( lang, _("Из пометок рядом со значками ты понимаешь, что они содержат %1$s."),
                            bufSkill.str( ).c_str( ) ) << endl;

        ed->description[lang] = buf.str( );
    }
}

void QuestScrollBehavior::addSkill( int sn, int count )
{
    skills[skillManager->find( sn )->getName( )] = count;
}

void QuestScrollBehavior::setOwner( PCharacter *pch )
{
    ownerName = pch->getName( );
    ownerID = pch->getID( );
}

bool QuestScrollBehavior::isOwner( Character *ch ) const
{
    if (ch->is_npc())
        return false;

    // A remort issues a new ID and a rename keeps it, so either match is the owner.
    return ownerName.getValue( ) == ch->getPC()->getName( )
            || ownerID.getValue( ) == ch->getID( );
}

bool QuestScrollBehavior::hasTrigger( const DLString &t )
{
    return (t == "examine");
}

bool QuestScrollBehavior::examine( Character *ch )
{
    ostringstream buf, tmpbuf;
    Skill *skill;
    XMLMapBase<XMLInteger>::iterator s;
    bool extract = true;
    bool learnedAny = false;
    
    if (!isOwner( ch )) {
        oldact(_("Знания, заключенные в $o6, недоступны тебе."), ch, obj, 0, TO_CHAR);
        return true;
    }
    
    oldact(_("Ты внимательно изучаешь знаки на $o6."), ch, obj, 0, TO_CHAR);
    
    for (s = skills.begin( ); s != skills.end( ); s++) {
        if (s->second <= 0)
            continue;

        skill = skillManager->findExisting( s->first );

        if (!skill) 
            continue;

        if (!skill->canPractice( ch->getPC( ), tmpbuf )) {
            buf << fmt( ch, _("Ты не можешь сейчас улучшить свои познания в '%1$s'."),
                        skill->getNameFor( ch ).ruscase( '1' ).c_str( ) ) << endl;
            extract = false;
            continue;
        }

        PCSkillData &data = ch->getPC( )->getSkillData( skill->getIndex( ) );

        if (data.learned >= skill->getMaximum( ch )) {
            buf << fmt( ch, _("Искусство '%1$s' уже изучено тобой в совершенстве."),
                        skill->getNameFor( ch ).ruscase( '1' ).c_str( ) ) << endl;
            extract = false;
        }
        else {
            buf << fmt( ch, _("Ты узнаешь кое-что новое об искусстве '%1$s'!"),
                        skill->getNameFor( ch ).ruscase( '1' ).c_str( ) ) << endl;
            data.learned = URANGE( data.learned.getValue( ), 
                                   data.learned + s->second,
                                   skill->getMaximum( ch ));
            s->second = 0;
            learnedAny = true;
        }
    }
    
    if (buf.str( ).empty( ))
        buf << fmt( ch, _("Похоже, знаки на этом свитке потеряли силу.") ) << endl;

    ch->send_to( buf );

    // Nothing on the scroll can be learned right now (every skill is maxed or
    // out of reach): crumble it instead of leaving a dead scroll forever.
    if (!extract && !learnedAny) {
        ch->pecho( _("Этот свиток больше ничему не может тебя научить. Чернила меркнут, и %1$O1 рассыпа%1$nется|ются трухой."), obj );
        extract_obj( obj );
        return true;
    }

    if(extract) {
        oldact(_("Чернила меркнут, и $o1 рассыпается трухой."), ch, obj, 0, TO_CHAR);
        extract_obj( obj );
    }
    return true;
}

// Fenia appends area quest hints to the questor's list: .tmp.quest.requestHint(questor, client).
// A missing or broken helper only costs the hint, never the list.
static void gprog_request_hint(NPCharacter *questor, PCharacter *client)
{
    static Scripting::IdRef ID_TMP( "tmp" ), ID_QUEST( "quest" ), ID_HINT( "requestHint" );
    Scripting::RegisterList regList;

    if (!FeniaManager::wrapperManager)
        return;

    try {
        Scripting::Register tmpQuest = *(*Scripting::Context::root[ID_TMP])[ID_QUEST];
        regList.push_back( FeniaManager::wrapperManager->getWrapper( questor ) );
        regList.push_back( FeniaManager::wrapperManager->getWrapper( client ) );
        tmpQuest[ID_HINT]( regList );
    }
    catch (const Exception &ex) {
        FeniaManager::getThis()->croak(0, Scripting::Register(".tmp.quest.requestHint"), ex);
    }
}

static void delay_noquest(XMLAttributeQuestData::Pointer &attr, PCharacter *client)
{
    attr->setTime( number_range(1, 3) );
}

void Questor::doRequest(PCharacter *client, const DLString &arg)  
{
    ProfilerBlock pb("quest request");
    XMLAttributeQuestData::Pointer attr;
    
    if (arg.empty() || arg_is_list(arg)) {
        oldact(_("$c1 просит $C4 показать список заданий."),client, 0, ch, TO_ROOM);
        oldact(_("Ты просишь $C4 показать список заданий."),client, 0, ch, TO_CHAR);
    } else {
        oldact(_("$c1 просит $C4 дать $m задание."), client, 0, ch, TO_ROOM);
        oldact(_("Ты просишь $C4 дать тебе задание."), client, 0, ch, TO_CHAR);
    }

    if (client->getAttributes( ).isAvailable( "quest" )) {
        tell_raw(client, ch, _("Но у тебя уже есть задание!"));
        return;
    }

    attr = client->getAttributes( ).getAttr<XMLAttributeQuestData>( "questdata" );
    
    if (attr->getTime( ) > 0) {
        tell_fmt( _("Ты очень отваж%1$Gно|ен|на, %1$C1, но дай шанс кому-нибудь еще."), client, ch );
        tell_fmt( _("Приходи через {Y%3$d{G мину%3$Iту|ты|т, когда истечет твое {y{hcквест время{x."), client, ch, attr->getTime() );
        // Something to do while the timer runs out: open area quests.
        gprog_request_hint(ch, client);
        return;
    }
    
    switch (quest_confirm_gate( client )) {
    case QGATE_UNCONFIRMED:
        tell_raw( client, ch, _("Попроси у богов подтверждения своему персонажу, чтобы продолжить выполнять задания."));
        tell_raw( client, ch, _("Если не знаешь, как это делается, прочитай {y{hcсправка подтверждение{x.") );
        return;
    case QGATE_NO_DESCR:
        tell_raw( client, ch, _("Я не хочу давать задание такой непримечательной личности, как ты!"));
        wiznet( WIZ_CONFIRM, 0, 0, "%C1 is confirmed but has no description!", client );
        return;
    }
   
    if (arg.empty() || arg_is_list(arg)) {
        QuestList quests = QuestManager::getThis()->list(client);
        if (quests.empty()) {
            tell_raw(client, ch, _("Извини, но у меня не нашлось ни одного подходящего для тебя задания."));
            delay_noquest(attr, client);        
            tell_fmt( _("Приходи через {Y%3$d{G мину%3$Iту|ты|т."), client, ch, attr->getTime() );            
            return;
        }

        tell_fmt(_("Спасибо тебе, %1$C1!"), client, ch);
        tell_raw(client, ch, _("Вот какие поручения я могу тебе сегодня дать:"));
        
        QuestList::const_iterator q;
        int index;
        ostringstream buf;
        WebList web(client, "quest_request");
        buf << endl;
        for (index = 1, q = quests.begin(); q != quests.end(); index++, q++) {
            lang_t lang = viewerLang(client);

            int row = web.row((*q)->getShortDescr(lang) + ", " + (*q)->getDifficulty(lang), DLString(index));
            web.action(row, "request", "quest request " + DLString(index));
            buf << fmt(0, "     {W%2d{x. %-25s {D(%s){x \r\n",
                            index, (*q)->getShortDescr(lang).c_str(),
                            (*q)->getDifficulty(lang).c_str());
        }
        buf << endl;
        web.send();
        client->send_to(buf);

        tell_raw(client, ch, _("Подробнее о каждом из них ты можешь прочитать в справке по теме '{W{hhвиды заданий{hx{G'."));
        tell_raw(client, ch, _("Выбери поручение и укажи его номер, например {yзадание просить 3{x."));
        tell_raw(client, ch, _("Или же попроси у меня задание на мое усмотрение: {yзадание просить любое{x."));
        gprog_request_hint(ch, client);
        return;
    }

    // Charisma refusal: only when a quest is taken, the list is free to
    // browse. Newbies are exempt from the charisma refusal: a first-life character still
    // learning the questor should never be turned away over low обаяние (Trello
    // 398). The gate resumes once they stop being a newbie -- past first remort
    // or 50 wins, exactly when the stat starts mattering.
    if (client->getQuestPoints() > 0 && !Player::isNewbie(client)) {
        int cha = client->getCurrStat( STAT_CHA );

        if (cha < 20 && number_percent( ) < (20 - cha) * 5) {
            tell_raw( client, ch, _("Знаешь, что-то душа не лежит давать тебе задание.") );
            delay_noquest(attr, client);        
            tell_fmt( _("Приходи через {Y%3$d{G мину%3$Iту|ты|т."), client, ch, attr->getTime() );
            hint_fmt(client, _("Квестор может отказаться выдавать тебе задание, если у тебя слишком низкое {hhобаяние{x."));
            hint_fmt(client, _("Обаяние, как и другие параметры, можно поднять вещами или {hh1353тренировками{x."));
            return;
        }
    }
  
    if (arg_is_strict(arg, "any")) {
        try {
            QuestManager::getThis( )->generate( client, ch );
            attr->setStartTime();
            PCharacterManager::save( client );

            tell_raw(client, ch, _("Если не сможешь справиться -- попроси у меня подсказку командой {y{hcзадание найти{x."));

            if (Player::isNewbie(client))
               tell_raw(client, ch, _("Для новичков, живущих первую жизнь, это бесплатно!"));
            
            tell_raw(client, ch,  _("Пусть удача сопутствует тебе!"));

        } catch (const QuestCannotStartException &e) {
            tell_raw(client, ch, _("Извини, но я не могу сейчас выбрать для тебя задание."));
            delay_noquest(attr, client);        
            tell_fmt( _("Приходи через {Y%3$d{G мину%3$Iту|ты|т."), client, ch, attr->getTime() );            
        }
        return;
    }

    QuestRegistratorBase::Pointer q = parseQuestArgument(client, arg);
    if (!q)
        return;

    if (attr->getLastQuestCount((*q)->getName()) >= 5) {
        tell_fmt(_("Я уже заметил%2$Gо||а, что тебе очень нравятся такие задания, %1$C1."), client, ch);
        tell_raw(client, ch, _("Но попробуй добиться успеха в чем-то еще."));
        return;
    }

    for (int i = 0; i < 3; i++) {
        try {
            client->getAttributes().addAttribute(
                (*q)->createQuest(client, ch), "quest");
            attr->setStartTime();
            PCharacterManager::save(client);

            tell_raw(client, ch, _("Если не сможешь справиться -- попроси у меня подсказку командой {y{hcзадание найти{x."));
            if (Player::isNewbie(client))
                tell_raw(client, ch, _("Для новичков, живущих первую жизнь, это бесплатно!"));

            tell_raw(client, ch, _("Пусть удача сопутствует тебе!"));            
            return;

        } catch (const QuestCannotStartException &e) {
        }
    }

    wiznet(WIZ_QUEST, 0, 0, "Failed to start quest %s for %s: 3 attempts declined",
           (*q)->getName().c_str(), client->getNameC());

    tell_fmt(_("Извини, оказывается у меня нет подходящих для тебя заданий на '%3$s'."), client, ch, (*q)->getShortDescr(viewerLang(client)).c_str());
    tell_raw(client, ch, _("Приходи позже или выбери что-то другое."));
}

/** Return a quest type that player has requested with "q request <arg>" command */
QuestRegistratorBase::Pointer Questor::parseQuestArgument(PCharacter *client, const DLString &arg)
{
    QuestRegistratorBase::Pointer result, null;
    QuestList quests = QuestManager::getThis()->list(client);

    // Player chose quest type by its number.
    Integer choice;
    if (Integer::tryParse(choice, arg)) {
        if (choice <= 0 || choice > (int)quests.size()) {
            tell_fmt(_("Я не предлагал%2$Gо||а тебе задание под таким номером, будь внимательнее!"), client, ch);
            return null;
        }

        int index;
        QuestList::const_iterator q;
        for (index = 1, q = quests.begin(); index != choice; index++, q++)
            ;

        result = *q;
        return result;
    }
    
    // Player is probably calling quest type by its name.    
    for (auto &q: quests) {
        
        if (is_name(arg.c_str(), q->getName().c_str()) || q->matchesShortDescr(arg)) {

            // No ambiguity allowed.
            if (result) {
                lang_t lang = viewerLang(client);
                tell_fmt(_("У меня есть несколько заданий с таким названием, %1$C1. Скажи конкретнее, что ты хочешь?"), client, ch);
                tell_fmt(_("Например, {1{y{hcзадание попросить %3$s{hx{2 или {1{y{hcзадание попросить %4$s{hx{2."),
                        client, ch, result->getShortDescr(lang).c_str(), q->getShortDescr(lang).c_str());
                return null;
            }

            result = *q;
        }
    }

    if (!result)
        tell_fmt(_("Я не умею читать мысли, %1$C1. Укажи номер задания, название или {1{Yлюбое{2."), client, ch);

    return result;
}

void Questor::give( Character *victim, Object *obj )
{
    obj_from_char(obj);
    obj_to_char(obj, victim);

    if (!victim->is_npc() && obj->behavior && obj->behavior.getDynamicPointer<ObjQuestBehavior>()) {
        tell_fmt(_("Нет нужды передавать мне %3$O4."), victim, ch, obj);
        tell_fmt(_("Если ты закончил%1$Gо||а мое задание, просто набери {y{hcзадание сдать{x."), victim, ch);
    }

    victim->pecho(_("%1$^C1 возвраща%1$nет|ют тебе %2$O4."), ch, obj);
    victim->recho(ch, _("%1$^C1 возвраща%1$nет|ют %2$O4 %3$C3."), ch, obj, victim);
}
