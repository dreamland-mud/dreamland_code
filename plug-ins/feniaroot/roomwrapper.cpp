/* $Id: roomwrapper.cpp,v 1.1.4.21.6.22 2014-09-19 11:39:39 rufina Exp $
 *
 * ruffina, 2004
 */

#include <sys/time.h>
#include <iostream>
#include <string.h>

#include "logstream.h"
#include "skillmanager.h"
#include "affect.h"
#include "npcharacter.h"
#include "object.h"
#include "room.h"
#include "roomutils.h"
#include "roomtempdescr.h"
#include "save.h"
#include "loadsave.h"                                                               
#include "instances.h"
#include "merc.h"
#include "profiler.h"
#include "behavior.h"
#include "json_utils_ext.h"
#include "string_utils.h"
#include "player_utils.h"

#include "structwrappers.h"
#include "areaindexwrapper.h"
#include "affectwrapper.h"
#include "objectwrapper.h"
#include "roomwrapper.h"
#include "characterwrapper.h"
#include "wrappermanager.h"
#include "multimessagewrapper.h"
#include "regcontainer.h"
#include "idcontainer.h"
#include "lex.h"
#include "reglist.h"
#include "wrap_utils.h"
#include "nativeext.h"
#include "subr.h"
#include "update_areas.h"
#include "roomtraverse.h"
#include "directions.h"
#include "terrains.h"
#include "weather.h"
#include "act.h"
#include "def.h"

using namespace std;
using namespace Scripting;

DLString regfmt(Character *to, const RegisterList &argv);

/** Resolve door argument that can be either door number or direction name. */
static int get_door_argument( const RegisterList &args )
{
    // Callers index dirs[] with the result: anything out of range is "no door".
    int door = args2door(args);
    return (door >= 0 && door < DIR_SOMEWHERE) ? door : -1;
}

/** Populate either exit or extra exit data based on exit number or keyword. Return false if not found. */
static void resolve_exits(const RegisterList &args, Room *room, EXIT_DATA *&pExit, EXTRA_EXIT_DATA *&pExtraExit)
{
    pExit = 0;
    pExtraExit = 0;

    if (args.empty())
        throw Scripting::NotEnoughArgumentsException();

    Register arg = args.front();
    int door = arg2door(arg);

    if (door < 0) {
        pExtraExit = room->extra_exits.find(arg.toString());
    } else if (door < DIR_SOMEWHERE) {
        pExit = room->exit[door];
    }

    if (pExtraExit == 0 && pExit == 0)
        throw Scripting::Exception("Exit not found: " + arg.toString() + " in room " + DLString(room->vnum));
}

/** Find an exit and change exit flags on it. */
static void update_door_flags( Room *room, const RegisterList &args, int flags, bool fSet )
{
    EXIT_DATA *pExit;
    EXTRA_EXIT_DATA *pExtraExit;

    resolve_exits(args, room, pExit, pExtraExit);

    int &exit_info = pExtraExit ? pExtraExit->exit_info : pExit->exit_info;
    if (fSet)
        SET_BIT(exit_info, flags );
    else
        REMOVE_BIT(exit_info, flags );
}

/** Translate door name into a room wrapper. */
static Scripting::Register get_direction( Room *r, int dir )
{
    if (r->exit[dir])
        return WrapperManager::getThis( )->getWrapper(r->exit[dir]->u1.to_room);
    else 
        return Scripting::Register( );
}


NMI_INIT(RoomWrapper, "комната")

RoomWrapper::RoomWrapper( ) : target( NULL )
{
    // WrapperBase leaves self unset until setSelf, and setTarget runs first
    // (pin reads self there).
    self = 0;
}

RoomWrapper::~RoomWrapper( )
{
    WrapperBase::setInherits( this, false );
}

void RoomWrapper::setSelf( Scripting::Object *s )
{
    WrapperBase::setSelf( s );

    if (!self && target) {
        target->wrapper = 0;
        target = 0;
        WrapperBase::setInherits( this, false );
    }

    pin( );
}

void RoomWrapper::extract( bool count )
{
    Pointer dummy( this );

    WrapperBase::setInherits( this, false );

    if (target) {
        target->wrapper = 0;
        target = 0;
    } else if (!is_copy_room_wrapper_id( getID( ) )) {
        LogStream::sendError() << "Room wrapper: extract without target" << endl;
    }

    GutsContainer::extract( count );

    // Last: dropping the self reference may free the object right here.
    if (count)
        anchor = Register( );
}

void RoomWrapper::setTarget( ::Room *r )
{
    target = r;
    id = room_wrapper_id( r );
    WrapperBase::setInherits( this, r && r->isInstanced( ) );
    pin( );
}

void RoomWrapper::pin( )
{
    // A closed copy's room is never pinned: a stray wrapper for it dies with
    // its last reference.
    if (self && target && target->isInstanced( ) && instance_live( target->area )
            && anchor.type == Register::NONE)
        anchor = Register( self );
}

bool RoomWrapper::isOrphan( ) const
{
    return target == NULL || zombie.getValue( );
}

WrapperBase * RoomWrapper::templateBase( ) const
{
    if (!target || !target->isInstanced( ) || !target->pIndexData->room)
        return 0;

    return target->pIndexData->room->getWrapper( );
}

void RoomWrapper::checkTarget( ) const 
{
    if (zombie.getValue())
        throw Scripting::Exception( "Room is dead" );
        
    if (target == NULL)
        throw Scripting::Exception( "Room is offline" );
}

Room * RoomWrapper::getTarget( ) const
{
    checkTarget();
    return target;
}


#define GETWRAP(x, h) NMI_GET(RoomWrapper, x, h) { \
    checkTarget(); \
    return WrapperManager::getThis( )->getWrapper(target->x); \
}

GETWRAP( contents, "указывает на первый предмет на полу комнаты" )
GETWRAP( people, "указывает на первого чара в комнате" )

NMI_GET( RoomWrapper, vnum , "номер комнаты в арии")
{
    checkTarget( );
    return Register( target->vnum );
}

NMI_GET( RoomWrapper, name , "название комнаты")
{
    checkTarget( );
    return Register( target->getName() );
}

