/* $Id$
 *
 * ruffina, 2004
 */
#include "structwrappers.h"

#include "grammar_entities_impl.h"
#include "hometown.h"
#include "skill.h"
#include "skillcommand.h"
#include "skillgroup.h"
#include "skillreference.h"
#include "profession.h"
#include "defaultreligion.h"
#include "language.h"
#include "languagemanager.h"
#include "wordeffect.h"
#include "xmlattributelanguage.h"
#include "subprofession.h"
#include "room.h"
#include "pcharacter.h"
#include "pcrace.h"
#include "desire.h"
#include "clan.h"
#include "clantypes.h"
#include "clanrecords.h"
#include "clantreasury.h"
#include "clanflags.h"
#include "clantitles.h"
#include "pcharactermanager.h"
#include "wearlocation.h"
#include "player_utils.h"
#include "spelltarget.h"
#include "material-table.h"
#include "material.h"
#include "fight.h"
#include "skill_utils.h"
#include "loadsave.h"
#include "fenia/exceptions.h"
#include "nativeext.h"
#include "regcontainer.h"
#include "idcontainer.h"
#include "lex.h"
#include "reglist.h"
#include "wrappermanager.h"
#include "subr.h"
#include "schedulerwrapper.h"
#include "characterwrapper.h"
#include "roomwrapper.h"
#include "directions.h"
#include "string_utils.h"
#include "wrap_utils.h"

#include "calendar_utils.h"
#include "skill_utils.h"
#include "xmlattributerestring.h"
#include "clanarea.h"

#include "profflags.h"
#include "liquidflags.h"
#include "damageflags.h"
#include "merc.h"

#include "def.h"

using namespace std;

DESIRE(thirst);
DESIRE(hunger);
DESIRE(full);
GSN(axe);
GSN(dagger);
GSN(mace);
GSN(spear);
GSN(sword);
PROF(druid);

/*----------------------------------------------------------------------
 * Area
 *----------------------------------------------------------------------*/
NMI_INIT(AreaWrapper, "area, зона");

AreaWrapper::AreaWrapper( const DLString &n )
                  : filename( n )
{
}

AreaIndexData * AreaWrapper::getTarget() const
{
    AreaIndexData *pArea = get_area_index(filename);
    if (!pArea)
        throw Scripting::Exception( "Area " + filename + " not found." );

    return pArea;
}

Scripting::Register AreaWrapper::wrap( const DLString &filename )
{
    AreaWrapper::Pointer aw( NEW, filename );

    Scripting::Object *sobj = &Scripting::Object::manager->allocate( );
    sobj->setHandler( aw );

    return Scripting::Register( sobj );
}

NMI_INVOKE( AreaWrapper, api, "(): печатает этот api" )
{
    ostringstream buf;
    
    Scripting::traitsAPI<AreaWrapper>( buf );
    return Scripting::Register( buf.str( ) );
}

NMI_GET( AreaWrapper, filename, "название файла зоны" ) 
{
    return Scripting::Register( filename );
}

NMI_GET( AreaWrapper, name, "имя зоны (как видно по 'where')" )
{
    return Scripting::Register( getTarget()->name.get(LANG_DEFAULT) );
}

// NB: method tag must be unique across ALL wrappers -- 'nameFor' already exists
// on SkillWrapper and the shared nmi:: tag makes the registrations collide, so
// this one is 'nameForLang'.
NMI_INVOKE( AreaWrapper, nameForLang, "(ch): имя зоны на языке зрителя ch (EN/RU/UA, откат на дефолт)" )
{
    Character *ch = args2character(args);
    return Scripting::Register( getTarget()->name.getForLang(Player::displayLang(ch)) );
}

NMI_GET( AreaWrapper, area_flag, "флаги зоны (таблица .tables.area_flags)" ) 
{
    return Scripting::Register((int)(getTarget()->area_flag));
}

NMI_GET( AreaWrapper, min_vnum, "нижняя граница диапазона vnum-ов зоны" ) 
{
    return Scripting::Register((int)(getTarget()->min_vnum));
}

NMI_GET( AreaWrapper, max_vnum, "верхняя граница диапазона vnum-ов зоны" ) 
{
    return Scripting::Register((int)(getTarget()->max_vnum));
}

NMI_GET( AreaWrapper, players, "список игроков из default экземпляра зоны" ) 
{
    RegList::Pointer rc(NEW);

    for(auto &r: getTarget()->area->rooms)
        for (auto &rch: r.second->getPeople())
            if (!rch->is_npc())
                rc->push_back(::wrap(rch));

    return ::wrap(rc);
}

/*----------------------------------------------------------------------
 * Hometown
 *----------------------------------------------------------------------*/
NMI_INIT(HometownWrapper, "hometown, город");

HometownWrapper::HometownWrapper( const DLString &n )
                  : name( n )
{
}

Scripting::Register HometownWrapper::wrap( const DLString &name )
{
    HometownWrapper::Pointer hw( NEW, name );

    Scripting::Object *sobj = &Scripting::Object::manager->allocate( );
    sobj->setHandler( hw );

    return Scripting::Register( sobj );
}

NMI_INVOKE( HometownWrapper, isAllowed, "(ch): доступен ли город персонажу ch" )
{
    Hometown *ht = hometownManager->find( name );
    CharacterWrapper *charWrap;

    if (!ht)
        return Scripting::Register( false );

    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
    
    charWrap = wrapper_cast<CharacterWrapper>( args.front( ) );
    
    if (charWrap->getTarget( )->is_npc( ))
        throw Scripting::Exception( "PC field requested on NPC" ); 

    return Scripting::Register( ht->isAllowed( charWrap->getTarget( )->getPC( ) ) );
}

NMI_INVOKE( HometownWrapper, api, "(): печатает этот api" )
{
    ostringstream buf;
    
    Scripting::traitsAPI<HometownWrapper>( buf );
    return Scripting::Register( buf.str( ) );
}

NMI_GET( HometownWrapper, name, "английское название" ) 
{
    return Scripting::Register( name );
}

NMI_GET( HometownWrapper, recall, "vnum комнаты возврата (recall)" ) 
{
    return Scripting::Register( hometownManager->find( name )->getRecall( ) );
}

NMI_GET( HometownWrapper, altar, "vnum комнаты с алтарем, или 0" ) 
{
    Hometown *h = hometownManager->find( name );
    return Scripting::Register( h ? h->getAltar( ) : 0 );
}

NMI_GET( HometownWrapper, pit, "vnum ямы для пожертвований (куда уходят вещи из трупа), или 0" ) 
{
    Hometown *h = hometownManager->find( name );
    return Scripting::Register( h ? h->getPit( ) : 0 );
}

NMI_GET( HometownWrapper, areaname, "полное название арии" )
{
    Room *room = get_room_instance( hometownManager->find( name )->getAltar( ) );

    if (room)
        return Scripting::Register( room->areaName() );
    else
        return Scripting::Register( DLString::emptyString );
}

NMI_INVOKE( HometownWrapper, areanameFor, "(ch): полное название арии на языке зрителя ch (EN/RU/UA)" )
{
    Character *ch = args2character(args);
    Room *room = get_room_instance( hometownManager->find( name )->getAltar( ) );

    if (room && room->areaIndex())
        return Scripting::Register( room->areaIndex()->name.getForLang(Player::displayLang(ch)) );
    else
        return Scripting::Register( DLString::emptyString );
}

NMI_GET( HometownWrapper, altname, "OBSOLETE: альтернативное название арии" ) 
{
    Room *room = get_room_instance( hometownManager->find( name )->getAltar( ) );

    if (room)
        return Scripting::Register( room->areaIndex()->altname.get(RU) );
    else
        return Scripting::Register( DLString::emptyString );
}

NMI_GET( HometownWrapper, credits, "OBSOLETE: оригинальное англ название арии" ) 
{
    Room *room = get_room_instance( hometownManager->find( name )->getAltar( ) );

    if (room)
        return Scripting::Register( room->areaIndex()->name.get(EN) );
    else
        return Scripting::Register( DLString::emptyString );
}

/*----------------------------------------------------------------------
 * Profession
 *----------------------------------------------------------------------*/
NMI_INIT(ProfessionWrapper, "profession, класс персонажа");

ProfessionWrapper::ProfessionWrapper( const DLString &n )
                  : name( n )
{
}

NMI_INVOKE( ProfessionWrapper, api, "(): печатает этот api" )
{
    ostringstream buf;
    
    Scripting::traitsAPI<ProfessionWrapper>( buf );
    return Scripting::Register( buf.str( ) );
}

NMI_GET( ProfessionWrapper, points, "дополнительные очки опыта" ) 
{
    return professionManager->find( name )->getPoints( );
}

static int weapon_vnum( int wclass )
{
    switch (wclass) {
        case WEAPON_SWORD:
            return 40102;
        case WEAPON_DAGGER:
            return 40101;
        case WEAPON_AXE:
            return 40119;
        case WEAPON_MACE:
            return 40100;
    case WEAPON_SPEAR:
        return 40117;
    }
    return -1;
}

