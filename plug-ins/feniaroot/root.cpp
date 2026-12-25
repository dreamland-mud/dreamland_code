/* $Id: root.cpp,v 1.1.4.35.6.25 2009/11/08 17:46:27 rufina Exp $
 *
 * ruffina, 2004
 */
#include <cmath>
#include <math.h>
#include <string.h>
#include <sys/stat.h>
#include <stdio.h>
#include <time.h>
#include <fstream>
#include <set>

#include "logstream.h"
#include "iconvmap.h"
#include "dldirectory.h"
#include "dlfilestream.h"
#include "morphology.h"
#include "core/object.h"
#include "npcharacter.h"
#include "pcharacter.h"
#include "pcharactermanager.h"
#include "room.h"
#include "interprethandler.h"
#include "descriptor.h"
#include "wiznet.h"
#include "infonet.h"
#include "messengers.h"
#include "clan.h"
#include "clanmanager.h"
#include "commonattributes.h"
#include "skillgroup.h"
#include "subprofession.h"
#include "language.h"
#include "languagemanager.h"
#include "websocketrpc.h"
#include "dreamland.h"
#include "weather.h"
#include "move_utils.h"
#include "math_utils.h"
#include "weapongenerator.h"
#include "weaponcalculator.h"
#include "armorgenerator.h"
#include "magicitemgenerator.h"
#include "itemmodel.h"
#include "itemeconomy.h"
#include "damage.h"
#include "weapontier.h"
#include "act.h"
#include "lang.h"
#include "fight.h"
#include "magic.h"
#include "configurable.h"
#include "json_utils_ext.h"
#include "subclass.h"
#include "lasthost.h"
#include "lastdevice.h"
#include "hostindex.h"
#include "netlists.h"
#include "ban.h"
#include "roomutils.h"
#include "merc.h"
#include "damageflags.h"
#include "attacks.h"
#include "loadsave.h"
#include "instances.h"
#include "instancelife.h"
#include "calendar_utils.h"
#include "material-table.h"
#include "stats_apply.h"
#include "tohit.h"
#include "mudtags.h"
#include "behavior.h"
#include "helpmanager.h"
#include "player_utils.h"
#include "xmlattributestatistic.h"
#include "string_utils.h"

#include "root.h"
#include "airequest.h"
#include "nannyhandler.h"
#include "nativeext.h"
#include "idcontainer.h"
#include "regcontainer.h"
#include "reglist.h"
#include "objectwrapper.h"
#include "roomwrapper.h"
#include "characterwrapper.h"
#include "playerwrapper.h"
#include "mobindexwrapper.h"
#include "structwrappers.h"
#include "skillwrapper.h"
#include "objindexwrapper.h"
#include "areaindexwrapper.h"
#include "spellwrapper.h"
#include "affecthandlerwrapper.h"
#include "wrappermanager.h"
#include "affectwrapper.h"
#include "tableswrapper.h"
#include "schedulerwrapper.h"
#include "commandwrapper.h"
#include "areaquestwrapper.h"
#include "autoquestwrapper.h"
#include "questmanager.h"
#include "accountmanager.h"
#include "accountaudit.h"
#include "transferlog.h"
#include "questregistrator.h"
#include "questscrollhook.h"
#include "behaviorwrapper.h"
#include "wordeffectwrapper.h"
#include "liquid.h"
#include "codesource.h"
#include "context.h"
#include "nodes.h"
#include "subr.h"
#include "fenia/handler.h"
#include "multimessagewrapper.h"
#include "wrap_utils.h"

#include "def.h"

Profession * find_prof_unstrict( const DLString &className);

using namespace std;
using namespace Scripting;

NMI_INIT(Root, "корневой объект");

static int check_range(const Register &arg, int min, int max)
{
    int n = arg.toNumber();
    if (n < min || n > max)
        throw Scripting::IllegalArgumentException();
    return n;
}

static DLString arg2string(const RegisterList &args)
{
    if (args.empty())
        return "<empty>";
    return args.front().toString();
}

/*
 * METHODS
 */

NMI_INVOKE( Root, Map , "(): конструктор для структуры") 
{
    return Register::handler<IdContainer>();
}

NMI_INVOKE( Root, Array, "(): конструктор для массива") 
{
    return Register::handler<RegContainer>();
}

NMI_INVOKE( Root, List , "(): конструктор для списка") 
{
    return Register::handler<RegList>();
}

NMI_INVOKE( Root, Affect, "([skill[,level,duration,location,mod,where,bits]]): конструктор для аффекта умения skill или пустого" )
{
    if (args.empty( ))
        return Register::handler<AffectWrapper>( );
    else {
        AffectWrapper::Pointer aff( NEW, args );
        Scripting::Object *obj = &Scripting::Object::manager->allocate( );

        obj->setHandler( aff );
        return Register( obj );
    }
}

DLString regfmt(Character *to, const RegisterList &argv);

NMI_INVOKE( Root, fmt, "(args): отформатировать строку, см. статью вики про функции вывода")
{
    return regfmt( NULL, args );
}

NMI_INVOKE( Root, fmtLang, "(lang, fmt, args): как .fmt, но целиком рендерит в фиксированном языке lang (0=EN, 1=RU, 2=UA), включая склонение имён и %N/%C/%O, без зрителя. Для broadcast-склейки: собери по строке на каждый язык и передай их в .mm(en, ru, ua) как %s-аргумент.")
{
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );

    int lang = args.front( ).toNumber( );
    if (lang < 0 || lang >= LANG_MAX)
        throw Scripting::IllegalArgumentException( );

    // Drop the leading lang arg; the tail is an ordinary (format, args...) list.
    RegisterList rest = args;
    rest.pop_front( );

    // Force viewerLang() to `lang` for the whole synchronous render, so the
    // format frame, any %s MultiMessage args, and declined %N/%C/%O nouns all
    // resolve to `lang` even with a NULL recipient. Mirrors C++ fmtLang().
    ForcedViewerLang scope( (lang_t)lang );
    return regfmt( NULL, rest );
}

/*----------------------------------------------------------------------------
 * Trilinguality: ._(ru) -- wrap a hard-coded Russian phrase into a MultiMessage
 * that the output path (regfmt) resolves to each recipient's language.
 * The originating script FILE is captured here from the interpreter call stack
 * so the translation catalog can be keyed by (FILE, ru). See Trello 2594.
 *--------------------------------------------------------------------------*/
static DLString currentFeniaFile( )
{
    using namespace Scripting;

    // Walk the current node-trace back to the innermost node that carries a
    // source, mirroring CodeSourceRef::operator<< and BTPushNode::print. The
    // trace is parent-linked (see context.h NodeTrace), not a `next` list.
    if (Context::current == 0)
        return DLString::emptyString;

    for (NodeTrace *nt = Context::current->nodeTrace; nt != 0; nt = nt->parent) {
        if (nt->node == 0)
            continue;
        CodeSource::Pointer cs = nt->node->source.source;
        if (cs)
            return cs->name;
    }

    return DLString::emptyString;
}

NMI_INVOKE( Root, _, "(msg): пометить русскую строку msg как переводимую (мультиязычное сообщение)")
{
    DLString ru = args.front( ).toString( );
    DLString file = currentFeniaFile( );

    MultiMessageWrapper::Pointer w( NEW );
    w->init( ru, file );

    Scripting::Object *obj = &Scripting::Object::manager->allocate( );
    obj->setHandler( w );
    return Register( obj );
}

NMI_INVOKE( Root, mm, "(en, ru, ua): мультиязычное сообщение из трёх явных строк (в отличие от ._(ru) НЕ ищет в каталоге). Передавай как %s-аргумент act/echo -- резолвится на язык КАЖДОГО зрителя, поэтому годится для broadcast со склонённым именем собственным (бог, зона), которое нельзя занести в каталог.")
{
    DLString en = argnum2string( args, 1 );
    DLString ru = argnum2string( args, 2 );
    DLString ua = argnum2string( args, 3 );

    MultiMessageWrapper::Pointer w( NEW );
    w->initExplicit( en, ru, ua );

    Scripting::Object *obj = &Scripting::Object::manager->allocate( );
    obj->setHandler( w );
    return Register( obj );
}

NMI_INVOKE( Root, print , "(msg): вывести строку msg в системные логи")
{
    LogStream::sendNotice() << ">> " << args.front().toString() << endl;
    return Register();
}

NMI_GET( Root, merchant_bank, "золото в мировом банке") 
{
    return Register((int)dreamland->getBalanceMerchantBank());
}

NMI_SET( Root, merchant_bank, "золото в мировом банке") 
{
    dreamland->setBalanceMerchantBank(arg.toNumber());
}

NMI_GET( Root, current_time, "текущее время в секундах") 
{
    return Register((int)dreamland->getCurrentTime( ));
}

NMI_GET(Root, boot_time, "when the server process started, in seconds; changes with every reboot or crash restart")
{
    return Register((int)dreamland->getBootTime( ));
}

NMI_GET(Root, current_time_millis, "текущее время в миллисекундах") 
{
    struct timeval now;
    gettimeofday(&now, NULL);
    int millis = now.tv_sec*1000 + now.tv_usec/1000;
    return millis;
}

NMI_INVOKE( Root, getCurrentTime , "(): текущее время в секундах") 
{
    return Register((int)dreamland->getCurrentTime( ));
}

NMI_GET( Root, world_time, "внутримировое время в минутах (игровых часах)") 
{
    return Register((int)dreamland->getWorldTime( ));
}

NMI_SET( Root, world_time, "внутримировое время в минутах (игровых часах)") 
{
    dreamland->setWorldTime(arg.toNumber());
}

NMI_INVOKE( Root, saveConfig, "(): сохранить конфигурацию DreamLand на диск")
{
    try {
        dreamland->save(false);
    } catch (const ::Exception &e) {
        return Register(e.what());
    }
    return Register();
}

NMI_INVOKE( Root, loadConfig, "(): считать конфигурацию DreamLand с диска")
{
    try {
        dreamland->load(false);
    } catch (const ::Exception &e) {
        return Register(e.what());
    }
    return Register();
}

NMI_GET( Root, options, "глобальные флаги (.tables.dreamland_flags)") 
{
    return (int)dreamland->getOptions().getValue();
}

NMI_SET( Root, options, "глобальные флаги (.tables.dreamland_flags)") 
{
    dreamland->getOptions().setValue(
        arg2flag(arg, dreamland_flags));
}

NMI_INVOKE( Root, get_obj_world_unique , "(vnum, ch): ищет в мире предмет с этим внумом, принадлежащий ch")
{
    int vnum = argnum2number(args, 1);
    Character *ch = argnum2character(args, 2);
    ::Object *obj = get_obj_world_unique(vnum, ch);
    return WrapperManager::getThis()->getWrapper(obj);
}

NMI_INVOKE( Root, get_char_world , "(name): ищет в мире чара с указанным именем")
{
    Character *wch;
    const char *name = args.front( ).toString( ).c_str( );
    
    for (wch = char_list; wch; wch = wch->next) 
        if (is_name( name, wch->getNameC() ))
            return WrapperManager::getThis( )->getWrapper(wch); 

    return Register( );
}

NMI_INVOKE( Root, get_mob_index , "(vnum): возвращает прототип моба с заданным vnum")
{
    int vnum;
    MOB_INDEX_DATA *pIndex;
    
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
        
    vnum = args.front( ).toNumber( );
    pIndex = ::get_mob_index( vnum );
    
    return WrapperManager::getThis( )->getWrapper( pIndex );
}

NMI_INVOKE( Root, get_obj_index , "(vnum): возвращает прототип предмета с заданным vnum")
{
    int vnum;
    OBJ_INDEX_DATA *pIndex;
    
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
        
    vnum = args.front( ).toNumber( );
    pIndex = ::get_obj_index( vnum );
    
    return WrapperManager::getThis( )->getWrapper( pIndex );
}

NMI_INVOKE( Root, get_room_index , "(vnum): возвращает комнату с заданным vnum")
{
    int vnum;
    Room *room;
    
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
        
    vnum = args.front( ).toNumber( );
    room = ::get_room_instance( vnum );
    
    return WrapperManager::getThis( )->getWrapper( room ); 
}

// Why the last instanceOpen opened nothing, for .instanceRefusal.
static DLString lastInstanceRefusal;

NMI_INVOKE( Root, instanceOpen, "(areaFile, vnums, owner[, options]): opens a private copy of the rooms in List vnums (all rooms of the area when vnums is null or empty) for player owner and returns its id, or 0 (why: .instanceRefusal). options is a Map: exit = vnum of the public room the copy leads out to, by default the room owner stands in; mode = \"login\" keeps the copy out of the limit of 6 opened by a mortal per hour; respawn = \"dungeon\" (resets while somebody is inside), \"none\" (never resets after opening) or null (the area's own rules); replace = true closes the owner's live copy once this one is open, instead of refusing; seal = true lets no mortal player out to a public room by any move (death and quit still do) until .instanceUnseal; corpses = \"stay\" keeps a player corpse where it fell, and it dies with the copy; keepKeyDoors = true: a reset leaves a door that has a key as the players left it; resetMinutes = N (1 to 10080) resets the copy every N minutes of wall clock, whoever is inside. Nobody is moved in" )
{
    lastInstanceRefusal = DLString::emptyString;

    if (args.size( ) < 3)
        throw Scripting::NotEnoughArgumentsException( );

    DLString file = argnum2string( args, 1 );
    AreaIndexData *pArea = get_area_index( file );
    if (!pArea)
        throw Scripting::Exception( "instanceOpen: no area file " + file );

    std::vector<int> vnums;
    const Register &vreg = argnum( args, 2 );
    if (vreg.type != Register::NONE)
        for (auto &v: *arg2reglist( vreg ))
            vnums.push_back( v.toNumber( ) );

    PCharacter *owner = argnum2player( args, 3 );

    Json::Value options( Json::objectValue );
    if (args.size( ) > 3)
        options = JsonUtils::fromRegister( argnum( args, 4 ) );

    // A wrong exit would silently become the owner's room: say so instead.
    if (options.isObject( ) && options.isMember( "exit" )) {
        const Json::Value &exitVnum = options["exit"];
        if (!exitVnum.isInt( ) || exitVnum.asInt( ) <= 0 || !get_room_instance( exitVnum.asInt( ) ))
            throw Scripting::Exception( "instanceOpen: options.exit is not the vnum of a room" );
    }

    // A misspelt respawn would silently keep the area's rules.
    if (options.isObject( ) && options.isMember( "respawn" )) {
        const Json::Value &respawn = options["respawn"];
        if (!respawn.isNull( )
            && (!respawn.isString( ) || (respawn.asString( ) != "dungeon" && respawn.asString( ) != "none")))
            throw Scripting::Exception( "instanceOpen: options.respawn is not dungeon or none" );
    }

    // The rest is read where it acts: a misspelt value would silently do nothing.
    if (options.isObject( )) {
        static const char *flags[] = { "seal", "keepKeyDoors", "replace" };
        for (const char *flag: flags)
            if (options.isMember( flag )) {
                const Json::Value &v = options[flag];
                if (!v.isNull( ) && !v.isBool( ) && !v.isInt( ))
                    throw Scripting::Exception( DLString( "instanceOpen: options." ) + flag + " is not true or false" );
            }

        if (options.isMember( "corpses" )) {
            const Json::Value &v = options["corpses"];
            if (!v.isNull( ) && (!v.isString( ) || v.asString( ) != "stay"))
                throw Scripting::Exception( "instanceOpen: options.corpses is not stay" );
        }

        if (options.isMember( "resetMinutes" )) {
            const Json::Value &v = options["resetMinutes"];
            if (!v.isNull( ) && (!v.isInt( ) || v.asInt( ) < 1 || v.asInt( ) > 10080))
                throw Scripting::Exception( "instanceOpen: options.resetMinutes is not a number of minutes" );
        }
    }

    InstanceRefusal refusal;
    Area *copy = instance_create( pArea, vnums, owner, options, refusal );
    lastInstanceRefusal = instance_refusal_name( refusal );

    if (refusal == INSTANCE_BAD_ROOMS)
        throw Scripting::Exception( "instanceOpen: no such room in " + file );

    return Register( copy ? copy->id : 0 );
}