NMI_INVOKE( RoomWrapper, getName, "(lang): название комнаты на языке lang (0=en,1=ru,2=ua)" )
{
    checkTarget( );
    return Register( target->getName( argnum2lang( args, 1 ) ) );
}

NMI_GET( RoomWrapper, areaname , "имя арии в именительном падеже")
{
    checkTarget( );
    return Register( target->areaName() );
}

NMI_GET( RoomWrapper, instance, "id of the private area copy this room belongs to, 0 for a public room" )
{
    checkTarget( );
    return Register( target->area->id );
}

NMI_INVOKE( RoomWrapper, sibling, "(vnum): the room with this vnum as seen from here: inside the same private copy when the copy has it, else the public room, or null" )
{
    checkTarget( );
    return wrap( ::get_room_instance( argnum2number( args, 1 ), target ) );
}

NMI_GET( RoomWrapper, instanceRooms, "List of all rooms of the private copy this room belongs to, by vnum; empty for a public room" )
{
    checkTarget( );
    RegList::Pointer list(NEW);

    if (target->isInstanced( ))
        for (auto &r: target->area->rooms)
            list->push_back( wrap( r.second ) );

    return wrap( list );
}

NMI_GET( RoomWrapper, area, "экземпляр AreaIndex для этой комнаты")
{
    checkTarget( );
    return WrapperManager::getThis()->getWrapper(target->areaIndex());
}

NMI_GET(RoomWrapper, smell, "строка с запахом комнаты")
{
    checkTarget();
    return target->pIndexData->smell.get(LANG_DEFAULT);
}

NMI_GET(RoomWrapper, sound, "строка со звуком в комнате")
{
    checkTarget();
    return target->pIndexData->sound.get(LANG_DEFAULT);
}

NMI_GET(RoomWrapper, ppl, "список (List) всех чаров в комнате")
{
    checkTarget();
    RegList::Pointer rc(NEW);

    Character *rch;
    
    for(rch = target->people; rch; rch = rch->next_in_room)
        rc->push_back( WrapperManager::getThis( )->getWrapper( rch ) );
    
    return wrap(rc);
}

NMI_GET( RoomWrapper, items, "список (List) всех предметов на полу" )
{
    checkTarget();
    RegList::Pointer rc(NEW);

    for (::Object *obj = target->contents; obj; obj = obj->next_content)
        rc->push_back( WrapperManager::getThis( )->getWrapper( obj ) );
    
    return wrap(rc);
}

NMI_GET(RoomWrapper, players, "список (List) всех игроков в комнате")
{
    checkTarget();
    RegList::Pointer rc(NEW);

    for(Character *rch = target->people; rch; rch = rch->next_in_room)
        if (!rch->is_npc())
            rc->push_back( WrapperManager::getThis( )->getWrapper( rch ) );
    
    return wrap(rc);
}

NMI_GET( RoomWrapper, sector_type , "значение типа местности (таблица .sector_table)")
{
    checkTarget( );
    return Register( target->getSectorType() );
}

NMI_GET( RoomWrapper, terrain, "поверхность комнаты по типу местности (палуба на кораблях): Map с полями move, wait, hit (об что ударяется), fall (куда падает), where/whereEn/whereUa (где лежит)" )
{
    checkTarget( );

    int sector = target->getSectorType( );
    if (sector < 0 || sector >= SECT_MAX)
        return Register( );

    const terrain_t &t = room_terrain( target );
    Register rc = Register::handler<IdContainer>( );
    IdContainer *map = rc.toHandler( ).getDynamicPointer<IdContainer>( );

    map->setField( IdRef( "move" ), Register( t.move ) );
    map->setField( IdRef( "wait" ), Register( t.wait ) );
    map->setField( IdRef( "hit" ), Register( t.hit ) );
    map->setField( IdRef( "fall" ), Register( t.fall ) );
    map->setField( IdRef( "where" ), Register( t.where ) );
    map->setField( IdRef( "whereEn" ), Register( t.whereEn ) );
    map->setField( IdRef( "whereUa" ), Register( t.whereUa ) );

    return rc;
}

NMI_GET( RoomWrapper, sky, "погода над комнатой, по климатическому региону ее зоны: 0=безоблачно, 1=облачно, 2=дождь, 3=молнии" )
{
    checkTarget( );
    return Register( weather_at( target ).sky );
}

NMI_SET( RoomWrapper, sky, "погода над комнатой, по климатическому региону ее зоны: 0=безоблачно, 1=облачно, 2=дождь, 3=молнии" )
{
    checkTarget( );
    int n = arg.toNumber( );
    if (n < SKY_CLOUDLESS || n > SKY_LIGHTNING)
        throw Scripting::IllegalArgumentException( );
    weather_at( target ).sky = n;
}

NMI_GET( RoomWrapper, mmhg, "атмосферное давление в регионе комнаты, мм рт. ст. (960..1040); гроза бывает только ниже 970" )
{
    checkTarget( );
    return Register( weather_at( target ).mmhg );
}

NMI_GET( RoomWrapper, mmhgChange, "тенденция давления в регионе комнаты (-12..12): меньше нуля = падает, больше нуля = растет" )
{
    checkTarget( );
    return Register( weather_at( target ).change );
}

NMI_GET( RoomWrapper, weatherRegion, "id климатического региона комнаты (weather/regions.json), см. .weatherRegionInfo(id)" )
{
    checkTarget( );
    return Register( weather_region_of( target )->id );
}

NMI_GET( RoomWrapper, snowSeason, "true, если осадки в регионе комнаты сейчас выпадают снегом (зависит от климата и месяца)" )
{
    checkTarget( );
    return Register( weather_snows( weather_region_of( target ) ) );
}

NMI_GET( RoomWrapper, affected_by, "биты аффектов на комнате (таблица .tables.affect_flags)" )
{
    checkTarget( );
    return (int)target->affected_by;
}

NMI_SET( RoomWrapper, affected_by, "биты аффектов на комнате (таблица .tables.affect_flags)" )
{
    checkTarget( );
    target->affected_by = arg.toNumber();
}

NMI_GET( RoomWrapper, room_flags, "флаги комнаты (таблица .tables.room_flags)" )
{
    checkTarget( );
    return (int)target->room_flags;
}

NMI_SET( RoomWrapper, room_flags, "флаги комнаты (таблица .tables.room_flags)" )
{
    checkTarget( );
    target->room_flags = arg.toNumber();
}