NMI_INVOKE( ProfessionWrapper, bestWeapon, "(ch): vnum лучшего новичкового оружия для расы и класса персонажа ch" )
{
    CharacterWrapper *ch;
    
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
    
    ch = wrapper_cast<CharacterWrapper>(args.front( ));
    
    if(ch->getTarget( )->getProfession( ) != prof_druid)  {
        if (ch->getTarget( )->getSkill( gsn_axe ) == 100)
            return weapon_vnum( WEAPON_AXE );
        if (ch->getTarget( )->getSkill( gsn_sword ) == 100)
            return weapon_vnum( WEAPON_SWORD );
        if (ch->getTarget( )->getSkill( gsn_dagger ) == 100)
            return weapon_vnum( WEAPON_DAGGER );
        if (ch->getTarget( )->getSkill( gsn_mace ) == 100)
            return weapon_vnum( WEAPON_MACE );
        if (ch->getTarget( )->getSkill( gsn_spear ) == 100)
            return weapon_vnum( WEAPON_SPEAR );
    }

    return professionManager->find( name )->getWeapon( );
}

NMI_GET( ProfessionWrapper, name, "английское название" ) 
{
    return professionManager->find( name )->getName( );
}

NMI_GET( ProfessionWrapper, nameRus, "русское название с падежами" )
{
    return professionManager->find( name )->getRusName( );
}

NMI_GET( ProfessionWrapper, nameUa, "украинское название с падежами (пусто, если нет - откати на nameRus)" )
{
    return professionManager->find( name )->getUaName( );
}

NMI_GET( ProfessionWrapper, nameMlt, "русское название во множ.числе с падежами" ) 
{
    return professionManager->find( name )->getMltName( );
}

NMI_INVOKE( ProfessionWrapper, flags, "(ch): флаги класса для этого персонажа (таблица .tables.prof_flags)" ) 
{
    CharacterMemoryInterface *ch;
    try { 
        ch = args2character(args);
    } catch (const Scripting::InvalidCastException &e) {
        ch = argnum2memory(args, 1);
    }
    Profession *prof = professionManager->find( name );
    return (int)prof->getFlags(ch).getValue();
}


NMI_GET( ProfessionWrapper, ethos, "список подходящих этосов" ) 
{
    return professionManager->find( name )->getEthos( ).names( );
}

NMI_GET( ProfessionWrapper, alignName, "русское имя подходящей натуры или 'любая'" ) 
{
    const Flags &a = professionManager->find( name )->getAlign( );
    
    if (a.equalsToBitNumber( N_ALIGN_EVIL ))
        return "злая";
    if (a.equalsToBitNumber( N_ALIGN_GOOD ))
        return "добрая";
    if (a.equalsToBitNumber( N_ALIGN_NEUTRAL ))
        return "нейтр.";

    return "любая";
}

NMI_GET( ProfessionWrapper, minAlign, "нижнее значение диапазона натуры" ) 
{
    Profession *prof = professionManager->find( name );
    return prof->getMinAlign();
}

NMI_GET( ProfessionWrapper, maxAlign, "верхнее значение диапазона натуры" ) 
{
    Profession *prof = professionManager->find( name );
    return prof->getMaxAlign();
}



NMI_INVOKE(ProfessionWrapper, wearModifier, "(type): бонус на уровень владения этим типом предмета (.tables.item_table)")
{
    int itype = argnum2flag(args, 1, item_table);
    if (itype == NO_FLAG)
        throw Scripting::Exception("Item type not found");

    return professionManager->find(name)->getWearModifier(itype);
}

NMI_GET( ProfessionWrapper, statPlus, "какие параметры увеличиваются у представителей этого класса" ) 
{
    Profession *prof = professionManager->find( name );
    int stat;
    ostringstream buf;
    
    for (int s = 0; s < stat_table.size; s++) {
        if (s == STAT_CHA)
            continue;

        stat = prof->getStat( s );
        
        if (stat <= 0)
            continue;
        
        if (!buf.str( ).empty( ))
            buf << ",";

        buf <<  stat_table.name( s );
    }

    return buf.str( );
}

NMI_INVOKE( ProfessionWrapper, goodSex, "(ch): проверить ограничения по полу на класс для персонажа ch" )
{
    CharacterWrapper *ch;
    
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
   
    Profession *prof =  professionManager->find( name );
    ch = wrapper_cast<CharacterWrapper>(args.front( ));
    return prof->getSex( ).isSetBitNumber( ch->getTarget( )->getSex( ) );
}

NMI_INVOKE( ProfessionWrapper, goodRace, "(ch): проверить ограничения по расе на класс для персонажа ch" )
{
    CharacterWrapper *ch;
    
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
    
    Profession *prof =  professionManager->find( name );
    if (prof->getFlags( ).isSet( PROF_NEWLOCK ))
        return false;

    ch = wrapper_cast<CharacterWrapper>(args.front( ));
    return ch->getTarget( )->getRace( )->getPC( )->getClasses( )[prof->getIndex( )] > 0;
}

NMI_INVOKE( ProfessionWrapper, goodPersonality, "(ch): проверить ограничение на натуру и этос на класс для персонажа ch" )
{
    CharacterWrapper *ch;
    
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
    
    ch = wrapper_cast<CharacterWrapper>(args.front( ));
    Profession *prof = professionManager->find( name );
    
    if (!prof->getEthos( ).isSetBitNumber( ch->getTarget( )->ethos ))
        return false;
    if (!prof->getAlign( ).isSetBitNumber( ALIGNMENT(ch->getTarget( )) ))
        return false;
    return true;
}

NMI_INVOKE(ProfessionWrapper, secondWeaponChance, "([weapon]): модифікатор шансу атаки weapon у лівій руці або null для hand to hand")
{
    ::Object *weapon;

    if (args.empty() || args.front().type == Register::NONE)
        weapon = 0;
    else
        weapon = argnum2item(args, 1);

    Profession *prof = professionManager->find( name );
    return Register(second_weapon_chance(prof, weapon));
}

/*----------------------------------------------------------------------
 * Race
 *----------------------------------------------------------------------*/
NMI_INIT(RaceWrapper, "race, раса персонажа и моба");

RaceWrapper::RaceWrapper( const DLString &n )
                  : name( n )
{
}

Scripting::Register RaceWrapper::wrap( const DLString &name )
{
    RaceWrapper::Pointer hw( NEW, name );

    Scripting::Object *sobj = &Scripting::Object::manager->allocate( );
    sobj->setHandler( hw );

    return Scripting::Register( sobj );
}

NMI_INVOKE( RaceWrapper, api, "(): печатает этот api" )
{
    ostringstream buf;
    
    Scripting::traitsAPI<RaceWrapper>( buf );
    return Scripting::Register( buf.str( ) );
}

NMI_GET( RaceWrapper, name, "английское название" ) 
{
    return raceManager->find( name )->getName( );
}

NMI_GET( RaceWrapper, nameMlt, "русское название во множ.числе с падежами" )
{
    return raceManager->find( name )->getMltName( );
}

NMI_GET( RaceWrapper, nameMltUa, "украинское название во множ.числе с падежами (пусто, если нет - откати на nameMlt)" )
{
    return raceManager->find( name )->getMltNameUa( );
}

NMI_GET( RaceWrapper, nameMale, "русское название в мужском роде с падежами" ) 
{
    return raceManager->find( name )->getMaleName( );
}

NMI_GET( RaceWrapper, nameFemale, "русское название в женском роде с падежами" ) 
{
    return raceManager->find( name )->getFemaleName( );
}

NMI_INVOKE( RaceWrapper, nameRus, "(ch): русское название в зависимости от пола и числа персонажа ch, с падежами" )
{
    Character *ch = args2character(args);
    Race *race = raceManager->find(name);

    if (ch->toNoun()->getNumber() == Number::PLURAL)
        return race->getMltName();
    if (ch->getSex( ) == SEX_MALE)
        return race->getMaleName();
    if (ch->getSex( ) == SEX_FEMALE)
        return race->getFemaleName();
    if (ch->getSex( ) == SEX_NEUTRAL)
        return race->getNeuterName();

    return race->getMaleName();
}

NMI_INVOKE( RaceWrapper, nameUa, "(ch): украинское название по полу и числу ch (пусто, если нет - откати на nameRus)" )
{
    Character *ch = args2character(args);
    Race *race = raceManager->find(name);

    if (ch->toNoun()->getNumber() == Number::PLURAL)
        return race->getMltNameUa();
    if (ch->getSex( ) == SEX_FEMALE)
        return race->getFemaleNameUa();

    return race->getMaleNameUa();
}

NMI_GET( RaceWrapper, hpBonus, "бонус на здоровья при создании персонажа этой расы" ) 
{
    return raceManager->find( name )->getPC( )->getHpBonus( );
}

NMI_GET( RaceWrapper, manaBonus, "бонус на ману при создании персонажа этой расы" ) 
{
    return raceManager->find( name )->getPC( )->getManaBonus( );
}

NMI_GET( RaceWrapper, pracBonus, "бонус на кол-во практик при создании персонажа этой расы" ) 
{
    return raceManager->find( name )->getPC( )->getPracBonus( );
}

NMI_GET( RaceWrapper, det, "врожденные детекты (таблица .tables.detect_flags)" ) 
{
    return Scripting::Register( (int) raceManager->find( name )->getDet( ).getValue( ) );
}

NMI_GET( RaceWrapper, aff, "врожденные аффекты (таблица .tables.affect_flags)" ) 
{
    return Scripting::Register( (int) raceManager->find( name )->getAff( ).getValue( ) );
}

NMI_GET( RaceWrapper, vuln, "врожденные уязвимости (таблица .tables.vuln_flags)" ) 
{
    return Scripting::Register( (int) raceManager->find( name )->getVuln( ).getValue( ) );
}

NMI_GET( RaceWrapper, res, "врожденная сопротивляемость (таблица .tables.res_flags)" ) 
{
    return Scripting::Register( (int) raceManager->find( name )->getRes( ).getValue( ) );
}