NMI_INVOKE( Root, instanceRoom, "(id, vnum): the room with this vnum in private copy id, or null. Answers for a closing copy too, until it is closed (onInstanceClose)" )
{
    Area *copy = instance_find_listed( argnum2number( args, 1 ) );
    if (!copy)
        return Register( );

    map<int, Room *>::iterator r = copy->rooms.find( argnum2number( args, 2 ) );
    if (r == copy->rooms.end( ))
        return Register( );

    return wrap( r->second );
}

NMI_INVOKE( Root, instanceInfo, "(id): Map about private copy id, or null: owner (Map name, id), guests (Array: iterate .values), exit, created, lastReset, options, emptyTicks, holds (Map player name: unix time, see .instanceHold), unsealed, closing and closeReason once it is closing, and id, area (file name), rooms, players, age (area ticks since its last reset). Answers for a closing copy too, until it is closed (onInstanceClose)" )
{
    Area *copy = instance_find_listed( argnum2number( args, 1 ) );
    if (!copy)
        return Register( );

    Json::Value info = copy->info;
    info["id"] = copy->id;
    info["area"] = copy->pIndexData->area_file->file_name;
    info["rooms"] = (int)copy->rooms.size( );
    info["players"] = copy->nplayer;
    info["age"] = copy->age;

    return JsonUtils::toRegister( info );
}

NMI_INVOKE( Root, instanceClose, "(id[, reason]): closes live private copy id. Nobody can enter it from now on. At the start of the next pulse onInstanceClose fires with reason (default \"imm\"), then players go to its exit room, player corpses too, every other mob and floor item is destroyed. true if it was open. Safe from the copy's own triggers" )
{
    Area *copy = instance_find( argnum2number( args, 1 ) );
    if (!copy)
        return Register( false );

    DLString reason = "imm";
    if (args.size( ) > 1 && argnum( args, 2 ).type != Register::NONE)
        reason = argnum2string( args, 2 );

    return Register( instance_close_request( copy, reason ) );
}

NMI_INVOKE( Root, instanceGuest, "(id, ch[, add]): lets player ch into live private copy id, on top of its owner; with add false takes ch off the guest list instead (an owner stays the owner of record but is admitted no more). true if the copy is live" )
{
    if (args.size( ) < 2)
        throw Scripting::NotEnoughArgumentsException( );

    Area *copy = instance_find( argnum2number( args, 1 ) );
    PCharacter *guest = argnum2player( args, 2 );
    bool add = args.size( ) < 3 || argnum( args, 3 ).toBoolean( );
    if (!copy)
        return Register( false );

    if (!add)
        return Register( instance_remove_guest( copy, guest->getName( ) ) );

    return Register( instance_add_guest( copy, guest->getName( ) ) );
}

NMI_INVOKE( Root, instanceHold, "(id, ch, until): player ch (or a player name: a deleted character) left live private copy id in the middle of a run (quit) and may come back: the copy is not closed as empty before unix time until. One hold per player, the last call wins; until 0 (or a time already past) drops the hold. .instanceInfo lists them as holds (Map name: until). true if the copy is live" )
{
    if (args.size( ) < 3)
        throw Scripting::NotEnoughArgumentsException( );

    Area *copy = instance_find( argnum2number( args, 1 ) );
    DLString name;
    if (argnum( args, 2 ).type == Register::STRING)
        name = argnum2string( args, 2 );
    else
        name = argnum2player( args, 2 )->getName( );
    Json::Int64 until = argnum2number( args, 3 );
    if (!copy || name.empty( ))
        return Register( false );

    if (until <= (Json::Int64)dreamland->getCurrentTime( )) {
        if (copy->info.isMember("holds") && copy->info["holds"].isObject( ))
            copy->info["holds"].removeMember( name );
        return Register( true );
    }

    if (!copy->info["holds"].isObject( ))
        copy->info["holds"] = Json::Value(Json::objectValue);
    copy->info["holds"][name] = until;
    return Register( true );
}

NMI_INVOKE( Root, instanceUnseal, "(id): lifts the seal of live private copy id (option seal of .instanceOpen): mortals may leave it by any move from now on. true if the copy is live" )
{
    Area *copy = instance_find( argnum2number( args, 1 ) );
    if (!copy)
        return Register( false );

    copy->info["unsealed"] = true;
    return Register( true );
}

NMI_GET( Root, instanceRefusal, "why the last .instanceOpen opened nothing: \"total\" (the cap of live copies), \"owner\" (the owner has a live copy), \"rate\" (6 copies opened within the hour), or \"\" after a success" )
{
    return Register( lastInstanceRefusal );
}

NMI_GET( Root, instances, "List of the ids of all live private area copies, oldest first" )
{
    RegList::Pointer list(NEW);
    std::vector<Area *> copies;

    instance_list( copies );
    for (Area *copy: copies)
        list->push_back( Register( copy->id ) );

    return wrap( list );
}

NMI_GET( Root, instanceCap, "most private area copies alive at once" )
{
    return Register( INSTANCE_MAX_TOTAL );
}

NMI_GET( Root, instanceShells, "number of room shells closed private copies left allocated since the boot" )
{
    return Register( instance_shell_count( ) );
}

NMI_INVOKE( Root, get_area_index , "(filename): возвращает зону с этим именем файла")
{
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
        
    AreaIndexData *pArea = ::get_area_index(args2string(args));
    
    return WrapperManager::getThis( )->getWrapper( pArea ); 
}

NMI_INVOKE( Root, attackDamage, "(attack): тип повреждения (имя из .tables.damage_table) атаки attack (имя или число из .tables.weapon_flags), как у удара этой атакой")
{
    int attack = argnum2flag(args, 1, weapon_flags);
    if (attack < 0 || attack >= weapon_flags.size)
        throw Scripting::Exception(argnum(args, 1).toString() + ": attack does not exist.");

    int dam = ::attack_damage(attack);
    if (dam == -1)
        dam = DAM_BASH;
    return Register( damage_table.name(dam) );
}

NMI_INVOKE( Root, min, "(a, b): минимальное из двух чисел a и b") 
{
    if (args.size( ) != 2)
        throw Scripting::NotEnoughArgumentsException( );
    
    return Register( ::min(args.front( ).toNumber( ), args.back( ).toNumber( )) );
}

NMI_INVOKE( Root, max, "(a, b): максимальное из двух чисел a и b") 
{
    if (args.size( ) != 2)
        throw Scripting::NotEnoughArgumentsException( );
    
    return Register( ::max(args.front( ).toNumber( ), args.back( ).toNumber( )) );
}

NMI_INVOKE( Root, urange, "(a, x, b): ограничить число х сверху и снизу") 
{
    int a = argnum2number(args, 1);
    int x = argnum2number(args, 2);
    int b = argnum2number(args, 3);
    return URANGE(a, x, b);
}

NMI_INVOKE( Root, abs, "(n): модуль числа n") 
{
    int x;

    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );

    x = args.front( ).toNumber( );
    return ::abs( x );
}

NMI_INVOKE( Root, sqrt, "(n): квадратный корень положительного числа n, округленный вниз") 
{
    int x = max(0, args2number(args));
    return Register((int)::sqrt(x));
}

NMI_INVOKE( Root, dice, "(x, y): x раз кинуть кубик с y гранями") 
{
    int a = argnum2number(args, 1);
    int b = argnum2number(args, 2);

    return Register( ::dice( a, b ) );
}

NMI_INVOKE(Root, power, "(A, B): возвращает строку с A в степени B, A и B рациональные числа (в т.ч. в виде строки)")
{
    float a = argnum2float(args, 1);
    float b = argnum2float(args, 2);
    int a_int = (int)a;
    int b_int = (int)b;

    if (a == a_int && b == b_int)
        return (int)pow(a_int, b_int);

    try {
        float result = powf(a, b);
        return std::to_string(result);

    } catch (const std::exception &e) {
        throw Scripting::Exception("Invalid power operands: " + DLString(e.what()));
    }
}

NMI_INVOKE(Root, add, "(A, B): A+B, A и B рациональные числа (в т.ч. в виде строки)")
{
    float a = argnum2float(args, 1);
    float b = argnum2float(args, 2);
    int a_int = (int)a;
    int b_int = (int)b;

    if (a == a_int && b == b_int)
        return a_int + b_int;

    try {
        return std::to_string(a+b);
    } catch (const std::exception &e) {
        throw Scripting::Exception("Invalid add operands: " + DLString(e.what()));
    }
}

NMI_INVOKE(Root, sub, "(A, B): A-B, A и B рациональные числа (в т.ч. в виде строки)")
{
    float a = argnum2float(args, 1);
    float b = argnum2float(args, 2);
    int a_int = (int)a;
    int b_int = (int)b;

    if (a == a_int && b == b_int)
        return a_int - b_int;

    try {
        return std::to_string(a-b);
    } catch (const std::exception &e) {
        throw Scripting::Exception("Invalid sub operands: " + DLString(e.what()));
    }
}

NMI_INVOKE(Root, mult, "(A, B): A*B, A и B рациональные числа (в т.ч. в виде строки)")
{
    float a = argnum2float(args, 1);
    float b = argnum2float(args, 2);
    int a_int = (int)a;
    int b_int = (int)b;

    if (a == a_int && b == b_int)
        return a_int * b_int;

    try {
        return std::to_string(a*b);
    } catch (const std::exception &e) {
        throw Scripting::Exception("Invalid mult operands: " + DLString(e.what()));
    }
}

NMI_INVOKE(Root, div, "(A, B): A/B, A и B рациональные числа (в т.ч. в виде строки)")
{
    float a = argnum2float(args, 1);
    float b = argnum2float(args, 2);

    if (b == 0.0)
        throw Scripting::Exception("Division by zero");

    try {
        return std::to_string(a/b);
    } catch (const std::exception &e) {
        throw Scripting::Exception("Invalid div operands: " + DLString(e.what()));
    }
}


NMI_INVOKE( Root, number_range , "(x, y): произвольное число в промежутке от x до y") 
{
    int a = argnum2number(args, 1);
    int b = argnum2number(args, 2);

    return Register( ::number_range( a, b ) );
}

NMI_INVOKE( Root, number_percent , "(): произвольное число от 1 до 100") 
{
    return Register( ::number_percent( ) );
}

NMI_INVOKE( Root, chance , "(x): true если x >= .number_percent()") 
{
    int a = argnum2number(args, 1);

    return Register( ::chance( a ) );
}

NMI_INVOKE( Root, chanceOneOf, "(x): true если .number_range(1, x) == 1") 
{
    if (args.size( ) < 1)
        throw Scripting::NotEnoughArgumentsException( );
    
    return Register( ::number_range( 1, args.front( ).toNumber( ) ) == 1);
}

NMI_INVOKE( Root, set_bit, "(mask, b): вернет логическое 'или' между mask и b") 
{
    RegisterList::const_iterator i;
    int a, bit;

    if (args.size( ) < 2)
        throw Scripting::NotEnoughArgumentsException( );
    
    i = args.begin( );
    a = i->toNumber( );
    i++;
    bit = i->toNumber( );

    return a | bit;
}

NMI_INVOKE( Root, set_bit_number, "(mask, n): вернет mask с установленными битом под номером n (т.е. mask | 1<<n)") 
{
    int mask = argnum2number(args, 1);
    int n = argnum2number(args, 2);
    check_range(n, 0, 31);
    return mask | (1<<n);
}

NMI_INVOKE( Root, unset_bit, "(mask, b): вернет mask со сброшенными битами из b") 
{
    RegisterList::const_iterator i;
    int a, bit;

    if (args.size( ) < 2)
        throw Scripting::NotEnoughArgumentsException( );
    
    i = args.begin( );
    a = i->toNumber( );
    i++;
    bit = i->toNumber( );

    return a & ~bit;
}

NMI_INVOKE( Root, isset_bit, "(mask, b): вернет логическое 'и' между mask и b") 
{
    RegisterList::const_iterator i;
    int a, bit;

    if (args.size( ) < 2)
        throw Scripting::NotEnoughArgumentsException( );
    
    i = args.begin( );
    a = i->toNumber( );
    i++;
    bit = i->toNumber( );

    return a & bit;
}

NMI_INVOKE( Root, eval , "(expr): выполнить феневое выражение expr") 
{
    if (args.empty())
        throw Scripting::NotEnoughArgumentsException( );
    
    const DLString &src = args.front().toString();
    Scripting::CodeSource &cs = Scripting::CodeSource::manager->allocate();
    
    cs.author = "<unknown>";
    cs.name = "<recursive eval>";

    cs.content = src;

    return cs.eval(Register( ));
}

NMI_INVOKE(Root, create_money, "(gold, silver): создает объект-деньги указанной стоимости")
{
    int gold = argnum2number(args, 1);
    int silver = argnum2number(args, 2);
    return wrap(
        Money::create(gold, silver));
}

inline bool 
delim(char c)
{
    return c == ' ' || c == '-';
}

NMI_INVOKE( Root, makeShort , "(s1,s2,...,s6): конструирует строку с палками из шести строк с падежами")
{
    if(args.size() != 6)
        throw Scripting::NotEnoughArgumentsException( );
   
    char strings[6][MAX_INPUT_LENGTH];
    char *cssp[6];
    
    int i;
    RegisterList::const_iterator ipos;
    
    for(i=0, ipos = args.begin();ipos != args.end();i++, ipos++) {
        strcpy(strings[i], ipos->toString().c_str());
        cssp[i] = strings[i];
    }

    DLString rc;
    
    for(;;) {
        /*skip spacess*/
        while(*cssp[0] && delim(*cssp[0]))
            rc += *cssp[0]++;
        
        for(i=1;i<6;i++)
            while(*cssp[i] && delim(*cssp[i]))
                cssp[i]++;

        /*check done*/
        for(i=0;i<6;i++)
            if(*cssp[i])
                break;
        
        if(i == 6)
            break;

        /*copy matches*/
        for(;;) {
            for(i=0;i<5;i++)
                if(!*cssp[i] || !*cssp[i+1] || *cssp[i] != *cssp[i+1])
                    break;
                    
            if(i < 5)
                break;

            rc += *cssp[0];
            
            for(i=0;i<6;i++)
                cssp[i]++;
        }
        
        /*copy difference*/
        for(i=0;i<6;i++) {
            rc += '|';
            for(;*cssp[i] && !delim(*cssp[i]);cssp[i]++)
                rc += *cssp[i];
        }
    }

    return rc;
}


NMI_INVOKE(Root, get_random_room, "(): произвольная комната из числа общедоступных" )
{
    RoomVector rooms;
    
    for (auto &r: roomInstances)
        if (r->isCommon() && !r->isPrivate())
            rooms.push_back(r);

    if (rooms.empty())
        return Register( );
    else {
        Room *r = rooms[::number_range(0, rooms.size() - 1)];
        return WrapperManager::getThis( )->getWrapper(r); 
    }
}