NMI_GET( RoomWrapper, light, "количество источников света в комнате" )
{
    checkTarget( );
    return (int)target->light;
}

NMI_GET( RoomWrapper, liquid, "жидкость комнаты (.Liquid)" )
{
    checkTarget();
    return LiquidWrapper::wrap(target->getLiquid()->getName());
}

NMI_GET( RoomWrapper, description, "описание комнаты" )
{
    checkTarget( );
    return Register( target->getDescription() );
}

NMI_INVOKE( RoomWrapper, getDescription, "(lang): описание комнаты на языке lang (0=en,1=ru,2=ua)" )
{
    checkTarget( );
    return Register( target->getDescription( argnum2lang( args, 1 ) ) );
}

NMI_GET( RoomWrapper, clan, "клан, которому принадлежит комната (структура .Clan)" )
{
    checkTarget();
    return ClanWrapper::wrap( target->pIndexData->clan->getName( ) );
}

NMI_GET( RoomWrapper, guilds, "гильдии в этой комнате" )
{
    checkTarget();
    if (!target->pIndexData->guilds.empty( ))
        return Register( target->pIndexData->guilds.toString().c_str() );
    else 
        return Register("");
}


NMI_GET( RoomWrapper, north, "комната на север отсюда или null")
{
    checkTarget( );
    return get_direction( target, DIR_NORTH );
}
NMI_GET( RoomWrapper, south, "комната на юг отсюда или null")
{
    checkTarget( );
    return get_direction( target, DIR_SOUTH );
}
NMI_GET( RoomWrapper, east, "комната на восток отсюда или null")
{
    checkTarget( );
    return get_direction( target, DIR_EAST );
}
NMI_GET( RoomWrapper, west, "комната на запад отсюда или null")
{
    checkTarget( );
    return get_direction( target, DIR_WEST );
}
NMI_GET( RoomWrapper, up, "комната вверх отсюда или null")
{
    checkTarget( );
    return get_direction( target, DIR_UP );
}
NMI_GET( RoomWrapper, down, "комната вниз отсюда или null")
{
    checkTarget( );
    return get_direction( target, DIR_DOWN );
}

/*
 * METHODS
 */
NMI_INVOKE(RoomWrapper, saveItems, "(): сохраняет все предметы на полу в комнате на диск")
{
    checkTarget();
    save_items(target);
    return Register();
}

NMI_INVOKE(RoomWrapper, saveMobs, "(): сохраняет всех мобов в комнате на диск")
{
    checkTarget();
    save_mobs(target);
    return Register();
}

NMI_INVOKE(RoomWrapper, playersWithPosition, "(pos): список (List) всех игроков в комнате в определенном положении")
{
    checkTarget();
    RegList::Pointer rc(NEW);
    int pos = argnum2flag(args, 1, position_table);

    for(Character *rch = target->people; rch; rch = rch->next_in_room)
        if (!rch->is_npc() && rch->position == pos)
            rc->push_back( WrapperManager::getThis( )->getWrapper( rch ) );
    
    return wrap(rc);
}


NMI_INVOKE( RoomWrapper, exits, "(ch): список номеров всех доступных выходов для персонажа ch")
{
    RegList::Pointer list(NEW);
    
    checkTarget( );
    Scripting::Object *listObj = &Scripting::Object::manager->allocate( );
    listObj->setHandler( list );
    Character *ch = args2character(args);

    for (int door = 0; door < DIR_SOMEWHERE; door++) {
        EXIT_DATA *pexit;
        Room *room;
        if (!( pexit = target->exit[door] ))
            continue;
        if (!( room = pexit->u1.to_room ))
            continue;
        if (!ch->can_see( room ))
            continue;
        list->push_back(Register(door));
    }

    return Register( listObj );
}

static Register exit_list(Room *room, bool regular, bool extra)
{
    RegList::Pointer list(NEW);

    if (regular)
        for (int door = 0; door < DIR_SOMEWHERE; door++)
            if (room->exit[door])
                list->push_back(ExitWrapper::wrap(room, door));

    if (extra)
        for (auto &eexit: room->extra_exits)
            list->push_back(ExitWrapper::wrap(room, eexit));

    Scripting::Object *listObj = &Scripting::Object::manager->allocate();
    listObj->setHandler(list);
    return Register(listObj);
}

NMI_INVOKE( RoomWrapper, exit, "(направление, номер или имя экстра-выхода): объект выхода (.api() у него) или null; слово направления (up, вверх) всегда означает обычный выход; два объекта одного выхода не равны по ==, сравнивайте door/keyword" )
{
    checkTarget( );
    if (args.empty())
        throw Scripting::NotEnoughArgumentsException();

    const Register &arg = args.front();
    int door = -1;
    if (arg.type == Register::NUMBER) {
        door = arg.toNumber();
        if (door < 0 || door >= DIR_SOMEWHERE)
            return Register();
    } else {
        door = direction_lookup(arg.toString().c_str());
    }

    if (door >= 0)
        return target->exit[door] ? ExitWrapper::wrap(target, door) : Register();

    EXTRA_EXIT_DATA *eexit = target->extra_exits.find(arg.toString());
    return eexit ? ExitWrapper::wrap(target, eexit) : Register();
}

NMI_GET( RoomWrapper, exitList, "список всех выходов комнаты (объекты выходов): обычные, потом экстра" )
{
    checkTarget( );
    return exit_list(target, true, true);
}

NMI_GET( RoomWrapper, extraExits, "список экстра-выходов комнаты (объекты выходов)" )
{
    checkTarget( );
    return exit_list(target, false, true);
}

NMI_INVOKE( RoomWrapper, trackDoor, "(ch): номер выхода, через который отсюда ушел ch по следам в комнате, или -1" )
{
    checkTarget( );
    return Register( target->history.went( argnum2character( args, 1 ) ) );
}

NMI_INVOKE( RoomWrapper, trackRecord, "(ch, door): оставить в комнате след ch, уходящий в выход door" )
{
    checkTarget( );
    Character *ch = argnum2character( args, 1 );
    int door = argnum2number( args, 2 );
    if (door < 0 || door >= DIR_SOMEWHERE)
        throw Scripting::IllegalArgumentException( );
    target->history.record( ch, door );
    return Register( );
}