NMI_GET( RaceWrapper, imm, "врожденный иммунитет (таблица .tables.imm_flags)" ) 
{
    return Scripting::Register( (int) raceManager->find( name )->getImm( ).getValue( ) );
}

NMI_GET( RaceWrapper, attacks, "список типов ударов расы (имена из .tables.weapon_flags), первый -- основной физический; группа выбора как 'a|b|c', моб берет один (см. mob index attacks)" )
{
    RegList::Pointer rc(NEW);

    for (auto &slot: raceManager->find( name )->getAttacks( )) {
        DLString names;
        for (int value: slot) {
            if (!names.empty( ))
                names += "|";
            names += weapon_flags.name( value );
        }
        rc->push_back( Scripting::Register( names ) );
    }

    return ::wrap(rc);
}

NMI_GET( RaceWrapper, form, "формы тела (таблица .tables.form_flags)" )
{
    return Scripting::Register( (int) raceManager->find( name )->getForm( ).getValue( ) );
}

NMI_INVOKE( RaceWrapper, attitude, "(race): отношение этой расы к race (.Race или имя): биты .tables.race_flags (hunts -- охотится, donates, hates)" )
{
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );

    const Register &arg = args.front( );
    DLString otherName;
    if (arg.type == Register::STRING)
        otherName = arg.toString( );
    else
        otherName = wrapper_cast<RaceWrapper>( arg )->name;

    Race *other = raceManager->findExisting( otherName );
    if (!other)
        throw Scripting::Exception( otherName + ": race not found" );

    return Register( (int) raceManager->find( name )->getAttitude( *other ).getValue( ) );
}

NMI_GET( RaceWrapper, parts, "части тела (таблица .tables.part_flags)" ) 
{
    return Scripting::Register( (int) raceManager->find( name )->getParts( ).getValue( ) );
}

NMI_GET( RaceWrapper, size, "размер (таблица .tables.size_table)" ) 
{
    return raceManager->find( name )->getSize( ).getValue( );
}

NMI_GET( RaceWrapper, wearloc, "список доступных wear locations" ) 
{
    return raceManager->find( name )->getWearloc( ).toString( );
}

NMI_GET( RaceWrapper, minAlign, "нижнее значение диапазона натуры или -1000 для неигровых рас" ) 
{
    Race *race = raceManager->find(name);
    if (race->isPC())
        return race->getPC()->getMinAlign();
    else
        return ALIGN_EVIL;
}

NMI_GET( RaceWrapper, maxAlign, "верхнее значение диапазона натуры или 1000 для неигровых рас" ) 
{
    Race *race = raceManager->find(name);
    if (race->isPC())
        return race->getPC()->getMaxAlign();
    else
        return ALIGN_GOOD;
}


/*----------------------------------------------------------------------
 * Liquid
 *----------------------------------------------------------------------*/
NMI_INIT(LiquidWrapper, "liquid, жидкость");

LiquidWrapper::LiquidWrapper( const DLString &n )
                  : name( n )
{
}

Scripting::Register LiquidWrapper::wrap( const DLString &name )
{
    if (!liquidManager->findExisting(name))
        throw Scripting::Exception("Liquid not found");

    LiquidWrapper::Pointer hw( NEW, name );

    Scripting::Object *sobj = &Scripting::Object::manager->allocate( );
    sobj->setHandler( hw );

    return Scripting::Register( sobj );
}

Liquid * LiquidWrapper::getTarget() const
{
    Liquid *liq = liquidManager->find(name);
    if (!liq)
        throw Scripting::Exception("Liquid not found");
    return liq;
}

NMI_INVOKE( LiquidWrapper, api, "(): печатает этот api" )
{
    ostringstream buf;

    Scripting::traitsAPI<LiquidWrapper>( buf );
    return Scripting::Register( buf.str( ) );
}


NMI_GET( LiquidWrapper, name, "английское название" ) 
{
    return getTarget()->getName( );
}
NMI_GET( LiquidWrapper, short_descr, "русское название с цветами и падежами" )
{
    return getTarget()->getShortDescr( );
}
NMI_INVOKE( LiquidWrapper, getShort, "(lang): название с цветами и падежами на языке lang (0=en,1=ru,2=ua)" )
{
    return Scripting::Register( getTarget()->getShortDescr( argnum2lang(args, 1) ) );
}
NMI_GET( LiquidWrapper, color, "прилагательное цвета с падежами" )
{
    return getTarget()->getColor( );
}
NMI_INVOKE( LiquidWrapper, getColor, "(lang): прилагательное цвета с падежами на языке lang (0=en,1=ru,2=ua)" )
{
    return Scripting::Register( getTarget()->getColor( argnum2lang(args, 1) ) );
}
NMI_GET( LiquidWrapper, sip_size, "размер глотка" ) 
{
    return getTarget()->getSipSize( );
}
NMI_GET( LiquidWrapper, flags, "флаги жидкости (таблица .tables.liquid_flags)" ) 
{
    return Scripting::Register( (int)getTarget()->getFlags( ).getValue( ) );;
}
NMI_GET( LiquidWrapper, index, "внутренний порядковый номер" ) 
{
    return getTarget()->getIndex( );
}
NMI_GET( LiquidWrapper, hunger, "как хорошо утоляет голод" ) 
{
    return getTarget()->getDesires( )[desire_hunger];
}
NMI_GET( LiquidWrapper, thirst, "как хорошо утоляет жажду" ) 
{
    return getTarget()->getDesires( )[desire_thirst];
}
NMI_GET( LiquidWrapper, full, "как хорошо насыщает" ) 
{
    return getTarget()->getDesires( )[desire_full];
}
NMI_INVOKE( LiquidWrapper, isBooze, "алкоголь ли это" ) 
{
    return getTarget()->getFlags().isSet(LIQF_BEER|LIQF_LIQUOR|LIQF_WINE);
}

/*----------------------------------------------------------------------
 * Liquid
 *----------------------------------------------------------------------*/
NMI_INIT(WearlocWrapper, "wearlocation, слот экипировки");

WearlocWrapper::WearlocWrapper( const DLString &n )
                  : name( n )
{
}

Scripting::Register WearlocWrapper::wrap( const DLString &name )
{
    if (!wearlocationManager->findExisting(name))
        throw Scripting::Exception("Wearloc not found");

    WearlocWrapper::Pointer hw( NEW, name );

    Scripting::Object *sobj = &Scripting::Object::manager->allocate( );
    sobj->setHandler( hw );

    return Scripting::Register( sobj );
}

Wearlocation * WearlocWrapper::getTarget() const
{
    Wearlocation *wl = wearlocationManager->find(name);
    if (!wl)
        throw Scripting::Exception("Wearloc not found");
    return wl;
}

NMI_INVOKE( WearlocWrapper, api, "(): печатает этот api" )
{
    ostringstream buf;

    Scripting::traitsAPI<WearlocWrapper>( buf );
    return Scripting::Register( buf.str( ) );
}

NMI_GET( WearlocWrapper, name, "английское название" ) 
{
    return getTarget()->getName( );
}

NMI_GET( WearlocWrapper, ribName, "название слота с падежами" ) 
{
    return getTarget()->getRibName();
}

NMI_INVOKE( WearlocWrapper, getRibName, "(lang): название слота с падежами (как ribName) на языке lang (0=en,1=ru,2=ua)" )
{
    return Scripting::Register( getTarget()->getRibName( argnum2lang(args, 1) ) );
}

NMI_GET( WearlocWrapper, nameRus, "название слота с падежами (то же что ribName)" ) 
{
    return getTarget()->getRussianName();
}

NMI_GET( WearlocWrapper, purpose, "описание Надевается на..." )
{
    return getTarget()->getPurpose();
}

NMI_INVOKE( WearlocWrapper, getPurpose, "(lang): описание на языке lang (0=en,1=ru,2=ua)" )
{
    return Scripting::Register( getTarget()->getPurpose( argnum2lang(args, 1) ) );
}


/*----------------------------------------------------------------------
 * Material
 *----------------------------------------------------------------------*/
NMI_INIT(MaterialWrapper, "material, материал(ы)");

MaterialWrapper::MaterialWrapper( const DLString &n )
                        : names(n)
{
}

Scripting::Register MaterialWrapper::wrap( const DLString &names )
{
    MaterialWrapper::Pointer mw( NEW, names );

    Scripting::Object *sobj = &Scripting::Object::manager->allocate( );
    sobj->setHandler( mw );

    return Scripting::Register( sobj );
}

material_t * MaterialWrapper::getTarget() const
{
    // TODO
    return 0;
}

NMI_INVOKE( MaterialWrapper, api, "(): печатает этот api" )
{
    ostringstream buf;
    
    Scripting::traitsAPI<MaterialWrapper>( buf );
    return Scripting::Register( buf.str( ) );
}

NMI_GET( MaterialWrapper, name, "английские названия" ) 
{
    return names;
}

NMI_GET( MaterialWrapper, nameRus, "русские названия с падежами" )
{
    return material_rname(names.c_str());
}

NMI_GET( MaterialWrapper, nameUa, "украинские названия с падежами (откат на русский, если пусто)" )
{
    return material_uaname(names.c_str());
}

NMI_GET( MaterialWrapper, wood, "среди материалов есть дерево" )
{
    return Register( material_is_typed( names.c_str(), MAT_WOOD ) );
}