NMI_INVOKE(Root, get_random_room_vanish, "(ch): произвольная комната, куда разрешен vanish персонажу ch" )
{
    Character *ch = args2character(args);
    Room *r =  get_random_room_vanish(ch);
    if (!r)
        throw Scripting::Exception("No suitable room found for vanish");
        
    return WrapperManager::getThis( )->getWrapper(r); 
}

NMI_INVOKE(Root, date, "(): строка с датой, как ее видно по команде time" )
{
    ostringstream buf;

    make_date( buf );
    return Register( buf.str( ) );
}

NMI_INVOKE(Root, api, "(): печатает этот API" )
{
    ostringstream buf;
    
    Scripting::traitsAPI<Root>( buf );
    return Register( buf.str( ) );
}

NMI_INVOKE(Root, gecho, "(fmt, args): выдать отформатированное сообщение msg всем играющим" )
{
    Descriptor *d;

    if (args.empty())
        throw Scripting::NotEnoughArgumentsException( );
    
    for (d = descriptor_list; d != 0; d = d->next) {
        Character *wch = d->character;
        if (d->connected == CON_PLAYING && wch && wch->in_room)
            wch->pecho(POS_RESTING, "%s", regfmt(wch, args).c_str());
    }
    
    return Register( );
}

NMI_INVOKE(Root, discord, "(msg): послать сообщение в чат Discord (не забудь вначале добавить иконку)")
{
    DLString msg = args2string(args);
    send_to_discord_stream(msg);
    return Register( );
}

NMI_INVOKE(Root, discord_clan, "(msg): послать сообщение в общий канал Discord со значком клана")
{
    DLString msg = args2string(args);
    send_discord_clan(msg);
    return Register( );
}

NMI_INVOKE(Root, notifyAdmins, "(subject, body): письмо богам на dreamland.mud@gmail.com о том, что требует их решения (обычный текст, без цветов); не больше 30 писем в час; true если письмо в очереди")
{
    DLString subject = argnum2string( args, 1 );
    DLString body = argnum2string( args, 2 );
    return Register( send_admin_email( subject, body ) );
}

static IconvMap notifyKoi2utf("koi8-u", "utf-8");

// Notices per hour across all players: a Fenia hook that misfires in a loop
// must not spam players' inboxes or get the bots rate-limited.
static const int NOTIFY_ACCOUNT_PER_HOUR = 60;
// Discord refuses a message over 2000 characters, Telegram over 4096.
static const size_t NOTIFY_DISCORD_MAX = 1990;
static const size_t NOTIFY_TELEGRAM_MAX = 4000;

static DLString notify_cut(const DLString &text, size_t size)
{
    if (text.size() <= size)
        return text;
    return String::truncate(text, size - 3) + "...";
}

// Append type to a comma separated list unless it is already there.
static void csv_add_unique(DLString &types, const DLString &type)
{
    if ((DLString(",") + types + ",").find("," + type + ",") != DLString::npos)
        return;
    if (!types.empty())
        types << ",";
    types << type;
}

NMI_INVOKE(Root, notifyAccount, "(name, subject, text): личное уведомление игроку name на все подтвержденные адреса его аккаунта -- почта, Telegram, Discord (без аккаунта -- только Discord, подтвержденный ботом); обычный текст, теги и цвета убираются, {l -- английский; не больше 60 уведомлений в час на всех; строка с типами каналов через запятую ('email,telegram'), пустая если слать некуда, 'capped' если уперлись в часовой лимит")
{
    static time_t windowStart = 0;
    static int sentInWindow = 0;

    DLString name = argnum2string(args, 1);
    DLString subject = messenger_text(argnum2string(args, 2));
    DLString text = messenger_text(argnum2string(args, 3));

    // Addresses and ids stay here: only channel types go back to Fenia.
    std::list<std::pair<DLString, DLString> > targets;
    DLString pcName = name;
    PCMemoryInterface *pci = PCharacterManager::find(pcName.capitalize());
    if (!pci)
        return Register(DLString::emptyString);

    DLString id = AccountManager::accountOf(pci->getName());
    if (!id.empty()) {
        Json::Value acc = AccountManager::get(id);
        const Json::Value &identities = acc["identities"];
        if (acc.isObject() && identities.isArray())
            for (Json::Value::const_iterator i = identities.begin(); i != identities.end(); ++i) {
                if (!(*i).isObject())
                    continue;
                const Json::Value &verified = (*i)["verified"];
                if (!verified.isBool() || !verified.asBool())
                    continue;
                DLString type = (*i)["type"].asString();
                DLString value = (*i)["value"].asString();
                if (!value.empty() && (type == "email" || type == "telegram" || type == "discord"))
                    targets.push_back(std::make_pair(type, value));
            }
    } else {
        Json::Value discord;
        if (get_json_attribute(pci, "discord", discord) && discord["id"].isString()) {
            DLString value = discord["id"].asString();
            if (!value.empty())
                targets.push_back(std::make_pair(DLString("discord"), value));
        }
    }

    if (targets.empty())
        return Register(DLString::emptyString);

    DLString logSubject = subject;
    logSubject.replaces("\r", " ");
    logSubject.replaces("\n", " ");

    time_t now = dreamland->getCurrentTime();
    if (now - windowStart >= 3600) {
        windowStart = now;
        sentInWindow = 0;
    }

    if (sentInWindow >= NOTIFY_ACCOUNT_PER_HOUR) {
        LogStream::sendWarning() << "notifyAccount: dropped (hourly cap) for " << pci->getName()
                                 << ": " << logSubject << endl;
        return Register(DLString("capped"));
    }

    sentInWindow++;

    // A messenger has no subject line: it heads the message.
    DLString dm = subject.empty() ? text : subject + "\n\n" + text;
    DLString types;

    for (auto &t: targets) {
        bool ok;
        if (t.first == "email")
            ok = send_email(t.second, "[DreamLand] " + subject, text);
        else if (t.first == "telegram")
            ok = send_telegram_dm(t.second, notifyKoi2utf(notify_cut(dm, NOTIFY_TELEGRAM_MAX)));
        else
            ok = send_discord_dm(t.second, notifyKoi2utf(notify_cut(dm, NOTIFY_DISCORD_MAX)));

        if (!ok)
            continue;

        csv_add_unique(types, t.first);
        LogStream::sendNotice() << "notifyAccount: " << t.first << " to " << pci->getName()
                                << ": " << logSubject << endl;
    }

    return Register(types);
}

NMI_INVOKE(Root, discord_wiznet, "(msg): послать сообщение в приватный Discord #дрім-скрім")
{
    DLString msg = args2string(args);
    send_discord_wiznet(msg);
    return Register( );
}

// The only Fenia output channel that needs no character and no Discord. Every
// other one -- act, ptc, echo, gecho, wiznet -- requires somebody online to
// print to, and the Discord pair leaves the machine entirely. So verifying a
// freshly hot-reloaded helper meant waiting for an immortal to log in, or
// borrowing a player's character to run `eval`, which is not ours to borrow.
// This writes straight to the runtime log, where a deploy script can read it
// back over ssh. Named for the level it uses so a logError can join it later.
NMI_INVOKE(Root, logNotice, "(msg): написать msg в лог сервера (проверка кода без игрока онлайн)")
{
    DLString msg = args2string(args);
    LogStream::sendNotice() << "Fenia: " << msg << endl;
    return Register( );
}

NMI_INVOKE(Root, auditLog, "(event, fields): append {ts, event, src: fenia, ...fields} to var/log/account.jsonl; event is a-z, 0-9 and _, fields a .Map() or NONE")
{
    DLString event = argnum2string( args, 1 );
    if (event.empty( ) || event.size( ) > 40)
        throw Scripting::Exception( "auditLog: event must be 1-40 chars" );
    for (DLString::size_type k = 0; k < event.size( ); k++) {
        char c = event[k];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
            throw Scripting::Exception( "auditLog: event takes a-z, 0-9 and _ only" );
    }

    Json::Value fields;
    if (args.size( ) > 1 && argnum( args, 2 ).type != Register::NONE) {
        fields = JsonUtils::fromRegister( argnum( args, 2 ) );
        if (!fields.isObject( ))
            throw Scripting::Exception( "auditLog: fields must be a .Map()" );
    }
    // Set after the map, so a script row can never pass for an engine one.
    fields["src"] = "fenia";
    AccountAudit::record( event, fields );
    return Register( );
}

// One side of a transfer: a player, a player's name, or NONE / "" for a side
// that is not a player (a clan treasury). The first side that stands in a room
// gives the row its room.
static DLString transfer_side( const Register &reg, int &room )
{
    if (reg.type == Register::NONE)
        return DLString::emptyString;
    if (reg.type == Register::STRING) {
        // A name must be a player's, as a wrapper side must be a player.
        DLString name = arg2string( reg );
        if (name.empty( ))
            return name;
        // Latin letters only: find() also matches the Russian declensions
        // of player names, which a mob keyword could hit.
        for (DLString::size_type k = 0; k < name.size( ); k++) {
            char c = name[k];
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')))
                throw Scripting::Exception( "transferLog: not a player name: " + name );
        }
        PCMemoryInterface *pcm = PCharacterManager::find( name.capitalize( ) );
        if (!pcm)
            throw Scripting::Exception( "transferLog: no player named " + name );
        return pcm->getName( );
    }

    PCharacter *pch = arg2player( reg );
    if (room == 0 && pch->in_room)
        room = pch->in_room->vnum;
    return pch->getName( );
}

NMI_INVOKE(Root, transferLog, "(kind, from, to, obj, fields): append a player-to-player transfer row to var/log/transfer.jsonl; kind is a-z and _, from/to a player, a name or NONE for a clan side, obj or NONE, fields a .Map() or NONE")
{
    if (args.size( ) < 3)
        throw Scripting::NotEnoughArgumentsException( );

    DLString kind = argnum2string( args, 1 );
    if (kind.empty( ) || kind.size( ) > 20)
        throw Scripting::Exception( "transferLog: kind must be 1-20 chars" );
    for (DLString::size_type k = 0; k < kind.size( ); k++) {
        char c = kind[k];
        if (!((c >= 'a' && c <= 'z') || c == '_'))
            throw Scripting::Exception( "transferLog: kind takes a-z and _ only" );
    }

    // The receiver's room first, as the C++ rows have it.
    int room = 0;
    DLString to = transfer_side( argnum( args, 3 ), room );
    DLString from = transfer_side( argnum( args, 2 ), room );
    if (from.empty( ) && to.empty( ))
        throw Scripting::Exception( "transferLog: from and to are both empty" );

    ::Object *obj = 0;
    if (args.size( ) > 3 && argnum( args, 4 ).type != Register::NONE)
        obj = argnum2item( args, 4 );

    Json::Value fields;
    if (args.size( ) > 4 && argnum( args, 5 ).type != Register::NONE) {
        fields = JsonUtils::fromRegister( argnum( args, 5 ) );
        if (!fields.isObject( ))
            throw Scripting::Exception( "transferLog: fields must be a .Map()" );
    }
    fields["src"] = "fenia";
    TransferLog::record( kind, from, to, room, obj, fields );
    return Register( );
}

NMI_INVOKE(Root, telegram, "(msg): послать сырое сообщение в Telegram")
{
    ostringstream buf;
    DLString msg = args2string(args);
    mudtags_convert(msg.c_str(), buf, 
        TAGS_CONVERT_VIS|TAGS_ENFORCE_RAW|
        TAGS_CONVERT_COLOR|TAGS_ENFORCE_NOCOLOR);
    send_telegram_no_escape(buf.str());
    return Register( );
}

// Game -> AI worker (scripts/ai-worker, docs/plans/AI_FEATURES.md 3.1): the
// spool writer lives in airequest.cpp, shared with the OLC editors.
NMI_INVOKE(Root, aiRequest, "(kind, payload): записать запрос ИИ-воркеру в спул var/misc/ai: kind -- латиница/цифры/_ до 32 символов, payload -- Map, Array, List или строка; true если файл записан, false при ошибке записи")
{
    DLString kind = argnum2string(args, 1);
    DLString error;

    switch (ai_request(kind, JsonUtils::fromRegister(argnum(args, 2)), error)) {
    case AI_REQUEST_OK:
        return Register(true);
    case AI_REQUEST_INVALID:
        throw Scripting::Exception(error);
    default:
        return Register(false);
    }
}

NMI_INVOKE(Root, infonet, "(msg, ch): выдать сообщение msg в новости мира (слышат все игроки) с участием ch" )
{
    if (args.size() != 2)
        throw Scripting::NotEnoughArgumentsException( );

    ::infonet( args.front( ).toString( ).c_str( ),
               wrapper_cast<CharacterWrapper>(args.back( ))->getTarget( ),
               0 );
    return Register( );
}

NMI_INVOKE(Root, infonetML, "(ch, fmt, args...): как infonet, но fmt (обычно ._(msg)) переводится в язык каждого получателя" )
{
    // Per-recipient info channel: same audience as ::infonet(const char*) above,
    // but the format is rendered per listener via regfmt (resolves a ._()
    // MultiMessage into the viewer's language + its %N$ codes), then oldact_p
    // resolves the $-codes. ch is the actor, excluded and gating the immortal
    // case, exactly like the const char* overload.
    if (args.size( ) < 2)
        throw Scripting::NotEnoughArgumentsException( );

    RegisterList myArgs(args);
    Character *ch = args2character( args );
    myArgs.pop_front( );

    for (Descriptor *d = descriptor_list; d != 0; d = d->next)
        if (::infonet_listener( d, ch, 0 ))
            oldact_p( regfmt( d->character, myArgs ).c_str( ), d->character, 0, ch, TO_CHAR, POS_DEAD );

    return Register( );
}

NMI_INVOKE(Root, wiznet, "(msg[, trust[, wiztype]]): выдать сообщение msg по wiznet" )
{
    DLString msg;
    int trust = 0, wiztype = WIZ_QUEST, wiznum;
    RegisterList::const_iterator i;
    
    if (args.empty())
        throw Scripting::NotEnoughArgumentsException( );
        
    i = args.begin( );
    msg = i->toString( );
    
    if (++i != args.end( )) {
        trust = i->toNumber( );
        
        if (++i != args.end( )) {
            if (( wiznum = wiznet_lookup( i->toString( ).c_str( ) ) ) == -1)
                throw Scripting::Exception( "Unknown wiznet type" );
            else
                wiztype = wiznet_table[wiznum].flag;
        }
    }
    
    ::wiznet( wiztype, 0, trust, args.front( ).toString( ).c_str( ) );
    return Register( );
}

NMI_INVOKE(Root, declineUa, "(word[, pos[, gender]]): украинский Flexer-pad через morphology sidecar")
{
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );

    RegisterList::const_iterator i = args.begin( );
    DLString word = i->toString( );
    DLString pos = "-", gender = "-";
    if (++i != args.end( )) {
        pos = i->toString( );
        if (++i != args.end( ))
            gender = i->toString( );
    }

    return Register( Morphology::declineUa( word, pos, gender ) );
}

NMI_INVOKE(Root, sync, "(): test for objects sync (системное)")
{
    while(!Scripting::Object::manager->sync(0))
        ;
    return Register( );
}


NMI_INVOKE(Root, object, "(id): поиск феневого объекта по феневому ID (системное)" )
{
    Scripting::Object::id_t id;

    if (args.empty( ))
       throw Scripting::NotEnoughArgumentsException( );

    id = args.front( ).toNumber( );
    Scripting::Object::Map::iterator i = Scripting::Object::manager->find( id );

    if (i == Scripting::Object::manager->end( ))
       return Register( );

    return Register(&*i);
}