NMI_INVOKE(RoomWrapper, doorTo, "(room): номер двери, ведущей из этой комнаты в room" )
{
    Room *room;
    
    checkTarget( );
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );

    room = wrapper_cast<RoomWrapper>( args.front( ) )->getTarget( );

    for (int d = 0; d < DIR_SOMEWHERE; d++)
        if (target->exit[d] && target->exit[d]->u1.to_room == room)
            return d;

    return -1;
}

NMI_INVOKE( RoomWrapper, getRoom, "(имя или номер выхода): комната по этому направлению или null" )
{
    checkTarget( );

    int door = get_door_argument( args );
    if (door == -1)
        return Register();

    return get_direction( target, door );
}

NMI_INVOKE( RoomWrapper, getRevDoor, "(имя или номер выхода): вернет номер противоположного направления" )
{
    checkTarget( );

    int door = get_door_argument(args);
    if (door == -1)
        return Register();

    return dirs[door].rev;
}

NMI_INVOKE( RoomWrapper, doorNumber, "(имя выхода): вернет номер выхода или -1" )
{
    checkTarget( );
    return get_door_argument( args );
}

NMI_INVOKE( RoomWrapper, doorName, "(номер выхода): вернет имя выхода или null" )
{
    checkTarget( );

    int door = get_door_argument( args );
    if (door == -1)
        return Register();

    return dirs[door].name;
}

Room *check_place(Character *ch, Room *start_room, const DLString &cArg)
{
    char arg[MAX_INPUT_LENGTH], argument[MAX_INPUT_LENGTH];
    EXIT_DATA *pExit;
    Room *dest_room;
    int number, door;
    int range = (ch->getModifyLevel() / 10) + 1;

    strcpy(argument, cArg.c_str());
    number = number_argument(argument, arg);
    if ((door = direction_lookup(arg)) < 0)
        return 0;

    dest_room = start_room;

    while (number > 0) {
        number--;

        if (--range < 1)
            return 0;

        if ((pExit = dest_room->exit[door]) == 0 
            || !ch->can_see(pExit) 
            || IS_SET(pExit->exit_info, EX_CLOSED)) 
        {
            break;
        }

        dest_room = pExit->u1.to_room;
        if (number < 1)
            return dest_room;
    }

    return 0;
}

NMI_INVOKE(RoomWrapper, roomAt, "(ch,arg): доступная ch комната по направлению, указанному в аргументе (2.n, 3.e и т.д.)")
{
    checkTarget();
    Character *ch = argnum2character(args, 1);
    DLString arg = argnum2string(args, 2);

    Room *dest = check_place(ch, target, arg);
    if (!dest)
        return Register();

    return wrap(dest);
}

NMI_INVOKE( RoomWrapper, dirMsgLeave, "(выход[, lang]): сообщение при уходе через этот выход (на север, на восток); с lang (0=en,1=ru,2=ua) вернёт слово направления на языке зрителя -- для per-viewer echo в комнате со смешанными языками" )
{
    checkTarget( );

    int door = get_door_argument( args );
    if (door == -1)
        return Register();

    // With an explicit lang, return the viewer's leave-word so a room broadcast
    // resolves per recipient; a bare call (lang absent -> LANG_DEFAULT) keeps RU.
    switch (argnum2lang( args, 2 )) {
    case LANG_EN: return dirs[door].name;      // English is caseless
    case LANG_UA: return dirs[door].ua_leave;
    default:      return dirs[door].leave;     // RU
    }
}

NMI_INVOKE( RoomWrapper, dirMsgWhere, "(имя или номер выхода): где находится направление (на севере, внизу, на востоке)" )
{
    checkTarget( );

    int door = get_door_argument( args );
    if (door == -1)
        return Register();

    return dirs[door].where;
}

NMI_INVOKE( RoomWrapper, dirMsgEnter, "(имя или номер выхода): сообщение при заходе через этот выход (с юга, с запада)" )
{
    checkTarget( );

    int door = get_door_argument( args );
    if (door == -1)
        return Register();

    return dirs[door].enter;
}

NMI_INVOKE( RoomWrapper, getExitFlags, "(номер выхода, имя экстра/выхода): флаги этого выхода (таблица .tables.exit_flags)" )
{
    EXIT_DATA *pExit;
    EXTRA_EXIT_DATA *pExtraExit;
    
    checkTarget();
    resolve_exits(args, target, pExit, pExtraExit);

    return pExtraExit ? pExtraExit->exit_info : pExit->exit_info;
}

NMI_INVOKE( RoomWrapper, exitKeyword, "(номер выхода, имя экстра/выхода): ключевые слова, на которые откликается эта дверь или выход" )
{
    EXIT_DATA *pExit;
    EXTRA_EXIT_DATA *pExtraExit;
    
    checkTarget();
    resolve_exits(args, target, pExit, pExtraExit);

    return pExtraExit ? String::toString(pExtraExit->keyword) : String::toString(pExit->keyword);
}

NMI_INVOKE( RoomWrapper, exitShortDescr, "(номер выхода, имя экстра/выхода[, язык]): название выхода с падежами; язык 0=en, 1=ru, 2=ua, по умолчанию ru; у безымянного -- door/дверь/двері на этом языке" )
{
    EXIT_DATA *pExit;
    EXTRA_EXIT_DATA *pExtraExit;
    
    checkTarget();
    resolve_exits(args, target, pExit, pExtraExit);

    // Optional 2nd arg picks the language; absent keeps the old RU-only behaviour.
    lang_t lang = argnum2lang(args, 2);

    // Same gate as direction_doorname: an empty RU slot means a nameless exit.
    // Otherwise getForLang falls back to RU, then EN, when the language is empty.
    const XMLMultiString &sd = pExtraExit ? pExtraExit->short_desc_from : pExit->short_descr;
    if (sd.get(LANG_RU).empty())
        return Register(direction_door_pad(lang));

    return Register(sd.getForLang(lang));
}


NMI_INVOKE(RoomWrapper, close, "(номер выхода, имя экстра/выхода): закрыть дверь по указанному направлению; только эта сторона, обе стороны -- room.exit(dir).close()")
{
    checkTarget( );
    update_door_flags( target, args, EX_CLOSED, true ); 
    return Register( ); 
}