NMI_GET( MaterialWrapper, metal, "среди материалов есть металл" )
{
    return Register( material_is_typed( names.c_str(), MAT_METAL ) );
}

NMI_GET( MaterialWrapper, cloth, "среди материалов есть ткань" )
{
    return Register( material_is_typed( names.c_str(), MAT_CLOTH ) );
}

NMI_GET( MaterialWrapper, leather, "среди материалов есть кожа" )
{
    return Register( material_is_typed( names.c_str(), MAT_LEATHER ) );
}

NMI_GET( MaterialWrapper, mineral, "среди материалов есть камень или минерал" )
{
    return Register( material_is_typed( names.c_str(), MAT_MINERAL ) );
}

NMI_GET( MaterialWrapper, gem, "среди материалов есть драгоценный камень" )
{
    return Register( material_is_typed( names.c_str(), MAT_GEM ) );
}

NMI_GET( MaterialWrapper, organic, "материал органического происхождения" )
{
    return Register( material_is_typed( names.c_str(), MAT_ORGANIC ) );
}

NMI_GET( MaterialWrapper, burns, "сколько тиков горит (-1 если тушит огонь)" )
{
    return Register( material_burns( names.c_str() ) );
}

NMI_GET( MaterialWrapper, hardness, "средняя твердость материалов (-1 неразрушим, 0 жидкость/газ)" )
{
    return Register( material_hardness( names.c_str() ) );
}

NMI_GET( MaterialWrapper, rho, "средняя плотность материалов" )
{
    return Register( material_rho( names.c_str() ) );
}

NMI_GET( MaterialWrapper, swims, "как плавает: 2=никогда не утонет; 1=тут же утонет; 0=будет зависеть от предмета" )
{
    return Register( material_swims( names.c_str() ) );
}

NMI_GET( MaterialWrapper, indestructible, "среди материалов есть неуничтожимый (dragonskin, platinum)" )
{
    return Register( material_is_flagged(names.c_str(), MAT_INDESTR) );
}

NMI_GET( MaterialWrapper, tough, "среди материалов есть особо прочный (mithril etc.)" )
{
    return Register( material_is_flagged(names.c_str(), MAT_TOUGH) );
}

/*----------------------------------------------------------------------
 * Clan
 *----------------------------------------------------------------------*/
NMI_INIT(ClanWrapper, "clan, клан");

ClanWrapper::ClanWrapper( const DLString &n )
                  : name( n )
{
}

Scripting::Register ClanWrapper::wrap( const DLString &name )
{
    ClanWrapper::Pointer hw( NEW, name );

    Scripting::Object *sobj = &Scripting::Object::manager->allocate( );
    sobj->setHandler( hw );

    return Scripting::Register( sobj );
}

NMI_INVOKE( ClanWrapper, api, "(): печатает этот api" )
{
    ostringstream buf;
    
    Scripting::traitsAPI<ClanWrapper>( buf );
    return Scripting::Register( buf.str( ) );
}


NMI_GET( ClanWrapper, name, "английское название" ) 
{
    return clanManager->find( name )->getName( );
}
NMI_GET( ClanWrapper, nameRus, "русское название с цветами и падежами" )
{
    return clanManager->find( name )->getRussianName( );
}

NMI_GET( ClanWrapper, nameUa, "украинское название с цветами и падежами (пусто, если нет - откати на nameRus)" )
{
    return clanManager->find( name )->getUkrainianName( );
}
NMI_GET( ClanWrapper, index, "внутренний порядковый номер" ) 
{
    return clanManager->find( name )->getIndex( );
}
NMI_GET( ClanWrapper, color, "буква цвета" ) 
{
    return clanManager->find( name )->getColor( );
}
NMI_GET( ClanWrapper, dispersed, "true для разрозненных кланов (одиночки,изгои,внеклановые)" ) 
{
    return clanManager->find(name)->isDispersed();
}
NMI_GET( ClanWrapper, hidden, "true для скрытого клана: посторонние не видят его в who/whois" )
{
    return clanManager->find(name)->isHidden();
}
NMI_INVOKE( ClanWrapper, displayName, "(lang): название клана на языке lang (0=en,1=ru,2=ua), как в clan list" )
{
    return clanManager->find( name )->getNameFor( argnum2lang( args, 1 ) );
}
NMI_INVOKE( ClanWrapper, shortName, "(lang): короткое название клана на языке lang (0=en,1=ru,2=ua)" )
{
    return clanManager->find( name )->getShortFor( argnum2lang( args, 1 ) );
}
NMI_INVOKE( ClanWrapper, longName, "(lang): длинное название клана со ссылкой на справку, на языке lang (0=en,1=ru,2=ua)" )
{
    return clanManager->find( name )->getLongNameFor( argnum2lang( args, 1 ) );
}
NMI_GET( ClanWrapper, removable, "true, если из клана можно выйти или быть выгнанным" )
{
    const ClanMembership *m = clanManager->find( name )->getMembership( );
    return m ? m->removable.getValue( ) : false;
}
NMI_GET( ClanWrapper, joinMinLevel, "минимальный уровень для вступления (0 -- без ограничения)" )
{
    const ClanMembership *m = clanManager->find( name )->getMembership( );
    return m ? m->minLevel.getValue( ) : 0;
}
NMI_GET( ClanWrapper, joinMode, "как вступают в клан до реформы: never (только боги) или always (сразу)" )
{
    const ClanMembership *m = clanManager->find( name )->getMembership( );
    return m ? petition_table.name( m->mode.getValue( ) ) : DLString( "never" );
}
NMI_GET( ClanWrapper, recallVnum, "vnum комнаты для кланвозврата" )
{
    return clanManager->find( name )->getRecallVnum();
}
NMI_INVOKE( ClanWrapper, canInduct, "(pc): true если клан может принять этого игрока в свои ряды. Для гейтов автоквестов (напр. kidnap dragon = .Clan(\"knight\").canInduct(ch))" )
{
    Character *ch = argnum2character( args, 1 );
    if (!ch || ch->is_npc( ))
        return Register( (int)false );
    return clanManager->find( name )->canInduct( ch->getPC( ) );
}

NMI_GET( ClanWrapper, reformed, "true для кланов после реформы: ранги растут сами, лидер и рекрутеры -- флаги" )
{
    return clan_is_reformed( *clanManager->find( name ) );
}

/** Names of players (online and offline) that pass the filter, for the clan wrapper lists below. */
template <typename Filter>
static Register clan_player_names( Filter filter )
{
    RegList::Pointer rc(NEW);

    for (auto &p: PCharacterManager::getPCM( ))
        if (filter( p.second ))
            rc->push_back( Register( p.second->getName( ) ) );

    return ::wrap( rc );
}

NMI_INVOKE( ClanWrapper, members, "(): список имен всех членов клана, онлайн и офлайн" )
{
    const Clan &clan = *clanManager->find( name );
    return clan_player_names( [&clan]( PCMemoryInterface *pcm ) {
        return pcm->getClan( ) == clan;
    } );
}

NMI_INVOKE( ClanWrapper, formerMembers, "(): имена тех, кто состоял в клане и ушел (с замороженным рангом)" )
{
    const Clan &clan = *clanManager->find( name );
    return clan_player_names( [&clan]( PCMemoryInterface *pcm ) {
        return pcm->getClan( ) != clan && clan_record( pcm, clan.getName( ), false ) != 0;
    } );
}

NMI_INVOKE( ClanWrapper, recruiters, "(): имена рекрутеров клана после реформы (без лидера)" )
{
    const Clan &clan = *clanManager->find( name );
    return clan_player_names( [&clan]( PCMemoryInterface *pcm ) {
        return pcm->getClan( ) == clan && clan_office( pcm ) == CLAN_OFFICE_RECRUITER;
    } );
}

NMI_GET( ClanWrapper, leaderName, "имя лидера клана после реформы или null" )
{
    const Clan &clan = *clanManager->find( name );

    for (auto &p: PCharacterManager::getPCM( ))
        if (p.second->getClan( ) == clan && clan_office( p.second ) == CLAN_OFFICE_LEADER)
            return Register( p.second->getName( ) );

    return Register( );
}

NMI_GET( ClanWrapper, enemies, "список (List) кланов-врагов (структуры .Clan) из профиля этого клана; связь односторонняя, для взаимной вражды проверяй оба клана" )
{
    Clan *clan = clanManager->find( name );
    RegList::Pointer rc( NEW );

    for (int i = 0; i < clanManager->size( ); i++) {
        Clan *other = clanManager->find( i );
        if (other && other->isValid( ) && clan->isEnemy( *other ))
            rc->push_back( ClanWrapper::wrap( other->getName( ) ) );
    }

    return ::wrap( rc );
}

static PCMemoryInterface * arg2player( const RegisterList &args, int num )
{
    PCMemoryInterface *pcm = PCharacterManager::find( argnum2string( args, num ) );
    if (!pcm)
        throw Scripting::Exception( "player not found" );
    return pcm;
}

static void clan_membership_changed( PCMemoryInterface *pcm )
{
    if (PCharacter *pc = pcm->getPlayer( ))
        pc->updateSkills( );

    PCharacterManager::saveMemory( pcm );
}

NMI_INVOKE( ClanWrapper, induct, "(name): принять игрока в клан без проверок и сообщений; реформированный клан вернет замороженный ранг. Возвращает ранг" )
{
    PCMemoryInterface *pcm = arg2player( args, 1 );

    clan_induct( pcm, *clanManager->find( name ) );
    clan_membership_changed( pcm );
    return Register( (int)pcm->getClanLevel( ) );
}