NMI_INVOKE(Root, object2, "(id): поиск феневого объекта по СТРОКЕ с глобальным ID (системное)" )
{
    DLString idStr = args2string(args);
    long long id = idStr.toLongLong();
    WrapperManagerBase::WrapperMap::const_iterator i = WrapperManagerBase::map.find(id);

    if (i == WrapperManagerBase::map.end())
        return Register( );

    return i->second;
}

#if 0
NMI_INVOKE( Root, clearGuts, "(системное) удаление феневого объекта" )
{
    GutsContainer *gc;
    
    if (args.empty( ))
       throw Scripting::NotEnoughArgumentsException( );
    
    gc = wrapper_cast<GutsContainer>( args.front( ) );
    gc->extract( true );
    return Register( );
}
#endif

/*
 * FIELDS
 */
NMI_GET( Root, buildplot, "true для мира-стройплощадки")
{
    return dreamland->hasOption( DL_BUILDPLOT );
}

NMI_GET( Root, object_list , "список всех предметов, поле предмета next указывает на следующий") 
{
    return WrapperManager::getThis( )->getWrapper(object_list); 
}

NMI_GET( Root, obj_index_list, "список (List) всех прототипов предметов") 
{
    RegList::Pointer list(NEW);
    
    for (int iHash = 0; iHash < MAX_KEY_HASH; iHash++)
        for (OBJ_INDEX_DATA *pObj = obj_index_hash[iHash]; pObj; pObj = pObj->next)
            list->push_back(wrap(pObj)); 

    return wrap(list);
}

NMI_GET( Root, rooms, "список всех комнат") 
{
    RegList::Pointer list(NEW);

    for (auto &r: roomIndexMap) {
        list->push_back(wrap(r.second->room));
    }

    return wrap(list);
}

NMI_GET( Root, rooms_rain, "список всех комнат, где может идти дождь или снег") 
{
    RegList::Pointer list(NEW);

    for (auto &r: roomInstances) {
        if (!RoomUtils::isOutside(r))
            continue;

        if (RoomUtils::isWater(r))
            continue;

        if (r->getSectorType() == SECT_INSIDE ||
            r->getSectorType() == SECT_AIR ||
            r->getSectorType() == SECT_DESERT) 
            continue;

        list->push_back(wrap(r));
    }

    return wrap(list);
}

NMI_GET( Root, areaIndexes , "список всех прототипов зон") 
{
    RegList::Pointer list(NEW);

    for (auto &areaIndex: areaIndexes) {
        list->push_back(WrapperManager::getThis()->getWrapper(areaIndex));
    }

    return wrap(list);
}

NMI_GET( Root, char_list , "список всех чаров, поле чара next указывает на следующего") 
{
    return WrapperManager::getThis( )->getWrapper(char_list); 
}

NMI_GET( Root, mob_index_list, "список (List) всех прототипов мобов") 
{
    RegList::Pointer list(NEW);
    
    for (int iHash = 0; iHash < MAX_KEY_HASH; iHash++)
        for (MOB_INDEX_DATA *pMob = mob_index_hash[iHash]; pMob; pMob = pMob->next)
            list->push_back(wrap(pMob)); 

    return wrap(list);
}

NMI_SET( Root, hour , "текущий час суток, 0..23") 
{
    time_info.hour = check_range(arg, 0, 23);
}

NMI_SET( Root, day, "текущий день месяца, 0..34") 
{
    time_info.day = check_range(arg, 0, 34);
}

NMI_SET( Root, year, "текущий год") 
{
    time_info.year = check_range(arg, 0, 700);
}

NMI_SET( Root, month, "текущий месяц, 0..16" ) 
{
    time_info.month = check_range(arg, 0, 16);
}

NMI_GET( Root, hour , "текущий час суток, 0..23") 
{
    return Register( time_info.hour ); 
}

NMI_GET( Root, day, "текущий день месяца, 0..34") 
{
    return Register( time_info.day); 
}

NMI_GET( Root, year, "текущий год") 
{
    return Register( time_info.year); 
}

NMI_GET( Root, month, "текущий месяц, 0..16" ) 
{
    return Register( time_info.month ); 
}

NMI_GET( Root, day_of_epoch, "сколько дней прошло со дня сотворения мира" ) 
{
    return Register((int)day_of_epoch(time_info));
}

NMI_GET(Root, season, "время года (winter,autumn,summer,spring), зависит от текущего месяца")
{
    return Register(season());
}

NMI_SET( Root, sunlight , "время суток: 0=ночь, 1=рассвет, 2=день, 3=закат") 
{
    weather_info.sunlight = check_range(arg, 0, 3);
}

NMI_GET( Root, sunlight , "время суток: 0=ночь, 1=рассвет, 2=день, 3=закат") 
{
    return Register( weather_info.sunlight ); 
}

NMI_GET( Root, sky , "погода региона по умолчанию (запад, weather/regions.json): 0=безоблачно, 1=облачно, 2=дождь, 3=молнии; погода над комнатой: room.sky") 
{
    return Register( weather_info.sky ); 
}

NMI_SET( Root, sky , "погода региона по умолчанию (запад, weather/regions.json): 0=безоблачно, 1=облачно, 2=дождь, 3=молнии; погода над комнатой: room.sky") 
{
    weather_info.sky = check_range(arg, 0, 3);
}

NMI_GET( Root, mmhg , "атмосферное давление региона по умолчанию, мм рт. ст. (960..1040); гроза бывает только ниже 970; в комнате: room.mmhg") 
{
    return Register( weather_info.mmhg ); 
}

NMI_GET( Root, mmhgChange , "тенденция давления региона по умолчанию (-12..12): меньше нуля = падает, больше нуля = растет; в комнате: room.mmhgChange") 
{
    return Register( weather_info.change ); 
}

NMI_GET( Root, weatherRegions, "список (List) id всех климатических регионов (weather/regions.json)" )
{
    RegList::Pointer list(NEW);

    for (auto &r: weather_regions( ))
        list->push_back( Register( r.id ) );

    return wrap(list);
}

NMI_INVOKE( Root, weatherRegionInfo, "(id): Map климатического региона: id, nameEn/nameRu/nameUa, climate (none/cold/normal/hot), offset, sky, mmhg, mmhgChange, snowSeason, neighbours (List id), isDefault; null для неизвестного id" )
{
    const WeatherRegion *r = weather_region_find( arg2string( args ) );
    if (r == 0)
        return Register( );

    Register rc = Register::handler<IdContainer>( );
    IdContainer *map = rc.toHandler( ).getDynamicPointer<IdContainer>( );

    RegList::Pointer neighbours(NEW);
    for (auto &id: r->neighbours)
        neighbours->push_back( Register( id ) );

    map->setField( IdRef( "id" ), Register( r->id ) );
    map->setField( IdRef( "nameEn" ), Register( r->nameEn ) );
    map->setField( IdRef( "nameRu" ), Register( r->nameRu ) );
    map->setField( IdRef( "nameUa" ), Register( r->nameUa ) );
    map->setField( IdRef( "climate" ), Register( DLString( climate_name( r->climate ) ) ) );
    map->setField( IdRef( "offset" ), Register( r->offset ) );
    map->setField( IdRef( "sky" ), Register( r->state->sky ) );
    map->setField( IdRef( "mmhg" ), Register( r->state->mmhg ) );
    map->setField( IdRef( "mmhgChange" ), Register( r->state->change ) );
    map->setField( IdRef( "snowSeason" ), Register( weather_snows( r ) ) );
    map->setField( IdRef( "neighbours" ), wrap( neighbours ) );
    map->setField( IdRef( "isDefault" ), Register( r->isDefault ) );

    return rc;
}

NMI_SET( Root, tmp, "структура где можно хранить глобальные переменные") {
    this->tmp = arg;
    self->changed();
}
NMI_GET( Root, tmp, "структура где можно хранить глобальные переменные") {
    return tmp;
}
    
NMI_GET( Root, scheduler , "объект-планировщик")
{
    if(scheduler.type == Register::NONE) {
        scheduler = Register::handler<SchedulerWrapper>();
        self->changed();
    }

    return scheduler;
}

NMI_GET( Root, tables, "доступ ко всем таблицам" )
{
    if(tables.type == Register::NONE) {
        tables = Register::handler<TablesWrapper>();
        self->changed();
    }

    return tables;
}

NMI_GET( Root, nanny, "доступ к методам 'няни', для процесса создания персонажа" )
{
    if(nanny.type == Register::NONE) {
        nanny = Register::handler<NannyHandler>();
        self->changed();
    }

    return nanny;
}

NMI_GET( Root, hometowns, "список всех хометаунов") 
{
    RegList::Pointer list(NEW);
    Hometown *ht;
    
    for (int i = 0; i < hometownManager->size( ); i++) {
        ht = hometownManager->find( i );

        if (ht->isValid( )) 
            list->push_back( HometownWrapper::wrap( ht->getName( ) ) );
    }

    return wrap(list);
}

NMI_INVOKE( Root, Hometown, "(name): конструктор для хометауна по имени" )
{
    DLString name;

    if (args.empty( ))
        name = "none";
    else
        name = args.front( ).toString( );
        
    return HometownWrapper::wrap( name );
}

NMI_INVOKE(Root, Player, "(name): конструктор для игрока по имени" )
{
    DLString name = args2string(args);        
    return PlayerWrapper::wrap(name);
}

NMI_INVOKE( Root, Area, "(filename): конструктор для зоны по имени файла" )
{
    DLString name;

    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );

    name = args.front( ).toString( );
        
    return AreaWrapper::wrap( name );
}

NMI_INVOKE( Root, find_profession, "(name): нестрогий поиск класса по русскому или англ названию" )
{
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );

    DLString profName = args.front( ).toString( );
    Profession *prof = find_prof_unstrict( profName );
    if (!prof)
        throw Scripting::IllegalArgumentException( );

    return Register::handler<ProfessionWrapper>(prof->getName());
}

NMI_GET( Root, professions, "список всех классов, доступных игрокам") 
{
    RegList::Pointer list(NEW);
    Profession *prof;
    
    for (int i = 0; i < professionManager->size( ); i++) {
        prof = professionManager->find( i );

        if (prof->isValid( ) && prof->isPlayed( )) 
            list->push_back( Register::handler<ProfessionWrapper>(prof->getName()) );
    }

    return wrap(list);
}

NMI_INVOKE( Root, Profession, "(name): конструктор для класса по имени" )
{
    DLString name = args2string(args);
    Profession *prof = professionManager->findExisting(name);
    if (!prof)
        throw Scripting::Exception("Profession not found: " + arg2string(args));
    return Register::handler<ProfessionWrapper>(prof->getName());
}

NMI_INVOKE( Root, CraftProfession, "(name): конструктор для дополнительной профессии по имени" )
{
    DLString name = args2word(args);
    CraftProfession::Pointer prof = craftProfessionManager->get(name);
    if (!prof)
        throw Scripting::Exception("Craft profession not found: " + arg2string(args));
    return Register::handler<CraftProfessionWrapper>(prof->getName());
}

NMI_INVOKE( Root, Bonus, "(name): конструктор для бонусов по имени" )
{
    DLString name = args2word(args);
    Bonus *bonus = bonusManager->findExisting(name);
    if (!bonus)
        throw Scripting::Exception("Bonus not found: " + arg2string(args));
    return Register::handler<BonusWrapper>(bonus->getName());
}

NMI_INVOKE( Root, Religion, "(name): конструктор для религии по имени" )
{
    DLString name = args2word(args);
    Religion *religion = religionManager->findExisting(name);
    if (!religion)
        throw Scripting::Exception("Religion not found: " + arg2string(args));
    return Register::handler<ReligionWrapper>(religion->getName());
}

NMI_GET( Root, religions, "список всех религий") 
{
    RegList::Pointer list(NEW);
    Religion *religion;
    
    for (int i = 0; i < religionManager->size( ); i++) {
        religion = religionManager->find( i );

        if (religion->isValid( )) 
            list->push_back( 
                 Register::handler<ReligionWrapper>(religion->getName()));
    }
    
    return wrap(list);
}


NMI_INVOKE( Root, Language, "(name): конструктор для древнего языка по имени" )
{
    DLString name = args2string(args);
    Language::Pointer lang = languageManager->findLanguage(name);
    if (!lang)
        throw Scripting::Exception("Language not found: " + arg2string(args));
    return Register::handler<LanguageWrapper>(lang->getName());
}

NMI_INVOKE( Root, WordEffect, "(language, effect): конструктор для слова-эффекта древнего языка, напр. .WordEffect(\"arcadian\", \"water2wine\")" )
{
    DLString language = argnum2string(args, 1);
    DLString name = argnum2string(args, 2);
    return WordEffectWrapper::wrap(language, name);
}

NMI_GET( Root, races, "список всех рас") 
{
    RegList::Pointer list(NEW);
    Race *race;
    
    for (int i = 0; i < raceManager->size( ); i++) {
        race = raceManager->find( i );

        if (race->isValid( )) 
            list->push_back( RaceWrapper::wrap( race->getName( ) ) );
    }
    
    return wrap(list);
}

NMI_GET( Root, pcraces, "список рас, доступных игрокам") 
{
    RegList::Pointer list(NEW);
    Race *race;
    
    for (int i = 0; i < raceManager->size( ); i++) {
        race = raceManager->find( i );

        if (race->isValid( ) && race->isPC( )) 
            list->push_back( RaceWrapper::wrap( race->getName( ) ) );
    }
    
    return wrap(list);
}

NMI_INVOKE( Root, Race, "(name): конструктор для расы по имени" )
{
    DLString name;

    if (args.empty( ))
        name = "none";
    else
        name = args.front( ).toString( );
        
    return RaceWrapper::wrap( name );
}

NMI_INVOKE( Root, findPlayer, "(name): поиск игрока по точному имени" )
{
    DLString name;
    
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );

    name = args.front( ).toString( );

    return FeniaManager::wrapperManager->getWrapper( 
                PCharacterManager::findPlayer( name ) ); 
}

NMI_INVOKE( Root, Liquid, "(name): конструктор для жидкости по имени" )
{
    DLString name;

    if (!args.empty( )) {
        Register arg = args.front( );
        
        if (arg.type == Register::NUMBER)
            name = liquidManager->getName( arg.toNumber( ) );
        else 
            name = arg.toString( );
    }
    
    return LiquidWrapper::wrap( name.empty( ) ? "none" : name );
}

NMI_INVOKE( Root, randomLiquid, "(flags): случайная жидкость с указанными флагами (.tables.liquid_flags), напр. вино или пиво; null если нет такой" )
{
    bitstring_t flags = argnum2number( args, 1 );
    Liquid *liq = liquidManager->random( flags );
    if (!liq)
        return Register( );
    return LiquidWrapper::wrap( liq->getName( ) );
}

NMI_INVOKE( Root, Wearloc, "(name): конструктор для слота экипировки по имени" )
{
    DLString name = args2string(args);
    return WearlocWrapper::wrap(name);
}

NMI_GET( Root, materials, "список всех материалов") 
{
    RegList::Pointer list(NEW);
    
    for (auto &m: material_table) {
        list->push_back(MaterialWrapper::wrap(m.name));
    }

    return wrap(list);
}

NMI_INVOKE( Root, Material, "(names): конструктор для материалов по имени или именам через запятую" )
{
    DLString names = args2string(args);

    return MaterialWrapper::wrap(names);
}

NMI_INVOKE( Root, Spell , "(name): находит заклинание с заданным именем")
{
    Skill *skill = args2skill(args);
    if (!skill->getSpell())
        throw Scripting::Exception("Spell not found: " + arg2string(args));

    return WrapperManager::getThis( )->getWrapper(skill->getSpell().getPointer());
}