NMI_INVOKE(RoomWrapper, open, "(номер выхода, имя экстра/выхода): открыть дверь по указанному направлению; только эта сторона, обе стороны -- room.exit(dir).open()")
{
    checkTarget( );
    update_door_flags( target, args, EX_CLOSED|EX_LOCKED, false ); 
    return Register( ); 
}

NMI_INVOKE(RoomWrapper, lock, "(номер выхода, имя экстра/выхода): запереть дверь по указанному направлению; только эта сторона, обе стороны -- room.exit(dir).lock()")
{
    checkTarget( );
    update_door_flags( target, args, EX_CLOSED|EX_LOCKED, true ); 
    return Register( ); 
}

NMI_INVOKE(RoomWrapper, unlock, "(номер выхода, имя экстра/выхода): отпереть дверь по указанному направлению; только эта сторона, обе стороны -- room.exit(dir).unlock()")
{
    checkTarget( );
    update_door_flags( target, args, EX_LOCKED, false ); 
    return Register( ); 
}


NMI_INVOKE(RoomWrapper, isDark, "(): true если в комнате темно" )
{
    checkTarget( );
    return Register( target->isDark( ) );
}

NMI_INVOKE(RoomWrapper, isCommon, "(): true если комната доступна всем (т.е. не приватная/клановая/newbie-only/...)" )
{
    checkTarget( );
    return Register( target->isCommon( ) );
}

NMI_INVOKE( RoomWrapper, echo, "(fmt, args): выводит отформатированную строку всем неспящим в комнате" )
{
    checkTarget( );

    for (Character *to = target->people; to; to = to->next_in_room) {
        if (rider_has_line(to))
            continue;
        to->pecho(POS_RESTING, "%s", regfmt(to, args).c_str());
    }

    return Register( );
}

NMI_INVOKE( RoomWrapper, echoAround, "(fmt, args): выводит отформатированную строку всем неспящим в прилегающие комнаты" )
{
    checkTarget( );

    for (auto room: RoomUtils::adjancentRooms(target)) {
        for (Character *to = room->people; to; to = to->next_in_room) {
            if (rider_has_line(to))
                continue;
            to->pecho(POS_RESTING, "%s", regfmt(to, args).c_str());
        }
    }

    return Register( );
}

NMI_INVOKE(RoomWrapper, zecho, "(msg): выведет сообщение msg для всех в этой арии" )
{
    Character *wch;

    checkTarget( );

    // regfmt() per-recipient so a ._() MultiMessage resolves to each viewer's
    // language (mirrors echo/echoAround/gecho); args2string() cast the arg to a
    // string up front and threw "Invalid cast: got 'OBJECT'" on a ._() wrapper.
    for (wch = char_list; wch; wch = wch->next)
        if (wch->in_room != 0 && wch->in_room->area == target->area
            && wch->position >= POS_RESTING // sleepers and below don't hear it
            && !heard_by_rider_in_area( wch ))
            wch->pecho(regfmt(wch, args));

    return Register( );
}

NMI_INVOKE(RoomWrapper, get_obj_vnum, "(vnum[,owner]): поиск первого объекта в комнате по его внуму (с владельцем owner)" )
{
    checkTarget( );

    int vnum = argnum2number(args, 1);
    DLString owner;

    if (args.size() > 1)
        owner = argnum2string(args, 2);

    for (::Object *obj = target->contents; obj; obj = obj->next_content)
        if (obj->pIndexData->vnum == vnum)
            if (owner.empty() || owner == obj->getOwner())
                return wrap(obj); 

    return Register();
}

NMI_INVOKE(RoomWrapper, get_obj_type, "(type): поиск первого объекта в комнате по его типу (имя или номер из .tables.item_table)" )
{
    checkTarget( );

    int itemType = argnum2flag(args, 1, item_table);
    ::Object *obj = get_obj_room_type(target, itemType);
    if (!obj)
        return Register();
    return WrapperManager::getThis( )->getWrapper(obj); 
}

NMI_INVOKE(RoomWrapper, list_obj_type, "(type): поиск списка объектов в комнате по его типу (имя или номер из .tables.item_table)" )
{
    checkTarget( );

    int itemType = argnum2flag(args, 1, item_table);
    RegList::Pointer rc(NEW);

    for (::Object *obj = target->contents; obj; obj = obj->next_content)
        if (obj->item_type == itemType)
            rc->push_back( WrapperManager::getThis( )->getWrapper( obj ) );

    return wrap(rc);
}

NMI_INVOKE( RoomWrapper, list_obj_vnum, "(vnum): поиск списка объектов в комнате по внуму" )
{
    checkTarget( );
    RegList::Pointer rc(NEW);

    int vnum = args2number( args );

    for (::Object *obj = target->contents; obj; obj = obj->next_content)
        if (obj->pIndexData->vnum == vnum)
            rc->push_back( WrapperManager::getThis( )->getWrapper( obj ) );

    return wrap(rc);
}

NMI_INVOKE(RoomWrapper, get_mob_vnum, "(vnum): поиск первого моба в комнате по его внуму" )
{
    int vnum;
    Character *rch;

    checkTarget( );

    if (args.size( ) != 1)
        throw Scripting::NotEnoughArgumentsException( );
    
    vnum = args.front( ).toNumber( );

    for (rch = target->people; rch; rch = rch->next_in_room)
        if (rch->is_npc( ) && rch->getNPC( )->pIndexData->vnum == vnum)
            return WrapperManager::getThis( )->getWrapper( rch ); 

    return Register( );
}

NMI_INVOKE( RoomWrapper, list_mob_vnum, "(vnum): поиск списка мобов в комнате по внуму" )
{
    checkTarget( );
    RegList::Pointer rc(NEW);

    int vnum = args2number( args );

    for (Character *rch = target->people; rch; rch = rch->next_in_room)
        if (rch->is_npc( ) && rch->getNPC( )->pIndexData->vnum == vnum)
            rc->push_back( WrapperManager::getThis( )->getWrapper( rch ) );

    return wrap(rc);
}