NMI_GET( ClanWrapper, goldCap, "потолок золота в казне клана после реформы" )
{
    return clan_gold_cap( *clanManager->find( name ) );
}

NMI_INVOKE( ClanWrapper, bankAdd, "(gold, silver, qp): изменить казну на эти суммы, все или ничего; вернет причину отказа или пустую строку" )
{
    return clan_bank_add( *clanManager->find( name ),
                          argnum2number( args, 1 ), argnum2number( args, 2 ), argnum2number( args, 3 ) );
}

NMI_INVOKE( ClanWrapper, rankTable, "(rank): для клана после реформы -- cap (макс. % скилла), levelBonus (доп. уровни), power (% силы), donationStep (qp за этот ранг 1-4), tenureHours (часы стажа для ранга 5-8)" )
{
    const Clan &clan = *clanManager->find( name );
    int rank = argnum2number( args, 1 );

    Register tableReg = Register::handler<IdContainer>();
    IdContainer *table = tableReg.toHandler().getDynamicPointer<IdContainer>();

    table->setField( Scripting::IdRef("cap"), clan_rank_cap( clan, rank ) );
    table->setField( Scripting::IdRef("levelBonus"), clan_rank_level_bonus( clan, rank ) );
    table->setField( Scripting::IdRef("power"), clan_rank_power( clan, rank ) );
    table->setField( Scripting::IdRef("donationStep"), clan_donation_step( rank ) );
    table->setField( Scripting::IdRef("tenureHours"), clan_tenure_hours( rank ) );
    return tableReg;
}

NMI_GET( ClanWrapper, catalog, "каталог клана после реформы: id -> type, price, prerequisite, nameEn, nameRu, nameUa, owned" )
{
    Clan &clan = *clanManager->find( name );
    Register catalogReg = Register::handler<RegContainer>();
    RegContainer *catalog = catalogReg.toHandler().getDynamicPointer<RegContainer>();

    if (!clan.getMembership( ))
        return catalogReg;

    for (auto &i: clan.getMembership( )->catalog) {
        Register itemReg = Register::handler<IdContainer>();
        IdContainer *item = itemReg.toHandler().getDynamicPointer<IdContainer>();

        item->setField( Scripting::IdRef("type"), i.second.type.getValue( ) );
        item->setField( Scripting::IdRef("price"), i.second.price.getValue( ) );
        item->setField( Scripting::IdRef("prerequisite"), i.second.prerequisite.getValue( ) );
        item->setField( Scripting::IdRef("nameEn"), i.second.nameEn.getValue( ) );
        item->setField( Scripting::IdRef("nameRu"), i.second.nameRu.getValue( ) );
        item->setField( Scripting::IdRef("nameUa"), i.second.nameUa.getValue( ) );
        item->setField( Scripting::IdRef("owned"), clan_owns( clan, i.first ) );
        catalog->setField( i.first, itemReg );
    }

    return catalogReg;
}

NMI_GET( ClanWrapper, purchases, "купленное кланом: id -> time, buyer, price" )
{
    Clan &clan = *clanManager->find( name );
    Register purchasesReg = Register::handler<RegContainer>();
    RegContainer *purchases = purchasesReg.toHandler().getDynamicPointer<RegContainer>();

    if (!clan.getData( ))
        return purchasesReg;

    for (auto &p: clan.getData( )->purchases) {
        Register itemReg = Register::handler<IdContainer>();
        IdContainer *item = itemReg.toHandler().getDynamicPointer<IdContainer>();

        item->setField( Scripting::IdRef("time"), (int)p.second.time.getValue( ) );
        item->setField( Scripting::IdRef("buyer"), p.second.buyer.getValue( ) );
        item->setField( Scripting::IdRef("price"), p.second.price.getValue( ) );
        purchases->setField( p.first, itemReg );
    }

    return purchasesReg;
}

NMI_INVOKE( ClanWrapper, owns, "(id): true если клан купил этот пункт каталога" )
{
    return clan_owns( *clanManager->find( name ), argnum2string( args, 1 ) );
}

NMI_INVOKE( ClanWrapper, purchase, "(id, buyerName): купить пункт каталога за кп казны; вернет причину отказа или пустую строку" )
{
    Clan &clan = *clanManager->find( name );
    DLString error = clan_purchase( clan, argnum2string( args, 1 ), argnum2string( args, 2 ) );

    // Unlocked skills show up at once for members online.
    if (error.empty( ))
        for (auto &p: PCharacterManager::getPCM( ))
            if (p.second->getClan( ) == clan && p.second->getPlayer( ))
                p.second->getPlayer( )->updateSkills( );

    return error;
}

NMI_INVOKE( ClanWrapper, donate, "(name, qp): взнос кп игрока в свой клан после реформы (ранги 1-4 за 1к/2к/4к/8к); вернет причину отказа или пустую строку" )
{
    PCMemoryInterface *pcm = arg2player( args, 1 );

    if (pcm->getClan( ) != *clanManager->find( name ))
        throw Scripting::Exception( pcm->getName( ) + " is not in clan " + name );

    return clan_donate( pcm, argnum2number( args, 2 ) );
}

NMI_INVOKE( ClanWrapper, expel, "(name[, bySelf]): вывести игрока из этого клана без сообщений, ранг замораживается" )
{
    PCMemoryInterface *pcm = arg2player( args, 1 );
    bool bySelf = args.size( ) > 1 && argnum( args, 2 ).toBoolean( );

    if (pcm->getClan( ) != *clanManager->find( name ))
        throw Scripting::Exception( pcm->getName( ) + " is not in clan " + name );

    clan_remove( pcm, bySelf );
    clan_membership_changed( pcm );
    return Register( );
}

static ClanArea::Pointer get_clan_area(const DLString &clanName)
{
    ClanArea::Pointer null;
    area_file *clanHall = clanManager->findClanHall(clanName);

    if (!clanHall)
        return null;

    if (!clanHall->area->behavior)
        return null;

    return clanHall->area->behavior.getDynamicPointer<ClanArea>( );
}

NMI_GET( ClanWrapper, itemVnum , "vnum святыни (или 0)") 
{ 
    ClanArea::Pointer clanArea = get_clan_area(name);
    if (!clanArea)
        return 0;
    else 
        return Register( clanArea->itemVnum );
}

NMI_GET( ClanWrapper, hasRelic, "true, если святыня клана стоит на своем алтаре (клан в силе)")
{
    ClanData *data = clanManager->find( name )->getData( );
    return Register( data != 0 && data->hasItem( ) );
}

NMI_GET( ClanWrapper, altarVnum , "vnum алтаря (или 0)")
{ 
    ClanArea::Pointer clanArea = get_clan_area(name);
    if (!clanArea)
        return 0;
    else 
        return Register( clanArea->altarVnum );
}

NMI_GET( ClanWrapper, roomVnum , "vnum алтарной комнаты (или 0)") 
{ 
    ClanArea::Pointer clanArea = get_clan_area(name);
    if (!clanArea)
        return 0;
    else 
        return Register( clanArea->roomVnum );
}

NMI_GET( ClanWrapper, invitationVnum , "vnum приглашения в клан (или 0)") 
{ 
    ClanArea::Pointer clanArea = get_clan_area(name);
    if (!clanArea)
        return 0;
    else 
        return Register( clanArea->invitationVnum );
}


NMI_GET( ClanWrapper, keyVnum , "vnum ключа от алтаря (или 0)") 
{ 
    ClanArea::Pointer clanArea = get_clan_area(name);
    if (!clanArea)
        return 0;
    else 
        return Register( clanArea->keyVnum );
}

NMI_GET( ClanWrapper, bookVnum , "vnum секретной книги (или 0)") 
{ 
    ClanArea::Pointer clanArea = get_clan_area(name);
    if (!clanArea)
        return 0;
    else 
        return Register( clanArea->bookVnum );
}

NMI_GET( ClanWrapper, gold, "золотых монет в банке клана" )
{
    Clan *clan = clanManager->find( name );
    if (!clan->getData( ) || !clan->getData( )->getBank( ))
        return Register( 0 );
    return Register( clan->getData( )->getBank( )->gold.getValue( ) );
}

NMI_GET( ClanWrapper, silver, "серебряных монет в банке клана" )
{
    Clan *clan = clanManager->find( name );
    if (!clan->getData( ) || !clan->getData( )->getBank( ))
        return Register( 0 );
    return Register( clan->getData( )->getBank( )->silver.getValue( ) );
}

NMI_GET( ClanWrapper, diamonds, "бриллиантов в банке клана" )
{
    Clan *clan = clanManager->find( name );
    if (!clan->getData( ) || !clan->getData( )->getBank( ))
        return Register( 0 );
    return Register( clan->getData( )->getBank( )->diamonds.getValue( ) );
}

NMI_GET( ClanWrapper, questpoints, "квестовых единиц в банке клана" )
{
    Clan *clan = clanManager->find( name );
    if (!clan->getData( ) || !clan->getData( )->getBank( ))
        return Register( 0 );
    return Register( clan->getData( )->getBank( )->questpoints.getValue( ) );
}

static const char *diplomacy_names [] = {
    "alliance",
    "peace",
    "truce",
    "distrust",
    "aggression",
    "war",
    "subordination",
    "oppress",
    "none"
};

static const int diplomacy_count = sizeof(diplomacy_names) / sizeof(char *);