NMI_INVOKE( Root, AffectHandler , "(name): находит обработчик аффекта с заданным именем")
{
    Skill *skill = args2skill(args);
    if (!skill->getAffect())
        throw Scripting::Exception("AffectHandler not found: " + arg2string(args));

    return WrapperManager::getThis( )->getWrapper(skill->getAffect().getPointer());
}

NMI_INVOKE( Root, SkillCommand , "(name): находит команду для умения с заданным именем")
{
    Skill *skill = args2skill(args);
    // Skill::getCommand() return a dummy command so it's never empty.
    // Should avoid trying to create a wrapper for the dummy command though.
    Command *cmd = skill->getCommand().getDynamicPointer<Command>();
    if (!cmd)
        throw Scripting::Exception("SkillCommand not found: " + arg2string(args));

    return WrapperManager::getThis( )->getWrapper(skill->getCommand().getPointer());
}


NMI_INVOKE( Root, Skill, "(name|gsn): конструктор для умения по имени или числу" )
{
    Skill *skill = argnum2skill(args, 1);
    return Register::handler<SkillWrapper>(skill->getName());
}

NMI_INVOKE( Root, SkillGroup, "(name): конструктор для группы умений по имени" )
{
    DLString name = args2string(args);
    return SkillGroupWrapper::wrap(name);
}

NMI_INVOKE( Root, Clan, "(name): конструктор для клана по имени" )
{
    DLString name;

    if (args.empty( ))
        name = "none";
    else
        name = args.front( ).toString( );
        
    return ClanWrapper::wrap( name );
}

NMI_INVOKE( Root, FeniaCommand, "(name): конструктор для команды по заданному имени" )
{
    WrappedCommand *cmd = argnum2command(args, 1);
    return WrapperManager::getThis( )->getWrapper(cmd);
}

NMI_INVOKE( Root, AreaQuest, "(vnum): конструктор для арийного квеста по его внуму" )
{
    int vnum = argnum2number(args, 1);
    auto q = areaQuests.find(vnum);

    if (q == areaQuests.end())
        throw Scripting::Exception("Unknown area quest vnum");

    return WrapperManager::getThis()->getWrapper(q->second);
}

NMI_INVOKE( Root, AutoQuest, "(name): конструктор для типа автоквеста по имени, например KillQuest" )
{
    DLString name = argnum2string(args, 1);
    QuestRegistratorBase::Pointer reg = QuestManager::getThis()->findQuestRegistrator(name);

    if (!reg)
        throw Scripting::Exception("Unknown autoquest type: " + name);

    return WrapperManager::getThis()->getWrapper(reg.getPointer());
}

NMI_GET( Root, autoQuests, "список (List) всех типов автоквестов")
{
    RegList::Pointer list(NEW);

    for (auto &reg: QuestManager::getThis()->all())
        list->push_back(WrapperManager::getThis()->getWrapper(reg.getPointer()));

    return ::wrap(list);
}

NMI_GET( Root, areaQuests, "список (List) всех арийных квестов") 
{
    RegList::Pointer list(NEW);

    for (auto &q: areaQuests)
        list->push_back(WrapperManager::getThis()->getWrapper(q.second));

    return ::wrap(list);
}

NMI_GET( Root, behaviors, "список (List) всех поведений") 
{
    RegList::Pointer list(NEW);

    for (int i = 0; i < behaviorManager->size(); i++) {
        const DLString &name = behaviorManager->find(i)->getName();
        list->push_back(BehaviorWrapper::wrap(name));
    }

    return ::wrap(list);
}

NMI_INVOKE( Root, Behavior, "(name): конструктор для поведения по имени" )
{
    DLString name = args2string(args);
    return BehaviorWrapper::wrap(name);
}

NMI_GET( Root, players, "список (List) всех игроков онлайн") 
{
    Descriptor *d;
    RegList::Pointer list(NEW);

    for (d = descriptor_list; d != 0; d = d->next)
        if (d->connected == CON_PLAYING && d->character)
            list->push_back( wrap( d->character->getPC( ) ) );

    return wrap(list);
}

NMI_GET( Root, playerNames, "список (List) имен всех игроков") 
{
    RegList::Pointer list(NEW);
    const PCharacterMemoryList &players = PCharacterManager::getPCM( );    

    for (auto &player : players) {
        list->push_back(Register(player.first));
    }

    return wrap(list);
}

NMI_INVOKE( Root, accountChars, "(id): список (List) имен персонажей аккаунта id, пустой если такого нет")
{
    RegList::Pointer list(NEW);
    DLString id = args2string(args);

    if (!id.empty( ) && AccountManager::exists( id ))
        for (const DLString &name : AccountManager::charsOf( id ))
            list->push_back(Register(name));

    return wrap(list);
}

NMI_INVOKE( Root, supporterUntil, "(name): до какого времени (секунды) аккаунт персонажа name поддерживает игру на Ko-fi, 0 если нет аккаунта или поддержки")
{
    DLString id = AccountManager::accountOf(args2string(args));

    if (id.empty( ))
        return Register(0);

    return Register((int)AccountManager::supporterUntil(id));
}

NMI_INVOKE( Root, supporterPaid, "(name): true если аккаунт персонажа name хоть раз оплатил поддержку на Ko-fi настоящими деньгами (не реферальные месяцы)")
{
    DLString id = AccountManager::accountOf(args2string(args));

    if (id.empty( ))
        return Register(false);

    return Register(AccountManager::supporterPaid(id));
}

NMI_INVOKE( Root, extendSupporter, "(id, days): продлить поддержку аккаунта id на days дней (отрицательное -- забрать, не раньше текущего момента). Не ставит отметку оплаты. true при успехе")
{
    DLString id = argnum2string(args, 1);
    int days = argnum2number(args, 2);

    if (id.empty( ) || !AccountManager::exists( id ))
        return Register(false);

    return Register(AccountManager::extendSupporter(id, (long long)days * 86400LL));
}

NMI_INVOKE( Root, setSupporterPaid, "(id): отметить, что аккаунт id оплатил поддержку настоящими деньгами (платеж мимо Ko-fi, например monobank). Срок не меняет. true при успехе")
{
    DLString id = argnum2string(args, 1);

    if (id.empty( ) || !AccountManager::exists( id ))
        return Register(false);

    return Register(AccountManager::setSupporterPaid(id));
}

NMI_INVOKE( Root, accountId, "(name): id аккаунта персонажа name, пустая строка если не привязан")
{
    return Register(AccountManager::accountOf(args2string(args)));
}

// The char id the command log keys on: the live one, else <ID> in the pfile.
static long long pfile_char_id(const DLString &name)
{
    PCharacter *pch = PCharacterManager::findPlayer(name);
    if (pch)
        return pch->getID( );

    DLFile xml(DLFile(dreamland->getDbDir( ), "player"), name.toLower( ), ".xml");
    std::ifstream in(xml.getAbsolutePath( ).c_str( ));
    std::string line;
    while (std::getline(in, line)) {
        std::string::size_type p = line.find("<ID>");
        if (p != std::string::npos)
            return strtoll(line.c_str( ) + p + 4, 0, 10);
    }
    return 0;
}

NMI_INVOKE( Root, cmdOverlap, "(name1, name2): command-log overlap of two chars over the last 30 days: Map a, b (commands each), both (minutes where both typed), fast (char switches within 2 s), first, last (unix); null if a char or the log is missing")
{
    DLString n1 = argnum2string(args, 1);
    DLString n2 = argnum2string(args, 2);
    long long id1 = pfile_char_id(n1);
    long long id2 = pfile_char_id(n2);
    if (id1 == 0 || id2 == 0 || id1 == id2)
        return Register();

    DLFile logFile(dreamland->getBasePath( ), dreamland->getImmLogFile( ));
    FILE *fp = fopen(logFile.getAbsolutePath( ).c_str( ), "r");
    if (!fp)
        return Register();

    // About 15 MB a day: 1 GB covers the 30-day window with room to spare.
    static const long MAX_SCAN = 1024L * 1024L * 1024L;
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    if (size > MAX_SCAN) {
        fseek(fp, size - MAX_SCAN, SEEK_SET);
        int c;
        while ((c = fgetc(fp)) != EOF && c != '\n')
            ;
    } else
        fseek(fp, 0, SEEK_SET);

    char needle1[64], needle2[64];
    snprintf(needle1, sizeof(needle1), "\"id\":%lld,", id1);
    snprintf(needle2, sizeof(needle2), "\"id\":%lld,", id2);

    time_t since = dreamland->getCurrentTime( ) - 30 * 86400;
    std::set<long> mins1, mins2;
    int count1 = 0, count2 = 0, fast = 0, lastWho = 0;
    time_t lastAt = 0, first = 0, last = 0;
    char *buf = 0;
    size_t cap = 0;

    while (getline(&buf, &cap, fp) != -1) {
        int who;
        if (strstr(buf, needle1))
            who = 1;
        else if (strstr(buf, needle2))
            who = 2;
        else
            continue;

        const char *t = strstr(buf, "\"time\":\"");
        if (!t)
            continue;
        struct tm tm;
        memset(&tm, 0, sizeof(tm));
        if (!strptime(t + 8, "%a %b %d %H:%M:%S %Y", &tm))
            continue;
        tm.tm_isdst = -1;
        time_t at = mktime(&tm);
        if (at < since)
            continue;

        if (who == 1) {
            count1++;
            mins1.insert(at / 60);
        } else {
            count2++;
            mins2.insert(at / 60);
        }
        if (lastWho != 0 && lastWho != who && at - lastAt <= 2)
            fast++;
        lastWho = who;
        lastAt = at;
        if (first == 0)
            first = at;
        last = at;
    }
    free(buf);
    fclose(fp);

    int both = 0;
    for (long m: mins1)
        if (mins2.count(m))
            both++;

    Register mapReg = Register::handler<IdContainer>();
    IdContainer *map = mapReg.toHandler().getDynamicPointer<IdContainer>();
    map->setField(IdRef("a"), count1);
    map->setField(IdRef("b"), count2);
    map->setField(IdRef("both"), both);
    map->setField(IdRef("fast"), fast);
    map->setField(IdRef("first"), (int)first);
    map->setField(IdRef("last"), (int)last);
    return mapReg;
}

// Discord snowflakes carry their creation time: milliseconds since the Discord
// epoch (2015-01-01) in the bits above 22.
static long long discord_created(const DLString &snowflake)
{
    if (snowflake.empty( ) || snowflake.find_first_not_of("0123456789") != DLString::npos)
        return 0;
    unsigned long long id = strtoull(snowflake.c_str( ), 0, 10);
    return (long long)(((id >> 22) + 1420070400000ULL) / 1000ULL);
}

NMI_INVOKE( Root, accountInfo, "(id): структура (Map) аккаунта id: created (unix), title, identities (типы через запятую, например 'discord,email'), discordCreated (unix, 0 без дискорда), paid, until; null если аккаунта нет")
{
    DLString id = args2string(args);
    Json::Value acc = AccountManager::get(id);

    if (!acc.isObject( ))
        return Register();

    Json::Value created = acc.get("created", Json::Value());
    DLString types;
    long long discord = 0;
    const Json::Value &identities = acc["identities"];
    if (identities.isArray( ))
        for (Json::Value::const_iterator i = identities.begin( ); i != identities.end( ); ++i) {
            DLString type = (*i)["type"].asString( );
            if (type == "discord" && discord == 0)
                discord = discord_created((*i)["value"].asString( ));
            if (!type.empty( ))
                csv_add_unique(types, type);
        }

    Register mapReg = Register::handler<IdContainer>();
    IdContainer *map = mapReg.toHandler().getDynamicPointer<IdContainer>();
    map->setField(IdRef("created"), created.isIntegral( ) ? (int)created.asInt64( ) : 0);
    map->setField(IdRef("title"), AccountManager::titleOf(id));
    map->setField(IdRef("identities"), types);
    map->setField(IdRef("discordCreated"), (int)discord);
    map->setField(IdRef("paid"), AccountManager::supporterPaid(id));
    map->setField(IdRef("until"), (int)AccountManager::supporterUntil(id));
    return mapReg;
}

NMI_INVOKE( Root, accountIdentities, "(id): список (List) личностей аккаунта id, каждая -- Map с полями type, value, display, verified (сырой текст игрока: перед выводом проверять); пустой если аккаунта нет")
{
    RegList::Pointer list(NEW);
    Json::Value acc = AccountManager::get(args2string(args));
    const Json::Value &identities = acc["identities"];

    if (acc.isObject( ) && identities.isArray( ))
        for (Json::Value::const_iterator i = identities.begin( ); i != identities.end( ); ++i) {
            if (!(*i).isObject( ))
                continue;
            Register mapReg = Register::handler<IdContainer>();
            IdContainer *map = mapReg.toHandler().getDynamicPointer<IdContainer>();
            // Only type and value are scrubbed at load: read the rest by kind,
            // a Json::LogicError would get past every Fenia catch.
            const Json::Value &display = (*i)["display"];
            const Json::Value &verified = (*i)["verified"];
            map->setField(IdRef("type"), (*i)["type"].asString( ));
            map->setField(IdRef("value"), (*i)["value"].asString( ));
            map->setField(IdRef("display"), display.isString( ) ? DLString(display.asString( )) : DLString::emptyString);
            map->setField(IdRef("verified"), verified.isBool( ) && verified.asBool( ));
            list->push_back(mapReg);
        }

    return wrap(list);
}

NMI_INVOKE( Root, accountFind, "(text): список (List) id аккаунтов, у которых id, название, адрес или имя личности содержит text без учета регистра; не больше 50")
{
    RegList::Pointer list(NEW);

    for (auto &id: AccountManager::findByText(args2string(args), 50))
        list->push_back(Register(id));

    return wrap(list);
}

NMI_INVOKE( Root, accountAttach, "(name, id, actor): привязать персонажа name к аккаунту id от имени actor, как whois NAME account attach (строка в account.jsonl); пустая строка при успехе, иначе причина")
{
    return Register(AccountManager::adminAttach(argnum2string(args, 1), argnum2string(args, 2), argnum2string(args, 3)));
}

NMI_INVOKE( Root, accountDetach, "(name, actor): отвязать персонажа name от его аккаунта от имени actor, как whois NAME account detach (строка в account.jsonl, триггер onAccountDetach); пустая строка при успехе, иначе причина")
{
    return Register(AccountManager::adminDetach(argnum2string(args, 1), argnum2string(args, 2)));
}

NMI_INVOKE( Root, accountMerge, "(from, into, actor): слить аккаунт from в into от имени actor, как whois A merge B (персонажи, личности, банк, хранилище, поддержка; строка в account.jsonl, триггер onAccountMerge); пустая строка при успехе, иначе причина (персонажи могли уже переехать, если from оставлен)")
{
    return Register(AccountManager::merge(argnum2string(args, 1).toUpper(), argnum2string(args, 2).toUpper(), argnum2string(args, 3)));
}

NMI_INVOKE( Root, hostsOf, "(name): список (List) IP адресов, с которых заходил персонаж name; пустой если нет")
{
    RegList::Pointer list(NEW);
    PCMemoryInterface *pci = PCharacterManager::find(args2string(args));

    if (pci) {
        XMLAttributeLastHost::Pointer attr = pci->getAttributes().findAttr<XMLAttributeLastHost>("lasthost");
        if (attr)
            for (auto &h: attr->getHosts( ))
                list->push_back(Register(h.first));
    }

    return wrap(list);
}

NMI_INVOKE( Root, devicesOf, "(name): список (List) id устройств веб-клиента, с которых заходил персонаж name; пустой если нет")
{
    RegList::Pointer list(NEW);
    PCMemoryInterface *pci = PCharacterManager::find(args2string(args));

    if (pci) {
        XMLAttributeDevices::Pointer attr = pci->getAttributes().findAttr<XMLAttributeDevices>("devices");
        if (attr)
            for (auto &d: attr->getDevices( ))
                list->push_back(Register(d.first));
    }

    return wrap(list);
}