NMI_INVOKE( RoomWrapper, count_enemies, "(ch): кол-во персонажей, сражающихся с ch")
{
    checkTarget( );
    Character *ch = args2character(args);
    int count = 0;

    for (Character *rch = target->people; rch; rch = rch->next_in_room)
    if (rch != ch && rch->fighting == ch)
        count++;

    return Register(count);
}

NMI_INVOKE( RoomWrapper, reset, "(): выполнить redit reset")
{
    checkTarget();
    reset_room(target, FRESET_ALWAYS);
    return Register();
}

/*---------------------------------------------------------
 * fenia traverse
 *--------------------------------------------------------*/
/* Room::isCommon minus the clan and guild checks: a walker may cross the
 * clan hall or guild room it belongs to, and canEnter rules on membership. */
static bool openToWalker( Room *room )
{
    if (IS_SET(room->room_flags, ROOM_IMP_ONLY | ROOM_GODS_ONLY | ROOM_HEROES_ONLY | ROOM_NEWBIES_ONLY))
        return false;

    if (IS_SET(room->area->area_flag, AREA_WIZLOCK))
        return false;

    if (room->behavior && !room->behavior->isCommon( ))
        return false;

    return !room->isPetStorage( );
}

struct FeniaDoorFunc {
    FeniaDoorFunc( Character *w = 0, bitstring_t sa = 0, bitstring_t sd = 0 )
                  : walker( w ), sectorsAllow( sa ), sectorsDeny( sd )
    {
    }
    bool operator () ( Room *const room, EXIT_DATA *exit ) const
    {
        if (IS_SET(exit->exit_info, EX_LOCKED))
            return false;
        
        Room *toRoom = exit->u1.to_room;
        bitstring_t mysector = (1 << toRoom->getSectorType());

        if (sectorsAllow != 0 && !IS_SET(sectorsAllow, mysector))
            return false;

        if (sectorsDeny != 0 && IS_SET(sectorsDeny, mysector))
            return false;

        if (!(walker ? openToWalker( toRoom ) : toRoom->isCommon( )))
            return false;

        if (walker && !walker->canEnter( toRoom ))
            return false;
        
        return true;
    }
     
    Character *walker;
    bitstring_t sectorsAllow, sectorsDeny;
};

struct FeniaExtraExitFunc {
    bool operator () ( Room *const room, EXTRA_EXIT_DATA *eexit ) const
    {
        return false;
    }
};

struct FeniaPortalFunc {
    bool operator () ( Room *const room, ::Object *portal ) const
    {
        return false;
    }
};

typedef RoomRoadsIterator<FeniaDoorFunc, FeniaExtraExitFunc, FeniaPortalFunc> 
                      FeniaHookIterator;

struct PathWithDepthComplete {
    typedef NodesEntry<RoomTraverseTraits> MyNodesEntry;
    PathWithDepthComplete( int d, RegList::Pointer r ) : depth( d ), rooms( r ) 
    { 
    }

    inline bool operator () ( const MyNodesEntry *const head, bool last ) 
    {
        if (head->generation < depth && !last)
            return false;

        for (const MyNodesEntry *i = head; i->prev; i = i->prev) 
            rooms->push_front( WrapperManager::getThis( )->getWrapper( i->node ) );

        return true;
    }

    int depth;
    RegList::Pointer rooms;
};

struct PathToTargetComplete {
    typedef NodesEntry<RoomTraverseTraits> MyNodesEntry;
    
    PathToTargetComplete( Room *t, RegList::Pointer r ) : target( t ), rooms( r ) 
    { 
    }

    inline bool operator () ( const MyNodesEntry *const head, bool last ) 
    {
        if (head->node != target)
            return false;
        
        for (const MyNodesEntry *i = head; i->prev; i = i->prev) 
            rooms->push_front( WrapperManager::getThis( )->getWrapper( i->node ) );

        return true;
    }
    
    Room *target;
    RegList::Pointer rooms;
};

NMI_INVOKE( RoomWrapper, traverse, "(depth, walker, sectorsAllow, sectorsDeny): построит путь (список комнат) для чара walker глубины depth, с разрешенными-запрещенными типами местности в виде битовых масок" )
{
    bitstring_t sectorsAllow, sectorsDeny;
    int depth;
    Character *walker;
    Scripting::RegisterList::const_iterator i = args.begin( );

    checkTarget( );
    
    depth = (i == args.end( ) ? 4000 : (i++)->toNumber( ));
    walker = (i == args.end( ) || i->type == Register::NUMBER) ? 0 : wrapper_cast<CharacterWrapper>( *i++ )->getTarget( );
    sectorsAllow = (i == args.end( ) ? 0 : (i++)->toNumber( ));
    sectorsDeny= (i == args.end( ) ? 0 : (i++)->toNumber( ));
    
    FeniaDoorFunc df( walker, sectorsAllow, sectorsDeny );
    FeniaExtraExitFunc eef;
    FeniaPortalFunc pf;
    FeniaHookIterator iter( df, eef, pf, 5 );
    
    RegList::Pointer rooms( NEW );
    PathWithDepthComplete complete( depth, rooms );

    room_traverse( target, iter, complete, 10000 );

    return wrap(rooms);
}

NMI_INVOKE( RoomWrapper, traverseTo, "(target, walker, sectorsAllow, sectorsDeny): построит путь до цели target для чара walker, с разрешенными-запрещенными типами местности в виде битовых масок" )
{
    bitstring_t sectorsAllow, sectorsDeny;
    Room *targetRoom;
    Character *walker;
    Scripting::RegisterList::const_iterator i = args.begin( );

    checkTarget( );
    
    targetRoom = (i == args.end( ) ? target : wrapper_cast<RoomWrapper>( *i++ )->getTarget( ));
    walker = (i == args.end( ) || i->type == Register::NUMBER) ? 0 : wrapper_cast<CharacterWrapper>( *i++ )->getTarget( );
    sectorsAllow = (i == args.end( ) ? 0 : (i++)->toNumber( ));
    sectorsDeny= (i == args.end( ) ? 0 : (i++)->toNumber( ));
    
    FeniaDoorFunc df( walker, sectorsAllow, sectorsDeny );
    FeniaExtraExitFunc eef;
    FeniaPortalFunc pf;
    FeniaHookIterator iter( df, eef, pf, 5 );
    
    RegList::Pointer rooms( NEW );
    PathToTargetComplete complete( targetRoom, rooms );

    room_traverse( target, iter, complete, 10000 );

    return wrap(rooms);
}