static int diplomacy_number( Clan *clan, Clan *otherClan )
{
    if (!otherClan || !clan)
        throw Scripting::Exception( "No such clan" );
    
    if (!clan->hasDiplomacy( ) || !otherClan->hasDiplomacy( ))
        return diplomacy_count - 1;

    int dnum = clan->getData( )->getDiplomacy( otherClan );
    return URANGE( 0, dnum, diplomacy_count - 1 );
}

NMI_INVOKE( ClanWrapper, diplomacy, "(clan): англ название дипломатии с кланом clan (clan dip list)" ) 
{
    DLString otherName;
    const Register &arg = get_unique_arg( args );

    if (arg.type == Register::STRING)
        otherName = arg.toString( );
    else 
        otherName = wrapper_cast<ClanWrapper>( arg )->name;

    return diplomacy_names
              [ diplomacy_number( clanManager->find( name ),
                                  clanManager->findExisting( otherName ) )
              ];
}

static Clan * arg2clan( const RegisterList &args, int num )
{
    const Register &arg = argnum( args, num );
    DLString otherName;

    if (arg.type == Register::STRING)
        otherName = arg.toString( );
    else
        otherName = wrapper_cast<ClanWrapper>( arg )->name;

    Clan *clan = clanManager->findExisting( otherName );
    if (!clan)
        throw Scripting::Exception( "No such clan" );
    return clan;
}

// Both sides of a treaty must take part in diplomacy and have stored data.
static ClanData * diplomacy_data( Clan *clan )
{
    if (!clan->hasDiplomacy( ) || !clan->getData( ))
        throw Scripting::Exception( "clan " + clan->getName( ) + " has no diplomacy" );
    return clan->getData( );
}

// Treaties a clan can hold: alliance (0) to oppression (7).
static int arg2treaty( const RegisterList &args, int num )
{
    int dip = argnum2number( args, num );
    if (dip < 0 || dip >= diplomacy_count - 1)
        throw Scripting::Exception( "treaty level out of range" );
    return dip;
}

NMI_GET( ClanWrapper, hasDiplomacy, "true, если клан участвует в дипломатии" )
{
    Clan *clan = clanManager->find( name );
    return Register( clan->hasDiplomacy( ) && clan->getData( ) != 0 );
}

NMI_INVOKE( ClanWrapper, diplomacyLevel, "(clan): номер дипломатии с кланом clan, от 0 (альянс) до 7; 8, если у кого-то из двоих нет дипломатии" )
{
    Clan *clan = clanManager->find( name );
    Clan *other = arg2clan( args, 1 );

    if (!clan->getData( ) || !other->getData( ))
        return Register( diplomacy_count - 1 );
    return Register( diplomacy_number( clan, other ) );
}

NMI_INVOKE( ClanWrapper, proposition, "(clan): номер дипломатии, которую клан clan предлагает этому; без предложения равен текущей" )
{
    Clan *other = arg2clan( args, 1 );
    return Register( diplomacy_data( clanManager->find( name ) )->getProposition( other ) );
}

NMI_INVOKE( ClanWrapper, setTreaty, "(clan, level): установить дипломатию level (0-7) между этим кланом и clan с обеих сторон, предложения сбрасываются" )
{
    Clan *clan = clanManager->find( name );
    Clan *other = arg2clan( args, 1 );
    int dip = arg2treaty( args, 2 );
    ClanData *mine = diplomacy_data( clan );
    ClanData *theirs = diplomacy_data( other );

    mine->setDiplomacy( other, dip );
    mine->setProposition( other, dip );
    mine->save( );

    theirs->setDiplomacy( clan, dip );
    theirs->setProposition( clan, dip );
    theirs->save( );
    return Register( );
}

NMI_INVOKE( ClanWrapper, offer, "(clan, level): предложить клану clan дипломатию level (0-7) от имени этого клана; действующая не меняется" )
{
    Clan *clan = clanManager->find( name );
    Clan *other = arg2clan( args, 1 );
    int dip = arg2treaty( args, 2 );

    diplomacy_data( clan );
    ClanData *theirs = diplomacy_data( other );

    theirs->setProposition( clan, dip );
    theirs->save( );
    return Register( );
}

NMI_INVOKE( ClanWrapper, title, "(ch[, lang]): клановый титул для онлайн или офлайн персонажа; с lang (0=en,1=ru,2=ua) -- звание на языке зрителя (падает на русский, если английской формы нет)" )
{
    PCMemoryInterface *pci = argnum2memory(args, 1);
    return clanManager->find(name)->getTitle(pci, argnum2lang(args, 2));
}

NMI_INVOKE( ClanWrapper, rankTitle, "(rank, sex, lang[, profession]): звание ранга без персонажа (clan rank list); profession -- имя профессии строкой, нужно только кланам с титулами по классам, иначе берется 'all'. Пустая строка вне диапазона" )
{
    const ClanTitles *titles = clanManager->find( name )->getTitles( );
    if (!titles)
        return DLString::emptyString;

    DLString profession;
    if (args.size( ) >= 4)
        profession = argnum2string( args, 4 );

    return titles->buildFor( argnum2number( args, 1 ), argnum2number( args, 2 ),
                             argnum2lang( args, 3 ), profession );
}

/*----------------------------------------------------------------------
 * CraftProfession
 *----------------------------------------------------------------------*/
NMI_INIT(CraftProfessionWrapper, "craftprofession, дополнительная профессия");

CraftProfessionWrapper::CraftProfessionWrapper( const DLString &n )
                  : name( n )
{
}

CraftProfession * CraftProfessionWrapper::getTarget() const
{
    CraftProfession::Pointer prof = craftProfessionManager->get(name);
    if (!prof)
        throw Scripting::Exception("Profession not found");
    return *prof;
}

NMI_INVOKE( CraftProfessionWrapper, api, "(): печатает этот api" )
{
    ostringstream buf;
    
    Scripting::traitsAPI<CraftProfessionWrapper>( buf );
    return Scripting::Register( buf.str( ) );
}

NMI_GET( CraftProfessionWrapper, name, "английское название" ) 
{
    return getTarget()->getName( );
}

NMI_GET( CraftProfessionWrapper, nameRus, "русское название с падежами" ) 
{
    return getTarget()->getRusName( );
}

NMI_GET( CraftProfessionWrapper, nameMlt, "название во множественном числе с падежами" ) 
{
    return getTarget()->getMltName( );
}

NMI_INVOKE( CraftProfessionWrapper, setLevel, "(ch, level): установить персонажу уровень мастерства в этой профессии" )
{
    if (args.size( ) != 2)
        throw Scripting::NotEnoughArgumentsException( );
    
    PCharacter *ch = arg2player(args.front());
    int level = args.back().toNumber();
    getTarget()->setLevel(ch, level);
    return Scripting::Register();
}

NMI_INVOKE( CraftProfessionWrapper, getLevel, "(ch): получить уровень мастерства персонажа в этой профессии" )
{
    PCharacter *ch = args2player(args);
    return getTarget()->getLevel(ch);
}

NMI_INVOKE( CraftProfessionWrapper, getTotalExp, "(ch): суммарный опыт персонажа в этой профессии" )
{
    PCharacter *ch = args2player(args);
    return getTarget()->getCalculator(ch)->totalExp();
}

NMI_INVOKE( CraftProfessionWrapper, getExpToLevel, "(ch): кол-во опыта до следующего уровня мастерства в этой профессии, 0 на максимальном уровне" )
{
    PCharacter *ch = args2player(args);
    // Mirror oscore: at max level there is no next level to earn toward.
    if (getTarget()->getLevel(ch) >= getTarget()->getMaxLevel())
        return 0;
    return getTarget()->getCalculator(ch)->expToLevel();
}

NMI_INVOKE( CraftProfessionWrapper, gainExp, "(ch, exp): заработать очков опыта в этой профессии" )
{
    if (args.size( ) != 2)
        throw Scripting::NotEnoughArgumentsException( );
    
    PCharacter *ch = arg2player(args.front());
    int exp = args.back().toNumber();
    getTarget()->gainExp(ch, exp);
    return Scripting::Register();
}

/*----------------------------------------------------------------------
 * Bonus
 *----------------------------------------------------------------------*/
NMI_INIT(BonusWrapper, "bonus, календарный или религиозный бонус");

BonusWrapper::BonusWrapper( const DLString &n )
                  : name( n )
{
}

Bonus * BonusWrapper::getTarget() const
{
    Bonus::Pointer bonus = bonusManager->findExisting(name);
    if (!bonus)
        throw Scripting::Exception("Bonus not found");
    return *bonus;
}

NMI_INVOKE( BonusWrapper, api, "(): печатает этот api" )
{
    ostringstream buf;
    
    Scripting::traitsAPI<BonusWrapper>( buf );
    return Scripting::Register( buf.str( ) );
}

NMI_GET( BonusWrapper, name, "английское название" ) 
{
    return getTarget()->getName( );
}

NMI_GET( BonusWrapper, nameRus, "русское название" ) 
{
    return getTarget()->getRussianName( );
}

NMI_GET( BonusWrapper, color, "буква цвета в календаре" ) 
{
    return getTarget()->getColor();
}


NMI_INVOKE( BonusWrapper, active, "([ch]): вернет true если бонус сейчас активен; без ch -- только календарный, для всех")
{
    PCharacter *ch = args.empty() ? NULL : argnum2player(args, 1);
    return getTarget()->isActive(ch, time_info);
}