NMI_INVOKE( Root, deviceOwners, "(id): List of the names of every char that logged in from this web client device id; empty if none")
{
    RegList::Pointer list(NEW);

    for (auto &name: HostIndex::deviceOwners(args2string(args)))
        list->push_back(Register(name));

    return wrap(list);
}

NMI_INVOKE( Root, netTag, "(ip): 'tor', 'vpn', 'dc' (датацентр) или пустая строка -- по локальным спискам сетей")
{
    return Register(NetLists::tag(args2string(args)));
}

NMI_INVOKE( Root, netOrg, "(ip): провайдер адреса ip в виде 'AS<номер> <описание>' или пустая строка")
{
    return Register(NetLists::org(args2string(args)));
}

NMI_INVOKE( Root, netCountry, "(ip): двухбуквенный код страны адреса ip (для цепочки 'a, b' -- разные коды через ' / ') или пустая строка")
{
    return Register(NetLists::country(args2string(args)));
}

NMI_INVOKE( Root, banList, "([host]): список (List) банов, каждый -- Map с полями pattern, responsible, comment, flags (имена через пробел), expire (unix, 0 -- навсегда); с host только баны, под которые он попадает")
{
    RegList::Pointer list(NEW);
    DLString host;
    if (!args.empty( ))
        host = args2string(args);

    BanManager *bm = BanManager::getThis( );
    if (bm)
        for (BanManager::const_iterator b = bm->begin( ); b != bm->end( ); ++b) {
            if (!host.empty( ) && !b->match(host))
                continue;
            Register mapReg = Register::handler<IdContainer>();
            IdContainer *map = mapReg.toHandler().getDynamicPointer<IdContainer>();
            map->setField(IdRef("pattern"), b->pattern.getValue( ));
            map->setField(IdRef("responsible"), b->responsible.getValue( ));
            map->setField(IdRef("comment"), b->comment.getValue( ));
            map->setField(IdRef("flags"), ban_flags.names(b->flags.getValue( )));
            map->setField(IdRef("expire"), (int)b->expire.getTime( ));
            list->push_back(mapReg);
        }

    return wrap(list);
}

// Same reading as account_profile_enabled (comm/profileservlet.cpp): no
// "profile" key in the account config, or anything but false, is on.
NMI_INVOKE( Root, accountProfileOn, "(name): true если публичная страница аккаунта персонажа name не выключена (account profile off); false без аккаунта")
{
    DLString id = AccountManager::accountOf(args2string(args));

    if (id.empty( ) || !AccountManager::exists( id ))
        return Register(false);

    Json::Value cfg = AccountManager::getConfig(id);
    if (!cfg.isObject( ) || !cfg.isMember("profile"))
        return Register(true);

    const Json::Value &v = cfg["profile"];
    return Register(!v.isBool( ) || v.asBool( ));
}

NMI_GET( Root, clanNames, "список (List) имен всех кланов, в порядке реестра")
{
    RegList::Pointer list(NEW);

    for (int i = 0; i < clanManager->size( ); i++) {
        Clan *clan = clanManager->find( i );
        if (clan && clan->isValid( ))
            list->push_back(Register(clan->getName( )));
    }

    return wrap(list);
}

NMI_GET( Root, feniadbStats, "статистика базы данных скриптовых объектов")
{
    return Register(Scripting::Object::manager->stats());
}

NMI_INVOKE( Root, repr, "(obj): попытка привести феневый объект obj к строке" )
{
    return Register(args.front().repr());
}

NMI_INVOKE( Root, obj_by_id, "(id): найти феневый объект по уникальному идентификатору" )
{
    return Register(&Scripting::Object::manager->at(args.front().toNumber()));
}

NMI_INVOKE(Root, codesource, "(func): номер сценария, в котором объявлена данная функция")
{
    Register reg = argnum2function(args, 1);

    // Reachable from any script, so a function that outlived its code source has to
    // come back as an exception rather than as a segfault.
    if (reg.toFunction()->isBroken())
        throw Scripting::FunctionNotDefinedException();

    Scripting::CodeSourceRef csRef = reg.toFunction()->getFunction()->source;
    return Register((int)csRef.source->getId());
}

NMI_INVOKE(Root, apply, "(func, this, args): вызвать func с указанным this и списком аргументов args")
{    
    Register func = argnum2function(args, 1);

    Register thiz;
    if (args.size() > 1)
        thiz = argnum(args, 2);

    RegisterList registerList;

    if (args.size() > 2) {
        // A non-List third argument throws instead of dereferencing a null cast.
        RegList *regList = arg2reglist(argnum(args, 3));

        for (RegList::const_iterator r = regList->begin(); r != regList->end(); r++)
            registerList.push_back(*r);
    }

    return func.toFunction()->invoke(thiz, registerList);
}

NMI_INVOKE(Root, webcmd, "(ch,cmd,label): создать линку для веб-клиента, выглядящую как label и выполняющую по клику команду cmd")
{
    Character *ch = argnum2character(args, 1);
    DLString cmd = argnum2string(args, 2);
    DLString seeFmt = argnum2string(args, 3);

    return Register(web_cmd(ch, cmd, seeFmt));
}

NMI_INVOKE(Root, spells, "(targets): вернуть названия всех заклинаний, действующих на цели (.tables.target_table)")
{
    int targets = argnum2flag(args, 1, target_table);
    RegList::Pointer spells(NEW);

    for (int sn = 0; sn < skillManager->size( ); sn++) {
        Skill *skill = skillManager->find(sn);
        Spell::Pointer spell = skill->getSpell();

        if (!spell || !spell->isCasted())
            continue;

        if (targets > 0 && !IS_SET(spell->getTarget(), targets))
            continue;

        spells->push_back(Register(skill->getName()));
    }

    return wrap(spells);
}

NMI_INVOKE(Root, skills, "(group): вернуть названия всех умений, принадлежащих этой группе (olchelp prac)")
{
    SkillGroup *group = skillGroupManager->findExisting(args2string(args));
    if (!group)
        throw Scripting::Exception("Skill group not found: " + arg2string(args));

    RegList::Pointer skills(NEW);

    for (int sn = 0; sn < skillManager->size(); sn++) {
        Skill *skill = skillManager->find(sn);
        if (skill->hasGroup(group->getIndex()))
            skills->push_back(Register(skill->getName()));
    }

    return wrap(skills);
}

NMI_INVOKE(Root, randomWeaponTier, "(bestTier[, legendaryPerMille]): случайный tier по таблице шансов из weapon_tiers.json, не лучше чем bestTier; легендарный tier выдается только явно, с заданным шансом в промилле")
{
    int bestTier = argnum2number(args, 1);
    int legendaryPerMille = args.size() > 1 ? argnum2number(args, 2) : 0;

    if (bestTier < BEST_TIER || bestTier > WORST_TIER)
        throw Scripting::Exception("Invalid weapon tier.");

    if (legendaryPerMille < 0 || legendaryPerMille > 1000)
        throw Scripting::Exception("Legendary chance must be between 0 and 1000 per mille.");

    return Register(random_weapon_tier(bestTier, legendaryPerMille));
}

NMI_INVOKE(Root, randomizeArmor, "(obj, ch, tier, slot[, profile, damtype, spells, boss, top]): случайная броня на базовом прототипе (armor, jewelry, clothing или treasure; AC только у armor): slot head|body|arms|hands|legs|feet|shield или neck|finger|wrist|ears|float|hold|about|waist (любой ключ fight/armor_names.json), profile caster берет цены аффиксов для кастера; damtype и spells (через запятую) убитого босса дают легендарке его signature-аффикс, boss -- сам босс или религия (бог клада из сна), по нему названа легендарка с сигнатурой (null -- без имени); top true -- бюджет по верху окна (награда); true если удалось")
{
    ::Object *obj = argnum2item(args, 1);
    Character *ch = argnum2character(args, 2);
    int tier = argnum2number(args, 3);
    DLString slot = argnum2string(args, 4);
    DLString profile = args.size() > 4 ? argnum2string(args, 5) : DLString::emptyString;
    DLString sigDamtype = args.size() > 5 ? argnum2string(args, 6) : DLString::emptyString;
    std::vector<DLString> sigSpells;
    if (args.size() > 6) {
        for (auto &n: argnum2string(args, 7).split(",")) {
            n.stripWhiteSpace();
            if (!n.empty())
                sigSpells.push_back(n);
        }
    }

    // The signature's name: the dead boss, or the god who sent a dream treasure.
    Character *sigBoss = 0;
    Religion *sigGod = 0;
    if (args.size() > 7) {
        const Register &r = argnum(args, 8);
        ReligionWrapper *rw = 0;
        if (r.type == Register::OBJECT)
            rw = r.toHandler().getDynamicPointer<ReligionWrapper>();
        if (rw) {
            sigGod = religionManager->findExisting(rw->name);
            if (!sigGod)
                throw Scripting::Exception("Unknown religion for the signature.");
        }
        else if (r.type != Register::NONE)
            sigBoss = argnum2character(args, 8);
    }
    bool top = args.size() > 8 && argnum2boolean(args, 9);

    if (!armor_item_type_ok(obj->item_type))
        throw Scripting::Exception("Item is not armor, jewelry, clothing or treasure for randomize.");
    if (tier < BEST_TIER || tier > WORST_TIER)
        throw Scripting::Exception("Invalid armor tier.");
    if (!armor_slot_exists(slot))
        throw Scripting::Exception("Unknown armor slot.");

    bool ok = ArmorGenerator(obj, ch->getPC(), tier, slot)
                .caster(profile == "caster")
                .alignment(ch->alignment)
                .signature(sigDamtype, sigSpells)
                .signatureBoss(sigBoss)
                .signatureGod(sigGod)
                .topRoll(top)
                .run();

    return Register(ok);
}

NMI_INVOKE(Root, randomizeMagic, "(obj, ch, tier, kind[, level]): случайный волшебный предмет на базовом прототипе: kind pill|potion|scroll_buff|scroll_combat|wand_off|wand_def или семейство scroll|wand, level -- уровень предмета (иначе уже выставленный); ch может быть null; true если удалось")
{
    ::Object *obj = argnum2item(args, 1);
    Character *ch = argnum(args, 2).type == Register::NONE ? 0 : argnum2character(args, 2);
    int tier = argnum2number(args, 3);
    DLString kind = argnum2string(args, 4);

    if (tier < BEST_TIER || tier > WORST_TIER)
        throw Scripting::Exception("Invalid magic item tier.");
    if (!magic_item_kind_exists(kind))
        throw Scripting::Exception("Unknown magic item kind.");

    MagicItemGenerator gen(obj, ch, tier, kind);
    if (args.size() > 4)
        gen.level(argnum2number(args, 5));
    if (ch)
        gen.alignment(ch->alignment);

    return Register(gen.run());
}

NMI_INVOKE(Root, imbueMagic, "(obj, spell, tier, kind, level[, align[, dry]]): зачаровать предмет зарядами одного заклинания по правилам аффикса charged; kind armor (носимое и в руку, работает отовсюду) или weapon (посох, работает когда им вооружен), level -- уровень каста до поправки тира; dry true только считает заряды, ничего не записывая; вернет число зарядов, -1 если заклинания нет в пуле предмета, -2 если оно не влезает в тир")
{
    ::Object *obj = argnum2item(args, 1);
    DLString spell = argnum2string(args, 2);
    int tier = argnum2number(args, 3);
    DLString kind = argnum2string(args, 4);
    int level = argnum2number(args, 5);
    int align = args.size() > 5 ? argnum2number(args, 6) : 0;
    bool dry = args.size() > 6 && argnum2boolean(args, 7);

    if (tier < BEST_TIER || tier > WORST_TIER)
        throw Scripting::Exception("Invalid magic item tier.");
    if (kind != "armor" && kind != "weapon")
        throw Scripting::Exception("Imbue kind is armor or weapon.");

    return Register(magic_item_imbue(obj, spell, tier, kind, level, align, !dry));
}

NMI_INVOKE(Root, randomizeNamedArmor, "(obj, ch, tier, slot[, profile]): статы случайной брони для именного предмета, имена, описания и материал остаются свои; slot любой слот носки (shield, about, waist...), profile caster берет цены аффиксов для кастера; true если удалось")
{
    ::Object *obj = argnum2item(args, 1);
    Character *ch = argnum2character(args, 2);
    int tier = argnum2number(args, 3);
    DLString slot = argnum2string(args, 4);
    DLString profile = args.size() > 4 ? argnum2string(args, 5) : DLString::emptyString;

    if (obj->item_type != ITEM_ARMOR)
        throw Scripting::Exception("Item is not armor for randomize.");
    if (tier < BEST_TIER || tier > WORST_TIER)
        throw Scripting::Exception("Invalid armor tier.");
    if (slot.empty())
        throw Scripting::Exception("Armor slot is required.");
    // The generator's affect_to_obj applies each affect to the wearer of a worn
    // item, and an equip in progress applies them again.
    if (obj->wear_loc != wear_none)
        throw Scripting::Exception("Item is worn: randomize it off the body.");

    bool ok = ArmorGenerator(obj, ch->getPC(), tier, slot)
                .keepIdentity(true)
                .caster(profile == "caster")
                .alignment(ch->alignment)
                .run();

    return Register(ok);
}

NMI_INVOKE(Root, craftRollArmor, "(obj, ch, tier, slot, minCm, maxCm[, force, profile, rolls, noMagic]): случайные аффиксы на скрафченную броню в окне minCm..maxCm (centi-M, без кривой уровня); имена, AC и цвет остаются свои; force -- 'секция:значение[:стаки[:цель]]' через пробел (пробел в значении и цели -- '~'; цель -- умение или группа, на которую аффикс лег раньше, остается, пока владелец ей владеет), берутся первыми и проходят мимо всех фильтров кроме тира; rolls -- свое число measure rolls (0 = по уровню и слоту); noMagic true -- без аффиксов с пометкой magic в item_affixes.json (крафт члена Клана Ярости), force их сохраняет; выбор пишется в property craft_picks; возвращает centi-M выпавшего или -1")
{
    ::Object *obj = argnum2item(args, 1);
    Character *ch = argnum2character(args, 2);
    int tier = argnum2number(args, 3);
    DLString slot = argnum2string(args, 4);
    int minCm = argnum2number(args, 5);
    int maxCm = argnum2number(args, 6);
    DLString force = args.size() > 6 ? argnum2string(args, 7) : DLString::emptyString;
    DLString profile = args.size() > 7 ? argnum2string(args, 8) : DLString::emptyString;
    int rolls = args.size() > 8 ? argnum2number(args, 9) : 0;
    bool noMagic = args.size() > 9 && argnum2boolean(args, 10);

    // A crafted lantern or ring rolls like armor: its slot is priced by the same
    // model, and a crafted piece keeps its own values (no AC is written).
    if (obj->item_type != ITEM_ARMOR && obj->item_type != ITEM_LIGHT && obj->item_type != ITEM_JEWELRY)
        throw Scripting::Exception("Item is not armor for a craft roll.");
    if (tier < BEST_TIER || tier > WORST_TIER)
        throw Scripting::Exception("Invalid armor tier.");
    if (slot.empty())
        throw Scripting::Exception("Armor slot is required.");
    if (minCm < 0 || maxCm < minCm)
        throw Scripting::Exception("Bad craft window.");
    // affect_to_obj applies each affect to the wearer of a worn item.
    if (obj->wear_loc != wear_none)
        throw Scripting::Exception("Item is worn: roll it off the body.");

    ArmorGenerator gen(obj, ch->getPC(), tier, slot);
    bool ok = gen.craft(minCm, maxCm, force)
                .measureRolls(rolls)
                .withoutMagic(noMagic)
                .caster(profile == "caster")
                .alignment(ch->alignment)
                .run();

    return Register(ok ? gen.total() : -1);
}