// Breadth-first, so the first node past maxDepth means the target is not
// within reach and the walk can stop there.
struct DistanceWithinComplete {
    typedef NodesEntry<RoomTraverseTraits> MyNodesEntry;
    DistanceWithinComplete( Room *t, int d, int &r ) : target( t ), maxDepth( d ), result( r )
    {
    }

    inline bool operator () ( const MyNodesEntry *const head, bool last )
    {
        if (head->generation > maxDepth)
            return true;

        if (head->node != target)
            return false;

        result = head->generation;
        return true;
    }

    Room *target;
    int maxDepth;
    int &result;
};

NMI_INVOKE( RoomWrapper, distanceTo, "(target, maxDepth[, walker]): сколько шагов до комнаты target для чара walker, или -1, если дальше maxDepth или не дойти" )
{
    checkTarget( );
    Room *targetRoom = argnum2room( args, 1 );
    int maxDepth = argnum2number( args, 2 );
    Character *walker = args.size( ) > 2 ? argnum2character( args, 3 ) : 0;

    if (targetRoom == target)
        return Register( 0 );

    FeniaDoorFunc df( walker );
    FeniaExtraExitFunc eef;
    FeniaPortalFunc pf;
    FeniaHookIterator iter( df, eef, pf, 5 );

    int result = -1;
    DistanceWithinComplete complete( targetRoom, maxDepth, result );

    // maxDepth is a leash, a few rooms: 3000 nodes covers it and keeps the
    // per-call node array small.
    room_traverse( target, iter, complete, 3000 );

    return Register( result );
}

// Stops on the first room of the target area: breadth-first, so that is the
// nearest way in. Records the roads, not the rooms, for make_speedwalk.
struct PathToAreaComplete {
    typedef NodesEntry<RoomTraverseTraits> MyNodesEntry;

    PathToAreaComplete( AreaIndexData *a, bool &f, RoomTraverseResult &p )
                : area( a ), found( f ), path( p )
    {
    }

    inline bool operator () ( const MyNodesEntry *const head, bool last )
    {
        if (head->node->areaIndex( ) != area)
            return false;

        for (const MyNodesEntry *i = head; i->prev; i = i->prev)
            path.push_front( i->hook );

        found = true;
        return true;
    }

    AreaIndexData *area;
    bool &found;
    RoomTraverseResult &path;
};

NMI_INVOKE( RoomWrapper, speedwalkToArea, "(area[, walker]): строка бега (как у команды путь) до ближайшей комнаты зоны area для чара walker, на его языке; пустая строка, если дороги нет или уже в зоне. Запертые двери не проходит" )
{
    checkTarget( );
    AreaIndexData *area = wrapper_cast<AreaIndexWrapper>( argnum( args, 1 ) )->getTarget( );
    Character *walker = 0;

    if (args.size( ) > 1 && argnum( args, 2 ).type == Register::OBJECT)
        walker = argnum2character( args, 2 );

    if (target->areaIndex( ) == area)
        return Register( DLString::emptyString );

    FeniaDoorFunc df( walker );
    FeniaExtraExitFunc eef;
    FeniaPortalFunc pf;
    FeniaHookIterator iter( df, eef, pf );

    bool found = false;
    RoomTraverseResult path;
    PathToAreaComplete complete( area, found, path );

    room_traverse( target, iter, complete, 10000 );

    if (!found || path.empty( ))
        return Register( DLString::emptyString );

    ostringstream buf;
    make_speedwalk( path, buf, walker ? Player::displayLang( walker ) : LANG_DEFAULT );
    return Register( buf.str( ) );
}

NMI_GET( RoomWrapper, resetMobiles, "список внумов мобов, которые ресетятся в этой комнате") 
{
    RegList::Pointer rc(NEW);
    
    checkTarget( );
    
    for (auto &pReset: target->pIndexData->resets)
        if (pReset->command == 'M')
            rc->push_back( Register( pReset->arg1 ) );

    return wrap(rc);
}    

NMI_INVOKE( RoomWrapper, api, "(): печатает этот API" )
{
    ostringstream buf;
    Scripting::traitsAPI<RoomWrapper>( buf );
    return Register( buf.str( ) );
}

NMI_INVOKE( RoomWrapper, rtapi, "(): печатает все поля и методы, установленные в runtime" )
{
    ostringstream buf;
    traitsAPI( buf );
    return Register( buf.str( ) );
}

NMI_INVOKE( RoomWrapper, clear, "(): очистка всех runtime полей" )
{
    guts.clear( );
    self->changed();
    return Register( );
}

NMI_INVOKE(RoomWrapper, isWater, "(): является ли эта комната водной или подводной")
{
    checkTarget();
    return RoomUtils::isWater(target);
}

NMI_INVOKE(RoomWrapper, isOutside, "(): находится ли комната снаружи помещения")
{
    checkTarget();
    return RoomUtils::isOutside(target);
}

NMI_INVOKE(RoomWrapper, hasWaterParticles, "(): достаточно ли водяных паров в комнате")
{
    checkTarget();
    return RoomUtils::hasWaterParticles(target);
}

NMI_INVOKE(RoomWrapper, isNature, "(): является ли комната дикой местностью")
{
    checkTarget();
    return RoomUtils::isNature(target);
}

NMI_INVOKE(RoomWrapper, hasDust, "(): достаточно ли пыли или песка в комнате")
{
    checkTarget();
    return RoomUtils::hasDust(target);
}

NMI_INVOKE(RoomWrapper, hasParticles, "(): достаточно ли разных частиц в комнате")
{
    checkTarget();
    return RoomUtils::hasParticles(target);
}

NMI_INVOKE( RoomWrapper, isAffected, "(skill): находится ли комната под воздействием аффекта с данным именем" )
{
    Skill *skill = args2skill(args);
    
    checkTarget( );

    if (skill)
        return target->isAffected( skill->getIndex( ) );
    else
        return false;
}

NMI_GET( RoomWrapper, affected, "список (List) всех аффектов на комнате (структура .Affect)" )
{
    checkTarget();
    RegList::Pointer rc(NEW);

    for (auto &paf: target->affected) 
        rc->push_back( AffectWrapper::wrap( *paf ) );
        
    return wrap(rc);
}