NMI_INVOKE( BonusWrapper, checkAndReport, "(ch): вернет true если бонус активен для ch, попутно напечатав ch сообщение о его срабатывании")
{
    Character *ch = argnum2character(args, 1);
    return bonus_check_and_report(*getTarget(), ch);
}

NMI_INVOKE( BonusWrapper, give, "(ch,days): дать бонус на days дней. Вернет true, если присвоено успешно.")
{
    PCharacter *ch = argnum2player(args, 1);
    long today = day_of_epoch(time_info);
    long end = today + argnum2number(args, 2);

    if (end < today)
        throw Scripting::Exception("end day cannot be negative");

    PCBonusData &data = ch->getBonuses().get(getTarget()->getIndex());
    // Do nothing for active bonuses.
    if (data.start <= today && today <= data.end)
        return Register(false);

    data.start = today;
    data.end = end;
    return Register(true);
}


NMI_INVOKE( BonusWrapper, remove, "(ch): очистить бонус у персонажа. Вернет true, если было что очищать.")
{
    PCharacter *ch = argnum2player(args, 1);
    PCBonusData &data = ch->getBonuses().get(getTarget()->getIndex());

    if (data.isValid()) {
        data.start = -1;
        data.end = -1;
        return Register(true);
    }

    return Register(false);
}

/*----------------------------------------------------------------------
 * Religion
 *----------------------------------------------------------------------*/
NMI_INIT(ReligionWrapper, "reglion, религия");

ReligionWrapper::ReligionWrapper( const DLString &n )
                  : name( n )
{
}

DefaultReligion * ReligionWrapper::getTarget() const
{
    Religion *rel = religionManager->findExisting(name);
    if (!rel)
        throw Scripting::Exception("Religion not found");

    DefaultReligion *religion = dynamic_cast<DefaultReligion *>(rel);
    if (!religion)
        throw Scripting::Exception("Religion not found");

    return religion;
}

NMI_INVOKE( ReligionWrapper, api, "(): печатает этот api" )
{
    ostringstream buf;
    
    Scripting::traitsAPI<ReligionWrapper>( buf );
    return Scripting::Register( buf.str( ) );
}

NMI_GET( ReligionWrapper, name, "английское название с маленькой буквы" ) 
{
    return getTarget()->getName( );
}

NMI_GET( ReligionWrapper, nameRus, "русское название с падежами" )
{
    return getTarget()->getRussianName( );
}

NMI_GET( ReligionWrapper, nameUa, "украинское название с падежами (пусто, если нет - откати на nameRus)" )
{
    return getTarget()->getNameUa( );
}

NMI_GET( ReligionWrapper, shortDescr, "английское название с большой буквы" ) 
{
    return getTarget()->getShortDescr( );
}

NMI_GET( ReligionWrapper, description, "описание (бог чего именно)" )
{
    return getTarget()->getDescription( );
}

NMI_INVOKE( ReligionWrapper, getDescription, "(lang): описание на языке lang (0=en,1=ru,2=ua)" )
{
    return Scripting::Register( getTarget()->getDescription( argnum2lang(args, 1) ) );
}

NMI_GET( ReligionWrapper, sex, "пол божества (таблица .tables.sex_table)" ) 
{
    return Register((int)getTarget()->getSex());
}

NMI_GET( ReligionWrapper, followerSex, "пол последователей или either, если любой (таблица .tables.sex_table)" ) 
{
    return Register((int)getTarget()->followerSex.getValue());
}

NMI_GET( ReligionWrapper, paths, "Пути божества: ключи через пробел (light dark reason rage order chaos nature society freedom) или пустая строка" ) 
{
    return Register(getTarget()->paths.getValue());
}

NMI_GET( ReligionWrapper, tattooVnum, "vnum объекта-знака религии" ) 
{
    return Register(getTarget()->tattooVnum);
}

NMI_GET( ReligionWrapper, flags, "флаги религий (таблица .tables.religion_flags)" ) 
{
    return Register((int)getTarget()->flags.getValue());
}

NMI_GET( ReligionWrapper, align, "разрешенные натуры или 0 (таблица .tables.align_flags)" ) 
{
    return Register((int)getTarget()->align.getValue());
}

NMI_GET( ReligionWrapper, ethos, "разрешенные этосы или 0 (таблица .tables.ethos_table)" ) 
{
    return Register((int)getTarget()->ethos.getValue());
}

NMI_GET( ReligionWrapper, classes, "разрешенные классы или пустая строка (olchelp class)" ) 
{
    return Register(getTarget()->classes.toString());
}

NMI_GET( ReligionWrapper, clans, "разрешенные кланы или пустая строка (olchelp clan)" ) 
{
    return Register(getTarget()->clans.toString());
}

NMI_GET( ReligionWrapper, races, "разрешенные расы или пустая строка (olchelp race)" ) 
{
    return Register(getTarget()->races.toString());
}

NMI_GET( ReligionWrapper, minstat, "список параметров, по которым ограничено сверху" ) 
{
    DefaultReligion *target = getTarget();
    RegList::Pointer list(NEW);

    for (int i = 0; i < stat_table.size; i++)
        if (target->minstat[i] != 0)
            list->push_back(Register(stat_table.name(i)));

    return wrap(list);
}

NMI_INVOKE( ReligionWrapper, available, "(ch): НОВАЯ ЛОГИКА - доступна ли религия персонажу")
{
    Character *ch = args2character(args);
    return getTarget()->available(ch);
}

NMI_INVOKE( ReligionWrapper, reasonWhy, "(ch): НОВАЯ ЛОГИКА - причина почему недоступна или пустая строка")
{
    Character *ch = args2character(args);
    return getTarget()->reasonWhy(ch);
}

NMI_INVOKE(ReligionWrapper, patrons, "(ch): true если покровительствует расе, классу или клану персонажа")
{
    Character *ch = args2character(args);
    DefaultReligion *rel = getTarget();
    return rel->patronsRaces.isSet(ch->getRace()) 
            || rel->patronsClasses.isSet(ch->getProfession())
            || rel->patronsClans.isSet(ch->getClan());
}



/*----------------------------------------------------------------------
 * Language
 *----------------------------------------------------------------------*/
NMI_INIT(LanguageWrapper, "language, древний язык");

LanguageWrapper::LanguageWrapper( const DLString &n )
                  : name( n )
{
}

Language * LanguageWrapper::getTarget() const
{
    Language::Pointer lang = languageManager->findLanguage(name);
    if (!lang)
        throw Scripting::Exception("Language not found");
    return lang.getPointer();
}

NMI_INVOKE( LanguageWrapper, api, "(): печатает этот api" )
{
    ostringstream buf;
    
    Scripting::traitsAPI<LanguageWrapper>( buf );
    return Scripting::Register( buf.str( ) );
}

NMI_GET( LanguageWrapper, name, "английское название" ) 
{
    return getTarget()->getName( );
}

NMI_GET( LanguageWrapper, nameRus, "русское название" )
{
    return getTarget()->getRussianName( );
}

NMI_INVOKE( LanguageWrapper, getNameFor, "(lang): название языка на языке зрителя (0=en,1=ru,2=ua), падежный pad" )
{
    return Register( getTarget()->getNamePad( argnum2lang(args, 1) ) );
}

NMI_INVOKE( LanguageWrapper, word, "(): создать одноразовое слово по правилам языка")
{
    return getTarget()->createDictum();
}

NMI_INVOKE( LanguageWrapper, runEffect, "(effect, ch, target): выполнить эффект с данным именем (good, bad, bless etc) от имени ch и с целью на персонажа,себя или предмет")
{
    DLString effectName = argnum2string(args, 1);
    PCharacter *ch = argnum2player(args, 2);
    SpellTarget::Pointer effectTarget = argnum2target(args, 3);

    WordEffect::Pointer effect = getTarget()->findEffect(effectName);
    if (!effect)
        throw Scripting::Exception(effectName + " effect not found for language " + name);

    // Fenia first, as on utter (languagecommand.cpp runFeniaEffect): a bound
    // .WordEffect(lang,name).runVict / runObj replaces the C++ run() entirely.
    WrapperBase *base = effect->getWrapper();
    if (base) {
        static Scripting::IdRef runVictId("runVict"), runObjId("runObj");
        Scripting::Register prog;

        if (effectTarget->type == SpellTarget::CHAR && base->triggerFunction(runVictId, prog))
            return Register(base->call(runVictId, "CC", ch, effectTarget->victim));

        if (effectTarget->type == SpellTarget::OBJECT && base->triggerFunction(runObjId, prog))
            return Register(base->call(runObjId, "CO", ch, effectTarget->obj));
    }

    switch (effectTarget->type) {
    case SpellTarget::CHAR:
        return Register(effect->run(ch, effectTarget->victim));

    case SpellTarget::OBJECT:
        return Register(effect->run(ch, effectTarget->obj));

    default:
        throw Scripting::Exception(effectName + " invalid target, can be character or item only");
    }
}

NMI_INVOKE( LanguageWrapper, effective, "(ch): узнать процент раскачки языка у персонажа" )
{
    Character *ch = args2character(args);
    return Register( getTarget()->getEffective(ch) );
}

NMI_GET( LanguageWrapper, effects, "список слов-эффектов языка (.WordEffect), по алфавиту имен" )
{
    RegList::Pointer list(NEW);

    for (auto &epair: getTarget()->getEffects()) {
        WordEffect *effect = epair.second.getPointer();
        if (effect)
            list->push_back(WrapperManager::getThis()->getWrapper(effect));
    }

    return wrap(list);
}