NMI_INVOKE(Root, itemWindowCurve, "(level, kind[, profile]): множитель окна аффиксов лута в тысячных: кривая уровня, для kind \"armor\" еще armor_budget_mult по профилю (\"caster\" или melee, agile здесь считается melee)")
{
    int level = argnum2number(args, 1);
    DLString kind = argnum2string(args, 2);
    DLString profile = args.size() > 2 ? argnum2string(args, 3) : DLString::emptyString;
    return Register((int)(affix_window_curve(level, kind, profile == "caster") * 1000 + 0.5));
}

NMI_INVOKE(Root, craftRollWeapon, "(obj, ch, tier, minCm, maxCm[, force, profile, noMagic]): rand_stat для скрафченного оружия с окном аффиксов minCm..maxCm (centi-M, без кривой уровня, двуручное x two_hand_k, у кастера ниже large x two_hand_k_caster); руки берутся у прототипа; флаги, которые не дал прошлый бросок (закалка), остаются; force -- имена аффиксов через пробел, берутся первыми; noMagic true -- без аффиксов с пометкой magic в item_affixes.json (крафт члена Клана Ярости); возвращает measure_m")
{
    ::Object *obj = argnum2item(args, 1);
    Character *ch = argnum2character(args, 2);
    int tier = argnum2number(args, 3);
    int minCm = argnum2number(args, 4);
    int maxCm = argnum2number(args, 5);
    DLString force = args.size() > 5 ? argnum2string(args, 6) : DLString::emptyString;
    DLString profile = args.size() > 6 ? argnum2string(args, 7) : DLString::emptyString;
    bool noMagic = args.size() > 7 && argnum2boolean(args, 8);

    if (obj->item_type != ITEM_WEAPON)
        throw Scripting::Exception("Item is not a weapon for a craft roll.");
    if (tier < BEST_TIER || tier > WORST_TIER)
        throw Scripting::Exception("Invalid weapon tier.");
    if (minCm < 0 || maxCm < minCm)
        throw Scripting::Exception("Bad craft window.");
    if (obj->wear_loc != wear_none)
        throw Scripting::Exception("Item is worn: roll it off the body.");

    // Flags the last roll did not give (the prototype's, a temper's) survive
    // this one: the generator rebuilds value4 from scratch.
    Flags rolledBefore(0, &weapon_type2);
    for (auto &n: obj->getProperty("affixes").split(" ")) {
        n.stripWhiteSpace();
        if (!n.empty() && n != "two_hands" && weapon_type2.value(n, true) != NO_FLAG)
            rolledBefore.setBit(weapon_type2.value(n, true));
    }
    int keep = obj->value4() & ~rolledBefore.getValue() & ~WEAPON_TWO_HANDS;

    WeaponGenerator gen;
    gen.item(obj)
        .alignment(ch->alignment)
        .player(ch->getPC())
        .caster(profile == "caster")
        .tier(tier)
        .craftWindow(minCm, maxCm)
        .withoutMagic(noMagic);
    // A blueprint's hands are its own: never a jackpot two-hander off a one-handed sword.
    if (IS_SET(obj->pIndexData->value[4], WEAPON_TWO_HANDS))
        gen.addRequirement("two_hands");
    else
        gen.addForbidden("two_hands");
    for (auto &n: force.split(" ")) {
        n.stripWhiteSpace();
        if (!n.empty())
            gen.addRequirement(n);
    }
    // A crafted weapon keeps its blueprint's material: no material affix.
    for (const char *m: { "platinum", "titanium", "wood", "ice" })
        gen.addForbidden(m);
    gen.randomizeStats();
    obj->value4(obj->value4() | keep);

    return Register(atoi(obj->getProperty("measure_m").c_str()));
}

NMI_INVOKE(Root, randomizeWeapon, "(obj, ch, tier[, stats, wclass, worstTier, profile, imbue, noMagic]): применить rand_all [или rand_stat] к этому оружию для данного персонажа и tier; wclass фиксирует класс оружия, worstTier задает диапазон тиров, profile caster берет цены аффиксов для кастера, окно двуручного x two_hand_k_caster (раса ниже large) и случайный класс без caster_skip (посох), imbue true -- посох (wclass staff, тир rare+) с зарядами заклинания; noMagic true -- без аффиксов с пометкой magic в item_affixes.json (крафт члена Клана Ярости)")
{
    ::Object *obj = argnum2item(args, 1);
    Character *ch = argnum2character(args, 2);
    int bestTier = argnum2number(args, 3);
    bool stats = args.size() > 3 ? argnum2boolean(args, 4) : false;
    DLString wclass = args.size() > 4 ? argnum2string(args, 5) : DLString::emptyString;
    int worstTier = args.size() > 5 ? argnum2number(args, 6) : bestTier;
    DLString profile = args.size() > 6 ? argnum2string(args, 7) : DLString::emptyString;
    bool imbue = args.size() > 7 ? argnum2boolean(args, 8) : false;
    bool noMagic = args.size() > 8 && argnum2boolean(args, 9);

    if (obj->item_type != ITEM_WEAPON)
        throw Scripting::Exception("Item is not a weapon for randomize.");
    if (bestTier < BEST_TIER || bestTier > WORST_TIER)
        throw Scripting::Exception("Invalid weapon tier.");
    if (worstTier < bestTier || worstTier > WORST_TIER)
        throw Scripting::Exception("Invalid worst weapon tier: must be between tier and WORST_TIER.");
    if (!wclass.empty() && !weapon_class_exists(wclass))
        throw Scripting::Exception("Unknown weapon class.");
    if (!wclass.empty() && stats)
        throw Scripting::Exception("Weapon class only applies to rand_all: call without stats.");
    if (imbue && wclass != "staff")
        throw Scripting::Exception("Only a staff can be imbued: pass wclass staff.");

    // A single tier stays exactly as the caller decided; a window means the caller
    // wants the usual weighted roll confined to it.
    int tier = worstTier > bestTier ? random_weapon_tier_range(bestTier, worstTier, 0) : bestTier;

    if (stats) {
        WeaponGenerator()
            .item(obj)
            .alignment(ch->alignment)
            .player(ch->getPC())
            .caster(profile == "caster")
            .tier(tier)
            .withoutMagic(noMagic)
            .randomizeStats();
    }
    else {
        WeaponGenerator gen;
        // An imbued staff: one of the two charged affixes is forced, if a spell
        // of the item's tier and level fits (item_affixes "charged").
        if (imbue)
            gen.addRequirement(number_percent() <= 50 ? "charged_def" : "charged_off");

        gen
            .item(obj)
            .alignment(ch->alignment)
            .player(ch->getPC())
            .caster(profile == "caster")
            // Empty wclass leaves the class to be rolled, as before. A named one bypasses
            // the player-availability filter on purpose: the caller knows what it wants.
            .weaponClass(wclass)
            .tier(tier)
            .withoutMagic(noMagic)
            .randomizeAll();
    }

    return Register();
}

NMI_INVOKE(Root, bestWeaponClass, "(ch): класс оружия, раскачанный персонажем лучше всего (у кастера ничья уходит от caster_skip, посоха), или пустая строка; годится как параметр wclass для randomizeWeapon")
{
    Character *ch = argnum2character(args, 1);

    // NPCs have no skill percentages to compare, so getPC() is null for them and
    // the empty result reads as 'roll a class as before'.
    return Register(best_weapon_class(ch->getPC()));
}

NMI_INVOKE(Root, weaponRefitBase, "(weapon, level): базовые value1, value2, hitroll и damroll оружия из генератора на уровне level, с его собственными поправками (List из 4 чисел); пустой List, если оружие не из генератора")
{
    ::Object *obj = argnum2item(args, 1);
    int level = argnum2number(args, 2);
    RegList::Pointer list(NEW);
    int v1, v2, hr, dr;

    if (weapon_refit_base(obj, level, v1, v2, hr, dr)) {
        list->push_back(Register(v1));
        list->push_back(Register(v2));
        list->push_back(Register(hr));
        list->push_back(Register(dr));
    }
    return wrap(list);
}

NMI_INVOKE(Root, weaponBaseRoll, "(tier, level, wclass): базовый hitroll/damroll оружия этого tier, уровня и класса по таблице weapon_damroll_tiers; цель для enchant weapon и temper")
{
    int tier = argnum2number(args, 1);
    int level = URANGE(1, argnum2number(args, 2), MAX_LEVEL);
    int wclass = argnum2number(args, 3);

    if (tier < BEST_TIER || tier > WORST_TIER)
        throw Scripting::Exception("Invalid weapon tier.");
    if (weapon_class.name(wclass).empty())
        throw Scripting::Exception("Unknown weapon class.");

    return Register(WeaponCalculator(tier, level, wclass).getDamroll());
}

NMI_INVOKE(Root, weaponBase, "(tier, level, wclass, shareMille): базовые value1, value2, hitroll и damroll оружия класса wclass (число из .tables.weapon_class) этого tier и уровня по таблицам генератора (List из 4 чисел); shareMille -- доля двуручного в тысячных (1000 одноручное, 1750 двуручное): множит средний урон и damroll, hitroll нет")
{
    int tier = argnum2number(args, 1);
    int level = URANGE(1, argnum2number(args, 2), MAX_LEVEL);
    int wclass = argnum2number(args, 3);
    int share = argnum2number(args, 4);

    if (tier < BEST_TIER || tier > WORST_TIER)
        throw Scripting::Exception("Invalid weapon tier.");
    if (weapon_class.name(wclass).empty())
        throw Scripting::Exception("Unknown weapon class.");
    if (share <= 0)
        throw Scripting::Exception("Bad two-hand share.");

    // Same shape as a generated weapon's refit base (weapon_refit_base): the
    // share scales the dice average and damroll, hitroll stays one-handed.
    float mult = share / 1000.0f;
    WeaponCalculator calc(tier, level, wclass, 0, mult);
    RegList::Pointer list(NEW);
    list->push_back(Register(calc.getValue1()));
    list->push_back(Register(calc.getValue2()));
    list->push_back(Register(WeaponCalculator(tier, level, wclass).getDamroll()));
    list->push_back(Register((int)(WeaponCalculator(tier, level, wclass).getDamroll() * mult)));
    return wrap(list);
}

// Gear-sage scorer in characterwrapper.cpp, shared with gearAdvice.
double ga_item_points( ::Object *o, bool caster );
double ga_item_score( Character *target, ::Object *o, ItemProfile profile );

NMI_INVOKE(Root, itemOneM, "(level, profile[, slot]): одна мера M в очках оценки (dr + hr + 10 hp + 10 mana за бросок, броски = level / коэффициент слота); profile caster|melee (agile здесь считается melee)")
{
    int level = URANGE(1, argnum2number(args, 1), MAX_LEVEL);
    DLString profile = argnum2string(args, 2);
    DLString slot = args.size() > 2 ? argnum2string(args, 3) : DLString::emptyString;

    return Register((int)std::round(item_one_m(level, profile == "caster", slot)));
}

NMI_INVOKE(Root, itemPoints, "(obj, profile): базовая ценность предмета в очках оценки, без поправок на персонажа (AC на уровне предмета); profile caster|melee (agile здесь считается melee)")
{
    ::Object *obj = argnum2item(args, 1);
    DLString profile = argnum2string(args, 2);

    return Register((int)std::round(ga_item_points(obj, profile == "caster")));
}

NMI_INVOKE(Root, itemApplyPoints, "(apply, modifier, level, profile): очки оценки одного аффекта: apply из .tables.apply_flags с модификатором modifier по весам модели (fight/item_value.json) на уровне level, округлено; передай modifier x100, чтобы получить сотые доли очка; profile caster|melee (agile здесь считается melee)")
{
    int location = argnum2number(args, 1);
    int modifier = argnum2number(args, 2);
    int level = URANGE(1, argnum2number(args, 3), MAX_LEVEL);
    DLString profile = argnum2string(args, 4);

    ItemWeights w;
    item_weights(w, profile == "caster", level);
    return Register((int)std::round(item_apply_points(location, modifier, w)));
}

NMI_INVOKE(Root, itemFlagPoints, "(flags, level, profile): очки оценки флагов оружия flags (маска из .tables.weapon_type2) на уровне level по item_affixes.json flag.points_by_level, без поправки на персонажа, округлено; profile caster|melee (agile здесь считается melee)")
{
    int flags = argnum2number(args, 1);
    int level = URANGE(1, argnum2number(args, 2), MAX_LEVEL);
    DLString profile = argnum2string(args, 3);

    return Register((int)std::round(item_weapon_flag_points(flags, level, profile == "caster")));
}

// An object or a prototype from one argument (gearTerms does the same).
static void arg2item_or_proto( const Register &r, ::Object *&obj, obj_index_data *&pObj )
{
    obj = 0;
    pObj = 0;
    if (r.type == Register::OBJECT) {
        ObjIndexWrapper *iw = r.toHandler( ).getDynamicPointer<ObjIndexWrapper>( );
        if (iw)
            pObj = iw->getTarget( );
    }
    if (pObj == 0)
        obj = arg2item( r );
}

NMI_INVOKE(Root, itemWeight, "(obj[, heft]): вес предмета или прототипа по модели веса (fight/item_weight.json), в 1/10 фунта; heft light|medium|heavy вместо своего; без учета <weight> из файла зоны")
{
    ::Object *obj;
    obj_index_data *pObj;
    arg2item_or_proto( argnum( args, 1 ), obj, pObj );
    DLString heft = args.size( ) > 1 ? argnum2string( args, 2 ) : DLString::emptyString;

    return Register( obj ? item_weight( obj, heft ) : item_weight( pObj, heft ) );
}

NMI_INVOKE(Root, subclassWeaponFits, "(rules, obj[, ch]): подходит ли оружие или прототип obj под правила оружия записи подкласса rules (запись .config(\"fight/subclasses\")): класс, тип повреждения, флаги, одноручность; дополнительные типы ударов открывает владение оружием ch (без ch -- того, кто несет obj); false для не-оружия")
{
    Json::Value rules = JsonUtils::fromRegister( argnum( args, 1 ) );
    if (!rules.isObject( ))
        throw Scripting::Exception("rules: a subclass record expected");
    ::Object *obj;
    obj_index_data *pObj;
    arg2item_or_proto( argnum( args, 2 ), obj, pObj );

    Character *ch = args.size( ) > 2 ? argnum2character( args, 3 ) : obj ? obj->getCarrier( ) : 0;

    return Register( obj ? subclass_weapon_fits( rules, obj, ch ) : subclass_weapon_fits( rules, pObj, ch ) );
}

NMI_INVOKE(Root, itemAutoCost, "(obj): цена прототипа (или прототипа предмета) по модели цены, в серебре: min(cap, база + 7 x M x level), без учета <cost> из файла зоны")
{
    ::Object *obj;
    obj_index_data *pObj;
    arg2item_or_proto( argnum( args, 1 ), obj, pObj );

    return Register( item_auto_cost( obj ? obj->pIndexData : pObj ) );
}

NMI_INVOKE(Root, itemScore, "(obj, ch, profile): ценность предмета для персонажа ch так, как ее считает мудрец (service advice): база с поправками на статы, навыки и уже имеющиеся флаги; profile caster|melee|agile, остальное считается melee")
{
    ::Object *obj = argnum2item(args, 1);
    Character *ch = argnum2character(args, 2);
    DLString profile = argnum2string(args, 3);

    return Register((int)std::round(ga_item_score(ch, obj, item_profile_parse(profile))));
}