NMI_INVOKE( RoomWrapper, affectAdd, "(aff): повесить новый аффект (.Affect)" )
{
    checkTarget( );
    AffectWrapper *aw;
    
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
    
    aw = wrapper_cast<AffectWrapper>( args.front( ) );
    target->affectTo(&(aw->getTarget()));
    return Register( );
}

NMI_INVOKE( RoomWrapper, affectJoin, "(aff): усилить существующий аффект или повесить новый (.Affect)" )
{
    checkTarget( );
    AffectWrapper *aw;
    
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
    
    aw = wrapper_cast<AffectWrapper>( args.front( ) );
    target->affectJoin(&(aw->getTarget()));
    return Register( );
}

NMI_INVOKE( RoomWrapper, affectStrip, "(skill[,verbose]): снять с комнаты все аффекты от умения по имени skill, показав сообщение о спадании (verbose)" )
{
    checkTarget( );
    Skill *skill = argnum2skill(args, 1);
    bool verbose = args.size() > 1 ? argnum2boolean(args, 2) : false;

    target->affectStrip(skill->getIndex(), verbose);
    return Register( );
}

NMI_INVOKE( RoomWrapper, affectReplace, "(.Affect): удалить все аффекты этого типа и повесить новый" )
{
    checkTarget( );
    AffectWrapper *aw;

    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );

    aw = wrapper_cast<AffectWrapper>( args.front( ) );        
    target->affectStrip(aw->getTarget().type);
    target->affectJoin( &(aw->getTarget()) );
    return Register( );
}

NMI_INVOKE( RoomWrapper, affectFind, "(skill,ch): найти аффект с данным именем и владельцем-персонажем" )
{
    Skill *skill = argnum2skill(args, 1);
    Character *owner = argnum2character(args, 2);
    
    checkTarget();

    for (auto &paf: target->affected) 
        if (paf->type.getElement() == skill && paf->sources.getOwner() == owner)
            return AffectWrapper::wrap(*paf);

    return Register();
}

NMI_GET(RoomWrapper, behaviors, "список имен всех поведений")
{
    checkTarget();

    RegList::Pointer rc(NEW);

    for (auto &b: target->pIndexData->behaviors.toSet()) 
        rc->push_back(
            Register(
                behaviorManager->find(b)->getName()));

    return ::wrap(rc);
}

NMI_SET(RoomWrapper, behaviors, "список имен всех поведений")
{
    checkTarget();
    arg2globalBitvector<Behavior>(arg, target->pIndexData->behaviors);
    target->pIndexData->areaIndex->changed = true;
}

NMI_INVOKE(RoomWrapper, hasBehavior, "(bhvName): true если среди поведений комнаты есть указанное")
{
    checkTarget();

    DLString bhvName = args2string(args);
    Behavior *bhv = behaviorManager->findExisting(bhvName);
    if (!bhv)
        throw Scripting::Exception("Behavior " + bhvName + " doesnt exist");

    return Register(target->pIndexData->behaviors.isSet(bhv->getIndex()));
}

NMI_GET(RoomWrapper, props, "Map (структура) из свойств поведения, ключ - имя поведения") 
{
    checkTarget();
    return JsonUtils::toRegister(target->pIndexData->props);
}

NMI_INVOKE(RoomWrapper, setProperty, "(key,subkey,value): установить значение props[key][subkey] в value")
{
    checkTarget();
    DLString key = argnum2string(args, 1);
    DLString subkey = argnum2string(args, 2);
    DLString value = argnum2string(args, 3);

    if (value.isNumber()) {
        target->pIndexData->props[key][subkey] = value.toInt();
    } else {
        target->pIndexData->props[key][subkey] = value;
    }

    target->area->pIndexData->changed = true;

    return Register();
}

/** A text argument for a temporary extra description: a .mm(en, ru, ua) or
 *  ._(ru) message fills every language, a plain string goes to RU, which
 *  getForLang shows to readers of the other languages. null is empty. */
static XMLMultiString arg2multistring( const Register &arg )
{
    XMLMultiString result;

    if (arg.type == Register::NONE)
        return result;

    if (arg.type == Register::OBJECT) {
        MultiMessageWrapper *mmw = arg.toHandler( ).getDynamicPointer<MultiMessageWrapper>( );
        if (mmw) {
            for (int l = LANG_MIN; l < LANG_MAX; l++)
                result[(lang_t)l] = mmw->getMulti( ).getMessage( (lang_t)l );
            return result;
        }
    }

    result[LANG_RU] = arg.toString( );
    return result;
}

NMI_INVOKE( RoomWrapper, tempDescrSet, "(keyword, text, mark): add or replace a temporary extra description: memory only, never saved to the area file, gone after a reboot. Answers look/read/examine <keyword> after the room's own extra descriptions, to whole words of keyword only. text and mark: a string or .mm(en, ru, ua). mark (required, null or \"\" for none) is a line shown under the room description while it exists" )
{
    checkTarget( );

    DLString keyword = argnum2string( args, 1 );
    keyword.stripWhiteSpace( );
    if (keyword.empty( ))
        throw Scripting::IllegalArgumentException( );

    XMLMultiString text = arg2multistring( argnum( args, 2 ) );
    XMLMultiString mark = arg2multistring( argnum( args, 3 ) );

    RoomTempDescr::set( target, keyword, text, mark );
    return Register( );
}

NMI_INVOKE( RoomWrapper, tempDescrGet, "(keyword[, lang]): text of the temporary extra description with exactly this keyword string, in language lang (0=en, 1=ru, 2=ua, default ru), or null if there is none" )
{
    checkTarget( );

    ExtraDescription *ed = RoomTempDescr::find( target, argnum2string( args, 1 ) );
    if (!ed)
        return Register( );

    lang_t lang = args.size( ) > 1 ? argnum2lang( args, 2 ) : LANG_DEFAULT;
    return Register( ed->description.getForLang( lang ) );
}

NMI_INVOKE( RoomWrapper, tempDescrClear, "(keyword): remove the temporary extra description with exactly this keyword string; true if there was one" )
{
    checkTarget( );
    return Register( RoomTempDescr::clear( target, argnum2string( args, 1 ) ) );
}