NMI_INVOKE( LanguageWrapper, hinted, "(ch, dictum): true, если персонаж знает смысл слова или фразы dictum (подсказка в списке слов); false у моба" )
{
    Character *ch = argnum2character(args, 1);
    DLString dictum = argnum2string(args, 2);

    if (ch->is_npc())
        return Register(false);

    XMLAttributeLanguageHints::Pointer attr
        = ch->getPC()->getAttributes().findAttr<XMLAttributeLanguageHints>("languageHints");
    if (!attr)
        return Register(false);

    XMLAttributeLanguageHints::Hints::const_iterator h = attr->hints.find(dictum);
    return Register(h != attr->hints.end() && h->second.getValue());
}



/*----------------------------------------------------------------------
 * Exit
 *----------------------------------------------------------------------*/
NMI_INIT(ExitWrapper, "exit, выход или экстра-выход комнаты");

Scripting::Register ExitWrapper::wrap(Room *r, int d)
{
    ExitWrapper::Pointer ew(NEW);
    ew->room = WrapperManager::getThis()->getWrapper(r);
    ew->door = d;

    Scripting::Object *sobj = &Scripting::Object::manager->allocate();
    sobj->setHandler(ew);
    return Scripting::Register(sobj);
}

Scripting::Register ExitWrapper::wrap(Room *r, extra_exit_data *eexit)
{
    ExitWrapper::Pointer ew(NEW);
    ew->room = WrapperManager::getThis()->getWrapper(r);
    ew->door = -1;
    ew->keyword = String::toString(eexit->keyword);

    Scripting::Object *sobj = &Scripting::Object::manager->allocate();
    sobj->setHandler(ew);
    return Scripting::Register(sobj);
}

Room * ExitWrapper::getRoom() const
{
    return wrapper_cast<RoomWrapper>(room)->getTarget();
}

// The exit is found again on every call: OLC can delete or replace it at any
// time, and a stale handle must throw instead of touching freed memory.
void ExitWrapper::resolve(Room *&r, exit_data *&pexit, extra_exit_data *&peexit) const
{
    r = getRoom();
    pexit = 0;
    peexit = 0;

    if (door.getValue() >= 0 && door.getValue() < DIR_SOMEWHERE) {
        pexit = r->exit[door.getValue()];
    } else if (door.getValue() == -1) {
        for (auto &e: r->extra_exits)
            if (String::toString(e->keyword) == keyword.getValue()) {
                peexit = e;
                break;
            }
    }

    if (!pexit && !peexit)
        throw Scripting::Exception("Exit not found in room " + DLString(r->vnum));
}

void ExitWrapper::resolveIn(Room *r, int &doorNum, extra_exit_data *&peexit) const
{
    Room *myRoom; exit_data *pexit;
    resolve(myRoom, pexit, peexit);

    if (myRoom != r)
        throw Scripting::Exception("Exit belongs to another room " + DLString(myRoom->vnum));

    doorNum = door.getValue();
}

int & ExitWrapper::exitInfo() const
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    return peexit ? peexit->exit_info : pexit->exit_info;
}

// Like the door commands, a regular door also changes on the far side when
// that exit leads straight back here. The bits themselves are the old
// room.open/lock ones, not the commands' (open also unlocks, unlock leaves
// the door closed).
void ExitWrapper::setDoorFlags(int flags, bool fSet) const
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);

    int &info = peexit ? peexit->exit_info : pexit->exit_info;
    if (fSet)
        SET_BIT(info, flags);
    else
        REMOVE_BIT(info, flags);

    if (!pexit)
        return;

    exit_data *rev = direction_reverse(r, door.getValue());
    if (rev) {
        if (fSet)
            SET_BIT(rev->exit_info, flags);
        else
            REMOVE_BIT(rev->exit_info, flags);
    }
}

NMI_INVOKE( ExitWrapper, api, "(): печатает этот api" )
{
    ostringstream buf;
    Scripting::traitsAPI<ExitWrapper>( buf );
    return Scripting::Register( buf.str( ) );
}

NMI_GET( ExitWrapper, door, "номер направления (0..5) или -1 для экстра-выхода" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    return Register(door.getValue());
}

NMI_GET( ExitWrapper, isExtra, "true для экстра-выхода" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    return Register(peexit != 0);
}

NMI_GET( ExitWrapper, keyword, "ключевые слова двери или экстра-выхода, все языки через пробел" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    return Register(String::toString(peexit ? peexit->keyword : pexit->keyword));
}

NMI_INVOKE( ExitWrapper, name, "([lang]): название выхода с падежами (у экстра-выхода -- откуда), 0=en, 1=ru, 2=ua; у безымянного -- door/дверь/двері на этом языке" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    lang_t lang = argnum2lang(args, 1);
    const XMLMultiString &sd = peexit ? peexit->short_desc_from : pexit->short_descr;

    // Same gate as direction_doorname: an empty RU slot means a nameless exit,
    // and the generic word goes out in the reader's language, not in Russian.
    if (sd.get(LANG_RU).empty())
        return Register(direction_door_pad(lang));
    return Register(sd.getForLang(lang));
}

NMI_INVOKE( ExitWrapper, nameTo, "([lang]): название экстра-выхода с падежами, куда; null для обычного выхода" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    if (!peexit)
        return Register();
    return Register(peexit->short_desc_to.getForLang(argnum2lang(args, 1)));
}

NMI_INVOKE( ExitWrapper, description, "([lang]): описание выхода (что видно при взгляде туда)" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    lang_t lang = argnum2lang(args, 1);
    return Register(peexit ? peexit->description.getForLang(lang) : pexit->description.getForLang(lang));
}

NMI_INVOKE( ExitWrapper, roomDescription, "([lang]): строка экстра-выхода в описании комнаты; null для обычного выхода" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    if (!peexit)
        return Register();
    return Register(peexit->room_description.getForLang(argnum2lang(args, 1)));
}

NMI_GET( ExitWrapper, flags, "текущие флаги выхода (таблица .tables.exit_flags); запись меняет только эту сторону" )
{
    return Register(exitInfo());
}

NMI_SET( ExitWrapper, flags, "текущие флаги выхода (таблица .tables.exit_flags); запись меняет только эту сторону" )
{
    exitInfo() = arg.toNumber();
}

NMI_GET( ExitWrapper, defaultFlags, "флаги выхода из арии, к которым он возвращается при ресете" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    return Register(peexit ? peexit->exit_info_default : pexit->exit_info_default);
}

NMI_GET( ExitWrapper, key, "vnum ключа или 0" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    int k = peexit ? peexit->key : pexit->key;
    return Register(k > 0 ? k : 0);
}

// A heist copy rekeys its own doors per run (the lock type is the key vnum
// mod 8). Public rooms refuse: their keys come from the area file and a
// write would outlive the scene. A regular door changes on the far side too
// when that exit leads straight back here, as the door commands do.
NMI_SET( ExitWrapper, key, "vnum ключа (0 -- без ключа); только в комнате частной копии, у двери с обеих сторон" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);

    if (!r->isInstanced())
        throw Scripting::Exception("Exit key can only be set inside a private area copy");

    int k = arg.toNumber();
    if (k < 0)
        throw Scripting::Exception("Exit key must be a vnum or 0");

    if (peexit) {
        peexit->key = k;
        return;
    }

    pexit->key = k;
    exit_data *rev = direction_reverse(r, door.getValue());
    if (rev && pexit->u1.to_room->isInstanced())
        rev->key = k;
}

NMI_GET( ExitWrapper, level, "уровень двери (сложность взлома)" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    return Register(peexit ? peexit->level : pexit->level);
}

NMI_GET( ExitWrapper, size, "максимальный размер, который пройдет в экстра-выход; null для обычного выхода" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    if (!peexit)
        return Register();
    return Register(peexit->max_size_pass);
}

NMI_GET( ExitWrapper, room, "комната, в которой этот выход" )
{
    getRoom();
    return room;
}

NMI_GET( ExitWrapper, target, "комната, куда ведет выход, или null" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    Room *to = peexit ? peexit->u1.to_room : pexit->u1.to_room;
    return WrapperManager::getThis()->getWrapper(to);
}

NMI_GET( ExitWrapper, reverse, "выход с той стороны, ведущий обратно сюда, или null" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    if (!pexit || !direction_reverse(r, door.getValue()))
        return Register();

    return ExitWrapper::wrap(pexit->u1.to_room, dirs[door.getValue()].rev);
}

NMI_INVOKE( ExitWrapper, canSee, "(ch): видит ли ch этот выход" )
{
    Room *r; exit_data *pexit; extra_exit_data *peexit;
    resolve(r, pexit, peexit);
    Character *ch = argnum2character(args, 1);
    return Register(peexit ? ch->can_see(peexit) : ch->can_see(pexit));
}

NMI_INVOKE( ExitWrapper, open, "(): открыть и отпереть, с обеих сторон двери" )
{
    setDoorFlags(EX_CLOSED|EX_LOCKED, false);
    return Register();
}

NMI_INVOKE( ExitWrapper, close, "(): закрыть, с обеих сторон двери" )
{
    setDoorFlags(EX_CLOSED, true);
    return Register();
}

NMI_INVOKE( ExitWrapper, lock, "(): закрыть и запереть, с обеих сторон двери" )
{
    setDoorFlags(EX_CLOSED|EX_LOCKED, true);
    return Register();
}

NMI_INVOKE( ExitWrapper, unlock, "(): отпереть, с обеих сторон двери" )
{
    setDoorFlags(EX_LOCKED, false);
    return Register();
}