// Combat proc helpers (fight_core damage_impl.cpp, skills_impl feniaskillaction.cpp).
double spell_proc_tier_value( const DLString &spellName, int level );

NMI_INVOKE(Root, itemCombatPoints, "(dmgPerRound, controlPct, level, profile): очки оценки боевого эффекта: dmgPerRound доп. урона за раунд и controlPct процентов снятого входящего урона, по эталонному игроку fight/pc_baseline; profile caster|melee (agile здесь считается melee)")
{
    double dmg = argnum2number(args, 1);
    double control = argnum2number(args, 2) / 100.0;
    int level = URANGE(1, argnum2number(args, 3), MAX_LEVEL);
    DLString profile = argnum2string(args, 4);

    return Register((int)std::round(item_combat_points(dmg, control, level, profile == "caster")));
}

NMI_INVOKE(Root, itemProcPoints, "(spell, chance, level, profile): очки оценки боевого прока: ожидаемый урон заклинания на уровне предмета (тир или явное значение) x шанс за раунд, по эталонному игроку; profile caster|melee (agile здесь считается melee)")
{
    DLString spell = argnum2string(args, 1);
    double chance = argnum2number(args, 2);
    int level = URANGE(1, argnum2number(args, 3), MAX_LEVEL);
    DLString profile = argnum2string(args, 4);

    return Register((int)std::round(item_proc_points(spell, chance, 1, level, profile == "caster")));
}

NMI_INVOKE(Root, questScroll, "(ch): свиток познания для игрока ch, как награда квестора (+2-4% к 1-2 недоученным умениям, только для ch); null если учить нечего")
{
    Character *ch = argnum2character(args, 1);
    if (ch->is_npc( ))
        return Register( );

    ::Object *scroll = quest_scroll_create( ch->getPC( ) );
    if (!scroll)
        return Register( );

    obj_to_room( scroll, get_room_instance( ROOM_VNUM_FENIA_STORAGE ) );
    return WrapperManager::getThis( )->getWrapper( scroll );
}

NMI_INVOKE(Root, itemCost, "(measureCm, level): цена предмета по единой модели: measure.cost_k x M x уровень (M в сотых долях), как у генераторов")
{
    int cm = argnum2number(args, 1);
    int level = URANGE(1, argnum2number(args, 2), MAX_LEVEL);
    return Register(item_model_cost(cm, level));
}

NMI_INVOKE(Root, generateWeapon, "(weapon, ch, skill, tier[, penalty, increment]): выставить статы для weapon или улучшить в бою")
{
    ::Object *weapon = argnum2item(args, 1);
    Character *ch = argnum2character(args, 2);
    Skill *skill = argnum2skill(args, 3);
    int tier = argnum2number(args, 4);
    int hr_tier, dr_tier;
    hr_tier = dr_tier = tier;
    float penalty = args.size() > 4 ? argnum2number(args, 5) / 100.0 : 1; // must be specified in %
    bool increment = args.size() > 5 ? argnum2boolean(args, 6) : false;

    if (weapon->item_type != ITEM_WEAPON)
        throw Scripting::Exception("Item is not a weapon for generation.");
    if (tier < BEST_TIER || tier > WORST_TIER)
        throw Scripting::Exception("Invalid weapon tier.");

    if (IS_GOOD(ch)) {
        hr_tier = max(BEST_TIER, hr_tier - 1);
        dr_tier = min(WORST_TIER, dr_tier + 1);
    }
    if (IS_EVIL(ch)) {
        dr_tier = max(BEST_TIER, dr_tier - 1);
        hr_tier = min(WORST_TIER, hr_tier + 1);
    }

    if (!increment) {
        if (penalty < 1) {
            WeaponGenerator()
                .item(weapon)
                .skill(skill->getIndex())
                .valueTier(tier)
                .hitrollTier(hr_tier)
                .damrollTier(dr_tier)
                .hitrollMinStartValue(1)
                .damrollMinStartValue(1)
                .hitrollStartPenalty(penalty)
                .damrollStartPenalty(penalty)
                .assignValues()
                .assignStartingHitroll()
                .assignStartingDamroll();
        }
        else {
            WeaponGenerator()
                .item(weapon)
                .skill(skill->getIndex())
                .valueTier(tier)
                .hitrollTier(hr_tier)
                .damrollTier(dr_tier)
                .assignValues()
                .assignHitroll()
                .assignDamroll();
        }
    }
    else {
        WeaponGenerator()
            .item(weapon)
            .skill(skill->getIndex())
            .hitrollTier(hr_tier)
            .damrollTier(dr_tier)
            .incrementHitroll()
            .incrementDamroll();
    }
        
    return Register();
}

NMI_INVOKE(Root, interpolate, "(x, x1, x2, y1, y2): линейно интерполировать значение Y в промежутке от Y1 до Y2, для данной координаты X из промежутка X1, X2")
{
    int  x = argnum2number(args, 1);
    int x1 = argnum2number(args, 2);
    int x2 = argnum2number(args, 3);
    int y1 = argnum2number(args, 4);
    int y2 = argnum2number(args, 5);

    return Register((int)linear_interpolation(x, x1, x2, y1, y2));
}

NMI_INVOKE(Root, jsonParse, "(text): a JSON string as Fenia values, the mapping .config uses: an object becomes a structure with fields, an array a list (size(), list[i + 0]), numbers whole; throws on text that is not JSON")
{
    DLString text = args2string(args);
    Json::Value value;
    Json::Reader reader;

    if (!reader.parse(text, value))
        throw Scripting::Exception("jsonParse: " + reader.getFormattedErrorMessages());

    return JsonUtils::toRegister(value);
}

NMI_INVOKE(Root, config, "(name): read-only доступ до конфигурационного json-файла (fedit list)")
{
    DLString fileName = args2string(args);
    Configurable::Pointer cfg = configReg->get(fileName);
    
    if (!cfg)
        throw Scripting::Exception("Configurable not found");

    return JsonUtils::toRegister(cfg->getValue());
}

NMI_INVOKE(Root, configReload, "(name): перечитать с диска fight/to_hit, fight/mob_tiers, fight/item_value, fight/armor_profiles или fight/saves, с вызовом обработчика загрузки")
{
    DLString fileName = args2string(args);

    // Not every handler survives a broken file: weapon_names crashes the next reset.
    if (fileName != "fight/to_hit" && fileName != "fight/mob_tiers"
        && fileName != "fight/item_value" && fileName != "fight/armor_profiles"
        && fileName != "fight/saves")
        throw Scripting::Exception("This config does not reload at runtime");

    Configurable::Pointer cfg = configReg->get(fileName);

    if (!cfg)
        throw Scripting::Exception("Configurable not found");

    cfg->load();
    return Register(1);
}

NMI_INVOKE(Root, savesChanceAt, "(victimLevel, castLevel, svs[, shift[, model]]): saves vs spell chance in permille (0..1000) from bare numbers, no roll. svs = saving_throw as on the character (negative is better), shift = extra percent (resist, berserk...). model defaults to the live fight/saves model; 0 legacy, 1 curve")
{
    int victimLevel = argnum2number(args, 1);
    int castLevel = argnum2number(args, 2);
    int svs = argnum2number(args, 3);
    int shift = args.size() > 3 ? argnum2number(args, 4) : 0;
    int model = args.size() > 4 ? argnum2number(args, 5) : saves_model();

    if (model < 0 || model > 1)
        throw Scripting::IllegalArgumentException();

    return Register(saves_chance_at(victimLevel, castLevel, svs, shift, model));
}

NMI_INVOKE(Root, savesDispelChance, "(dispelLevel, affectLevel): chance in percent (0..100) that an affect of affectLevel holds against a dispel of dispelLevel, no roll. Duration and own-debuff adjustments are the caller's")
{
    int disLevel = argnum2number(args, 1);
    int affLevel = argnum2number(args, 2);
    return Register(savesDispelChance(disLevel, affLevel));
}

NMI_INVOKE(Root, savesModel, "(): the saves model C++ actually rolls: 1 curve, 0 legacy. 0 also when fight/saves.json asks for 1 but a curve knob is missing or out of range")
{
    return Register(saves_model());
}

NMI_INVOKE(Root, armorReductionAt, "(level, armor[, bash, slash]): permille (0..1000) of melee damage armor stops against a normal mob of the same level, as ch.armorReduction() computes it. armor on the model 1 scale, as score shows it (positive is better; from the raw fields a PC column is 100 - ch.armorN, a mob column -ch.armorN, N 0 pierce, 1 bash, 2 slash). One value counts for pierce, bash and slash; three values are pierce, bash, slash and the reductions are averaged. 0 under the legacy armor model")
{
    int level = argnum2number(args, 1);

    if (args.size() < 2)
        throw Scripting::NotEnoughArgumentsException();
    if (args.size() != 2 && args.size() != 4)
        throw Scripting::IllegalArgumentException();

    if (args.size() == 2) {
        int armor = argnum2number(args, 2);
        return Register(to_hit_ref_permille(level, armor, armor, armor));
    }

    return Register(to_hit_ref_permille(level, argnum2number(args, 2),
                                        argnum2number(args, 3), argnum2number(args, 4)));
}

NMI_INVOKE(Root, toHitModel, "([n]): модель попадания и брони: 0 старый d20, 1 модель брони, -1 снова как в fight/to_hit; без аргумента не меняет; возвращает действующую модель")
{
    if (!args.empty()) {
        int model = argnum2number(args, 1);

        if (model < -1 || model > 1)
            throw Scripting::IllegalArgumentException();

        to_hit_model_override(model);
    }

    return Register(to_hit_model());
}


NMI_INVOKE(Root, help, "(id[, ch]): вернуть текст статьи справки по id (на языке зрителя ch, если указан) или исключение")
{
    int id = argnum2number(args, 1);
    HelpArticle::Pointer article = helpManager->getArticle(id);

    if (article.isEmpty())
        throw Scripting::Exception("Help article with this ID not found");

    if (args.size( ) > 1)
        return Register(article->getText(argnum2character(args, 2)));

    // Skill and class helps read their viewer unconditionally: a null ch
    // segfaults. Without one, read as the web help dump does.
    PCharacter dummy;
    dummy.setName("Kadm");
    dummy.setRussianName("Кадм||а|у|а|ом|е");
    dummy.setLevel(1);
    dummy.setSex(SEX_MALE);
    return Register(article->getText(&dummy));
}

NMI_INVOKE(Root, helpTitle, "(id, ch): заголовок статьи справки id на языке ch, или null, если статьи нет, это синоним или ch ее не видит")
{
    int id = argnum2number(args, 1);
    Character *ch = argnum2character(args, 2);
    HelpArticle::Pointer article = helpManager->getArticle(id);

    if (article.isEmpty() || !article->visible(ch))
        return Register();

    DLString title = article->getTitle(DLString::emptyString, Player::displayLang(ch));
    if (title.empty())
        return Register();

    return Register(title);
}

NMI_INVOKE(Root, hostPrefixOwners, "(prefix): список (List) Map с полями name и host: персонажи, заходившие с адреса, который начинается с prefix (адрес -- точный, если он есть, иначе первый подходящий)")
{
    RegList::Pointer list(NEW);
    DLString prefix = args2string(args);
    prefix.toLower( );

    if (!prefix.empty( ))
        for (auto &m: HostIndex::hostPrefixOwners(prefix)) {
            Register mapReg = Register::handler<IdContainer>();
            IdContainer *map = mapReg.toHandler().getDynamicPointer<IdContainer>();
            map->setField(IdRef("name"), m.first);
            map->setField(IdRef("host"), m.second);
            list->push_back(mapReg);
        }

    return wrap(list);
}

// One pfile walk for every quest: a per-player read from Fenia would walk them all again per call.
NMI_INVOKE(Root, gqLeaders, "(rows): лучшие в глобальных квестах. Map: ключ id квеста, значение -- List из Map с полями n (число побед) и names (List имен с этим числом), от лучших, не больше rows строк (1..50)")
{
    int rows = args2number(args);
    rows = URANGE(1, rows, 50);
    XMLAttributeStatistic::Statistic stat = XMLAttributeStatistic::gatherAll("gquest");

    Register resultReg = Register::handler<IdContainer>();
    IdContainer *result = resultReg.toHandler().getDynamicPointer<IdContainer>();

    for (auto &s: stat) {
        XMLAttributeStatistic::StatRecordList &records = s.second;
        RegList::Pointer groups(NEW);
        auto r = records.begin();

        // Records come sorted best first: equal counts share one row, as in 'gquest stat'.
        for (int cnt = 0; r != records.end() && cnt < rows; cnt++) {
            int last = r->second;
            RegList::Pointer names(NEW);

            for ( ; r != records.end() && r->second == last; r++)
                names->push_back(Register(r->first));

            Register groupReg = Register::handler<IdContainer>();
            IdContainer *group = groupReg.toHandler().getDynamicPointer<IdContainer>();
            group->setField(IdRef("n"), last);
            group->setField(IdRef("names"), ::wrap(names));
            groups->push_back(groupReg);
        }

        result->setField(IdRef(s.first), ::wrap(groups));
    }

    return resultReg;
}

NMI_INVOKE(Root, finger, "(ip): список (.List) имен персонажей, заходивших с этого IP адреса")
{
    RegList::Pointer players(NEW);

    for (auto &name: HostIndex::hostOwners(args2string(args)))
        players->push_back(Register(name));

    return ::wrap(players);
}

NMI_GET(Root, player_kills, "статистика убийств мобов. Array ключ имя персонажа, значение - Array где ключ vnum моба, значение - структура с полями total, last_time")
{
    Register playerKillsReg = Register::handler<RegContainer>();
    RegContainer *playerKillsContainer = playerKillsReg.toHandler().getDynamicPointer<RegContainer>();

    for (auto p: player_kill_stat) {
        Register vnumStatReg = Register::handler<RegContainer>();
        RegContainer *vnumStatContainer = vnumStatReg.toHandler().getDynamicPointer<RegContainer>();
        
        DLString playerName = p.first;
        auto &vnumStats = p.second;

        for (auto v: vnumStats) {
            int vnum = v.first;
            auto &killStat = v.second;

            Register killStatReg = Register::handler<IdContainer>();
            IdContainer *killStatContainer = killStatReg.toHandler().getDynamicPointer<IdContainer>();
            killStatContainer->setField(IdRef("total"), killStat.first);
            killStatContainer->setField(IdRef("last_time"), (int)killStat.second);

            vnumStatContainer->setField(vnum, killStatReg);
        }

        playerKillsContainer->setField(playerName, vnumStatReg);
    }

    return playerKillsReg;
}

NMI_INVOKE(Root, arg_is_gold, "(arg): true если аргумент это gold, золото, золота, золотых")
{
    return arg_is_gold(args2string(args));
}

NMI_INVOKE(Root, arg_is_silver, "(arg): true если аргумент это coin, silver, серебра, монет")
{
    return arg_is_silver(args2string(args));
}

NMI_INVOKE(Root, arg_is, "(arg,kw): true если для kw='help' arg это одно из 'he', 'довід' (fedit grammar/synonyms)")
{
    return arg_is(argnum2string(args, 1), argnum2string(args, 2));
}

NMI_INVOKE(Root, arg_is_strict, "(arg,kw): true если для kw='help' arg это одно из 'help', 'довідка' (fedit grammar/synonyms)")
{
    return arg_is_strict(argnum2string(args, 1), argnum2string(args, 2));
}

