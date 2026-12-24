/* $Id: objectwrapper.cpp,v 1.1.4.33.6.15 2009/11/04 03:24:33 rufina Exp $
 *
 * ruffina, 2004
 */

#include "logstream.h"
#include "pcharacter.h"
#include "core/object.h"
#include "affect.h"
#include "room.h"
#include "pcharactermanager.h"
#include "save.h"
#include "merc.h"
#include "loadsave.h"
#include "attacks.h"
#include "wearloc_utils.h"
#include "weapons.h"
#include "skill.h"
#include "skillmanager.h"
#include "tohit.h"
#include "occupations.h"
#include "behavior.h"
#include "json_utils_ext.h"

#include "grammar_entities_impl.h"
#include "personalquestreward.h"
#include "objectwrapper.h"
#include "chargedprops.h"
#include "roomwrapper.h"
#include "structwrappers.h"
#include "characterwrapper.h"
#include "objindexwrapper.h"
#include "wrappermanager.h"
#include "affectwrapper.h"
#include "reglist.h"
#include "nativeext.h"
#include "wrap_utils.h"
#include "subr.h"
#include "item_progs.h"
#include "fenia_utils.h"
#include "drink_utils.h"
#include "material.h"
#include "damageflags.h"
#include "def.h"

using namespace std;
using namespace Scripting;

NMI_INIT(ObjectWrapper, "предмет")

bool oprog_drop(::Object *obj, Character *ch);

ObjectWrapper::ObjectWrapper( ) : target( NULL )
{
    
}

void ObjectWrapper::setSelf( Scripting::Object *s )
{
    WrapperBase::setSelf( s );

    if (!self && target) {
        target->wrapper = 0;
        target = 0;
    }
}

void ObjectWrapper::extract( bool count )
{
    if (target) {
        target->wrapper = 0;
        target = 0;
    } else {
        LogStream::sendError() << "Object wrapper: extract without target" << endl;
    }

    GutsContainer::extract( count );
}

bool ObjectWrapper::targetExists() const
{
    return true;
    
    if (!target)
        return false;
    if (zombie)
        return false;
    if (target->extracted || target->getID() == 0)
        return false;

    return true;
}

void ObjectWrapper::setTarget( ::Object *target )
{
    this->target = target;
    id = target->getID( );
}

::Object *
ObjectWrapper::getTarget() const
{
    checkTarget();
    return target;
}

void ObjectWrapper::checkTarget( ) const 
{
    if (zombie.getValue())
        throw Scripting::Exception( "Non existent object referenced" );

    if (target == NULL) 
        throw Scripting::Exception( "Object is offline" );
}

NMI_GET( ObjectWrapper, online, "предмет сейчас в мире (а не в профайлах)" )
{
    return Register( target != NULL );
}

NMI_GET( ObjectWrapper, dead, "true если предмет уничтожен" )
{
    return Register( zombie.getValue() );
}

NMI_GET( ObjectWrapper, id , "уникальный идентификатор предмета")
{
    return DLString(id.getValue( ));
}

NMI_GET( ObjectWrapper, vnum , "номер прототипа предмета из арии") 
{ 
    checkTarget( ); 
    return target->pIndexData->vnum;
}

NMI_GET( ObjectWrapper, short_descr , "описание, видимое в инвентаре и при манипуляциях")
{
    checkTarget( );
    return Register( target->getShortDescr(LANG_DEFAULT) );
}

NMI_SET( ObjectWrapper, short_descr , "описание, видимое в инвентаре и при манипуляциях")
{
    checkTarget( );
    target->setShortDescr(arg.toString(), LANG_DEFAULT );
}

NMI_GET( ObjectWrapper, real_short_descr , "описание без учета restring-а")
{
    checkTarget( );
    return Register( target->getRealShortDescr(LANG_DEFAULT) );
}

NMI_GET( ObjectWrapper, gender , "грамматический род и число (n, m, f, p или null)")
{
    checkTarget();
    if (target->gram_gender == MultiGender::UNDEF)
        return Register();
    return Register( target->gram_gender.toString() );
}

NMI_SET( ObjectWrapper, gender , "грамматический род и число (n, m, f, p или null)")
{
    checkTarget();
    MultiGender mg(MultiGender::UNDEF);

    if (arg.type != Register::NONE) {
        mg.fromString(arg.toString().c_str());
        if (mg == MultiGender::UNDEF)
            throw Scripting::Exception("Invalid gender, must be one of: n m f p, or null");
    }

    target->gram_gender = mg;
    target->updateCachedNouns();
}

NMI_GET( ObjectWrapper, description , "описание, видимое на земле")
{
    checkTarget( );
    return Register( target->getDescription(LANG_DEFAULT) );
}

NMI_SET( ObjectWrapper, description , "описание, видимое на земле")
{
    checkTarget( );
    target->setDescription( arg.toString(), LANG_DEFAULT );
}

NMI_INVOKE( ObjectWrapper, getDescr, "(lang): описание на земле на языке lang (0=en,1=ru,2=ua)" )
{
    checkTarget( );
    return Register( target->getDescription( argnum2lang(args, 1) ) );
}

NMI_INVOKE( ObjectWrapper, setDescr, "(text, lang): установить описание на земле для языка lang (0=en,1=ru,2=ua)" )
{
    checkTarget( );
    DLString text = argnum2string( args, 1 );
    target->setDescription( text, argnum2lang(args, 2) );
    return Register( );
}

NMI_INVOKE( ObjectWrapper, getShort, "(lang): короткое описание на языке lang (0=en,1=ru,2=ua)" )
{
    checkTarget( );
    return Register( target->getShortDescr( argnum2lang(args, 1) ) );
}

NMI_INVOKE( ObjectWrapper, setShort, "(text, lang): установить короткое описание для языка lang (0=en,1=ru,2=ua)" )
{
    checkTarget( );
    DLString text = argnum2string( args, 1 );
    target->setShortDescr( text, argnum2lang(args, 2) );
    return Register( );
}

NMI_GET( ObjectWrapper, material, "материалы (.Material), из которых сделан предмет")
{
    checkTarget( );
    return MaterialWrapper::wrap(target->getMaterial());
}

NMI_SET(ObjectWrapper, material, "материалы (.Material), из которых сделан предмет")
{
    checkTarget();

    if (arg.type == Register::STRING) {
        target->setMaterial(arg.toString());

    } else if (arg.type == Register::OBJECT) {
        MaterialWrapper *mw = wrapper_cast<MaterialWrapper>(arg);
        target->setMaterial(mw->names);

    } else {
        throw CustomException("Object material can be either a string or a .Material structure");
    }
}


NMI_GET( ObjectWrapper, name , "имена предмета, на которые он откликается")
{
    checkTarget( );
    return Register( String::toString(target->getKeyword()) );
}

NMI_SET( ObjectWrapper, name , "имена предмета, на которые он откликается")
{
    checkTarget( );
    target->setKeyword( arg.toString() );
}

NMI_GET( ObjectWrapper, pocket, "название кармана, в котором лежит предмет, или пустая строка")
{
    checkTarget( );
    return Register( target->pocket );
}

NMI_SET( ObjectWrapper, pocket, "название кармана, в котором лежит предмет, или пустая строка")
{
    checkTarget( );
    target->pocket = arg.toString( );
}

NMI_GET( ObjectWrapper, level , "уровень предмета")
{
    checkTarget( );
    return Register( target->level );
}

NMI_SET( ObjectWrapper, level , "уровень предмета")
{
    checkTarget( );
    target->level = arg.toNumber( );
}

NMI_GET( ObjectWrapper, condition , "состояние, от 0 [уж.] до 100")
{
    checkTarget( );
    return Register( target->condition );
}

NMI_SET( ObjectWrapper, condition , "состояние, от 0 [уж.] до 100")
{
    checkTarget( );
    obj_set_condition( target, arg.toNumber( ) );
}

NMI_GET( ObjectWrapper, cost , "цена в серебре")
{
    checkTarget( );
    return Register( target->cost );
}

NMI_SET( ObjectWrapper, cost , "цена в серебре")
{
    checkTarget( );
    target->cost = arg.toNumber( );
}

NMI_GET( ObjectWrapper, extra_flags, "дополнительные флаги (таблица .tables.extra_flags)")
{
    checkTarget( );
    return Register( target->extra_flags );
}

NMI_SET( ObjectWrapper, extra_flags, "дополнительные флаги (таблица .tables.extra_flags)")
{
    checkTarget( );
    target->extra_flags = arg.toNumber( );
}

NMI_GET( ObjectWrapper, wear_flags, "куда можно надеть предмет (таблица .tables.wear_flags)")
{
    checkTarget( );
    return Register( target->wear_flags);
}

NMI_SET( ObjectWrapper, wear_flags, "куда можно надеть предмет (таблица .tables.wear_flags)")
{
    checkTarget( );
    target->wear_flags = arg.toNumber( );
}

NMI_GET( ObjectWrapper, timer, "через сколько тиков исчезнет или -1")
{
    checkTarget( );
    return Register( target->timer );
}

NMI_SET( ObjectWrapper, timer, "через сколько тиков исчезнет или -1")
{
    checkTarget( );
    target->timer = arg.toNumber( );
}

NMI_GET( ObjectWrapper, timestamp, "реальное время в секундах, когда исчезнет лимит")
{
    checkTarget( );
    return Register((int)target->timestamp);
}

NMI_SET( ObjectWrapper, timestamp, "реальное время в секундах, когда исчезнет лимит")
{
    checkTarget( );
    target->timestamp = arg.toNumber( );
}

NMI_GET( ObjectWrapper, water_float, "время плавания")
{
    checkTarget( );
    return Register( target->water_float );
}

NMI_SET( ObjectWrapper, water_float, "время плавания")
{
    checkTarget( );
    target->water_float = arg.toNumber( );
}

NMI_GET(ObjectWrapper, killer , "имя убийцы для трупов или строка '!anybody!'")
{
    checkTarget();
    return Register(target->killer);
}

NMI_SET(ObjectWrapper, killer , "имя убийцы для трупов или строка '!anybody!'")
{
    checkTarget();
    target->killer = arg.toString();
}

NMI_GET(ObjectWrapper, count , "счетчик лута для трупов")
{
    checkTarget();
    return Register(target->count);
}

NMI_SET(ObjectWrapper, count , "счетчик лута для трупов")
{
    checkTarget();
    target->count = arg.toNumber();
}

NMI_GET(ObjectWrapper, from , "куда была надета вещь из трупа; или имя владельца части тела; или имя владельца трупа")
{
    checkTarget();
    return Register(target->from);
}

NMI_SET(ObjectWrapper, from , "куда была надета вещь из трупа; или имя владельца части тела; или имя владельца трупа")
{
    checkTarget();
    target->from = arg.toString();
}

NMI_GET(ObjectWrapper, reset_mob , "ID моба, с которым предмет появился при ресете (строка, как ch.id), или \"0\"")
{
    checkTarget();
    return Register(DLString(target->reset_mob));
}

NMI_GET(ObjectWrapper, reset_room , "внум комнаты, где предмет появился на полу при ресете, или 0")
{
    checkTarget();
    return Register(target->reset_room);
}

NMI_GET( ObjectWrapper, cppBehavior, "тип C++-поведения предмета (например BasicObjectBehavior) или пустая строка, если его нет")
{
    checkTarget( );
    if (!target->behavior)
        return Register( "" );
    return Register( target->behavior->getType( ) );
}

NMI_GET( ObjectWrapper, owner , "имя персонажа-владельца (для трупов и личных вещей)")
{
    checkTarget( );
    return target->getOwner();
}

NMI_SET( ObjectWrapper, owner , "имя персонажа-владельца (для трупов и личных вещей)")
{
    DLString d = arg.toString( );
    checkTarget( );
    target->setOwner( d );
}

NMI_GET( ObjectWrapper, personal, "установить или вернуть англ. имя собственника для личной вещи (или null)")
{
    checkTarget();
    if (!target->getOwner().empty() && target->behavior && target->behavior.getDynamicPointer<PersonalQuestReward>())
        return Register(target->getOwner());
    return Register();
}

NMI_INVOKE( ObjectWrapper, questRewardRefresh, "(ch): пересобрать ненадетую личную награду под ch (уровень, значения, аффекты), как при надевании; false, если это не личная награда со свойствами" )
{
    checkTarget();
    Character *ch = argnum2character(args, 1);

    if (target->wear_loc != wear_none)
        throw Scripting::Exception("object is equipped");

    if (!target->behavior)
        return Register(false);

    PersonalQuestReward *reward = target->behavior.getDynamicPointer<PersonalQuestReward>();
    if (!reward || reward->questFamily().empty())
        return Register(false);

    // Unworn, so equip() only rewrites the item: its affects are hung
    // unapplied and reach a wearer on the next wear.
    reward->equip(ch);
    return Register(true);
}

NMI_SET( ObjectWrapper, personal, "установить или вернуть англ. имя собственника для личной вещи (или null)")
{
    checkTarget();

    if (arg.type == Register::NONE) {
        target->setOwner(DLString::emptyString);
        target->behavior.clear();
        return;
    }

    PCMemoryInterface *pci = PCharacterManager::findPlayer(arg.toString());
    if (!pci)
        throw Scripting::Exception("Player with this name not found");

    target->setOwner(pci->getName());
    SET_BIT(target->extra_flags, ITEM_NOPURGE|ITEM_NOSAC|ITEM_BURN_PROOF|ITEM_NOSELL);

    try {
        AllocateClass::Pointer p = Class::allocateClass( "PersonalQuestReward" );
        if (p) {
            target->behavior.setPointer( p.getDynamicPointer<ObjectBehavior>( ) );
            target->behavior->setObj(target);
        }
    } catch (const ExceptionClassNotFound &e) {
        LogStream::sendError( ) << e.what( ) << endl;
        throw Scripting::Exception(e.what());
    }
}

NMI_GET( ObjectWrapper, item_type, "тип предмета (таблица .tables.item_table)")
{
    checkTarget( );
    return Register( target->item_type);
}
NMI_GET( ObjectWrapper, wear_loc, "имя локации, куда надет сейчас, или none")
{
    checkTarget( );
    return Register( target->wear_loc->getName( ) );
}

NMI_GET( ObjectWrapper, wearlocs, "список локаций (.Wearloc), куда надевается")
{
    checkTarget();
    RegList::Pointer rc(NEW);

    for (int w = 0; w < wearlocationManager->size(); w++) {
        Wearlocation *wearloc = wearlocationManager->find(w);
        if (wearloc->matches(target))
            rc->push_back(WearlocWrapper::wrap(wearloc->getName()));
    }

    return wrap(rc);
}


NMI_GET(ObjectWrapper, worn, "true если надето, но не на хвост и не в волосы")
{
    checkTarget();
    return Register(obj_is_worn(target));
}
NMI_GET( ObjectWrapper, weightTotal, "вес предмета с учетом содержимого")
{
    checkTarget( );
    return Register( target->getWeight( ) );
}

NMI_GET( ObjectWrapper, weight, "вес предмета")
{
    checkTarget( );
    return Register( target->weight );
}

NMI_SET( ObjectWrapper, weight, "вес предмета")
{
    checkTarget( );
    // Through obj_set_weight: an item already carried keeps the carry weight right.
    obj_set_weight( target, arg.toNumber( ) );
}

NMI_GET( ObjectWrapper, ave, "среднее повреждение оружия или 0")
{
    checkTarget( );
    return weapon_ave(target);
}

NMI_GET( ObjectWrapper, weapon_class, "класс оружия с учетом аффектов на предмете (таблица .tables.weapon_class)")
{
    checkTarget();
    return Register( get_weapon_class(target) );
}

NMI_GET( ObjectWrapper, weapon_attack, "тип атаки оружия с учетом аффектов на предмете (таблица .tables.weapon_flags)")
{
    checkTarget();
    return Register( get_weapon_attack(target) );
}

NMI_GET( ObjectWrapper, dice_number, "число кубиков урона оружия с учетом аффектов на предмете")
{
    checkTarget();
    return Register( get_weapon_dice_number(target) );
}

NMI_GET( ObjectWrapper, dice_size, "грани кубиков урона оружия с учетом аффектов на предмете")
{
    checkTarget();
    return Register( get_weapon_dice_size(target) );
}

NMI_GET( ObjectWrapper, effective_ave, "средний урон оружия с учетом аффектов и износа")
{
    checkTarget();
    return Register( weapon_ave_worn(target) );
}

NMI_GET( ObjectWrapper, sharp_now, "оружие с флагом sharp, еще не затупленное износом")
{
    checkTarget();
    return Register( weapon_sharp_now(target) );
}

NMI_INVOKE( ObjectWrapper, armorColumn, "(column): что дает сейчас колонка брони 0-3 с учетом износа")
{
    checkTarget( );
    int column = args2number( args );

    if (column < 0 || column > 3)
        throw Scripting::Exception("Armor column out of range");

    return Register( armor_worn_value( target, column ) );
}

NMI_GET( ObjectWrapper, attack_name, "англ название типа атаки оружия (таблица в коде attack_table)")
{
    checkTarget();
    return target->item_type == ITEM_WEAPON ? attack_table[get_weapon_attack(target)].name : "";
}

NMI_GET( ObjectWrapper, attack_noun, "русск название типа атаки оружия (таблица в коде attack_table)")
{
    checkTarget();
    return target->item_type == ITEM_WEAPON ? attack_table[get_weapon_attack(target)].noun : "";
}

NMI_GET( ObjectWrapper, attack_noun_en, "англ название типа атаки оружия (config/fight/attack_nouns.json)")
{
    checkTarget();
    return target->item_type == ITEM_WEAPON ? ::attack_noun_en(get_weapon_attack(target)) : DLString::emptyString;
}

NMI_GET( ObjectWrapper, attack_noun_ua, "укр название типа атаки оружия (config/fight/attack_nouns.json)")
{
    checkTarget();
    return target->item_type == ITEM_WEAPON ? ::attack_noun_ua(get_weapon_attack(target)) : DLString::emptyString;
}

NMI_GET( ObjectWrapper, attack_damage, "название типа повреждения оружия (таблица .tables.damage_table)")
{
    checkTarget();
    
    if (target->item_type != ITEM_WEAPON)
        return "";

    return damage_table.name(attack_table[get_weapon_attack(target)].damage);
}

NMI_GET( ObjectWrapper, attack_names, "список (List) имен всех ударов оружия (таблица .tables.weapon_flags): первый свой, дальше дополнительные удары его типа (fight/weapon_names) в том порядке, в каком их открывает владение оружием; пустой для не-оружия")
{
    checkTarget();
    return wrap_attacks( target->item_type == ITEM_WEAPON ? get_weapon_attacks(target) : std::vector<int>() );
}

NMI_INVOKE( ObjectWrapper, strikesAs, "(damtype[, ch[, skill]]): может ли оружие бить типом damtype (имя или номер из .tables.damage_table): своим ударом или ударом, который открыло владение оружием ch (без ch -- того, кто несет оружие); skill -- имя умения из fight/weapon_strokes: ответ для удара этим умением, с его правилом о двуручном оружии (умение не из списка бьет только своим ударом)")
{
    checkTarget();
    int dam = argnum2flag(args, 1, damage_table);
    Character *ch = args.size() > 1 ? argnum2character(args, 2) : target->getCarrier();
    DLString skill = args.size() > 2 ? argnum2string(args, 3) : DLString::emptyString;

    return Register( weapon_strikes_as(target, dam, ch, skill) );
}

NMI_INVOKE( ObjectWrapper, strikeBar, "(damtype[, skill]): сколько процентов владения оружием открывает удар типом damtype (имя или номер из .tables.damage_table): 0 для своего удара, null если оружие так не бьет ни при каком владении; skill -- имя умения из fight/weapon_strokes: ответ для удара этим умением, как в strikesAs")
{
    checkTarget();
    int dam = argnum2flag(args, 1, damage_table);
    DLString skill = args.size() > 1 ? argnum2string(args, 2) : DLString::emptyString;
    int bar = weapon_strike_bar(target, dam, skill);

    return bar < 0 ? Register() : Register( bar );
}

NMI_INVOKE( ObjectWrapper, canStab, "(ch, skill): пройдет ли оружие в руках ch проверку умения skill, которое бьет в спину (backstab, circle): бьет уколом для этого умения (см. strikesAs) или это кинжал, кроме кинжалов, чей тип знает удары, но не укол (кукри)")
{
    checkTarget();
    Character *ch = argnum2character(args, 1);
    DLString skill = argnum2string(args, 2);

    return Register( weapon_stabs(target, ch, skill) );
}

NMI_INVOKE( ObjectWrapper, weaponSkill, "(ch): имя умения, которым ch владеет этим оружием: умение вида оружия, а копьем для конного тарана (fight/joust) Рыцарь владеет лучшим из умений spear и lance; пустая строка для не-оружия")
{
    checkTarget();
    Character *ch = argnum2character(args, 1);

    if (target->item_type != ITEM_WEAPON)
        return Register( DLString::emptyString );

    return Register( skillManager->find( get_weapon_sn( target, ch ) )->getName( ) );
}

#define SETGETVALUE(x) \
    NMI_GET( ObjectWrapper, value##x, "поле value"#x", смысл зависит от типа предмета") { \
        checkTarget( ); \
        return Register( target->value##x() ); \
    } \
    NMI_SET( ObjectWrapper, value##x, "поле value"#x", смысл зависит от типа предмета") { \
        checkTarget( ); \
        target->value##x(arg.toNumber()); \
    }
        
SETGETVALUE(0)
SETGETVALUE(1)
SETGETVALUE(2)
SETGETVALUE(3)
SETGETVALUE(4)

#define GETWRAP(x, h) NMI_GET(ObjectWrapper, x, h) { \
    checkTarget(); \
    return WrapperManager::getThis( )->getWrapper(target->x); \
}

GETWRAP( pIndexData, "прототип предмета" )
GETWRAP( next, "указывает на следующий предмет в глобальном списке .object_list" )
GETWRAP( next_content, "указывает на следующий предмет в том же контейнере или инвентаре" )
GETWRAP( contains, "указывает на первый предмет, содержащийся внутри этого" )
GETWRAP( in_obj, "внутри какого предмета находится этот, или null" )
GETWRAP( carried_by, "персонаж, несущий предмет в инвентаре-экипировке, или null" )
GETWRAP( in_room, "комната, на полу которой лежит предмет, или null" )

/*
 * Methods
 */
NMI_INVOKE( ObjectWrapper, getCarrier, "(): персонаж, который несет предмет с учетом вложенности, или null")
{
    checkTarget();
    Character *ch = target->getCarrier();

    if (ch)
        return WrapperManager::getThis( )->getWrapper(ch); 
    else
        return Register();
}
NMI_INVOKE( ObjectWrapper, getRoom, "(): комната, в которой находится предмет с учетом вложенности, или null")
{
    checkTarget();
    Room *r = target->getRoom();

    if (r) 
        return WrapperManager::getThis( )->getWrapper(r); 
    else
        return Register();
}

void obj_from_anywhere( ::Object *obj )
{
    if (obj->in_room)
        obj_from_room( obj );
    else if (obj->carried_by)
        obj_from_char( obj );
    else if (obj->in_obj)
        obj_from_obj( obj );
}

NMI_INVOKE( ObjectWrapper, obj_from_char , "(): deprecated")
{
    return Register( );
}

NMI_INVOKE( ObjectWrapper, obj_to_char , "(ch): дать предмет в руки персонажу ch")
{
    CharacterWrapper *chWrap;
    
    checkTarget();
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
    
    chWrap = wrapper_cast<CharacterWrapper>(args.front( ));
    
    obj_from_anywhere( target );
    ::obj_to_char( target, chWrap->getTarget( ) );
    return wrap(target);
}

NMI_INVOKE( ObjectWrapper, obj_from_room , "(): deprecated")
{
    return Register( );
}

NMI_INVOKE( ObjectWrapper, obj_to_room , "(room): положить предмет на пол в комнате room")
{
    RoomWrapper *roomWrap;
    
    checkTarget();
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
    
    roomWrap = wrapper_cast<RoomWrapper>(args.front( ));
    
    obj_from_anywhere( target );
    ::obj_to_room( target, roomWrap->getTarget( ) );
    return wrap(target);
}

NMI_GET( ObjectWrapper, hiding, "где спрятан предмет: sunk (на дне), buried (закопан) или пустая строка")
{
    checkTarget();
    return Register( target->getHiding( ) );
}

NMI_INVOKE( ObjectWrapper, sink , "(): утопить предмет, лежащий в комнате: на дно этой комнаты (hiding станет sunk) или в подводную комнату ниже")
{
    checkTarget();
    if (!target->in_room)
        throw Scripting::Exception("sink: object is not on the floor");

    ::obj_sink( target );
    return Register( );
}

NMI_INVOKE( ObjectWrapper, bury , "(): закопать предмет в комнате, где он лежит или куда попадет (hiding станет buried)")
{
    checkTarget();
    target->hide( "buried" );
    if (target->in_room && !IS_SET(target->extra_flags, ITEM_NOSAVEDROP))
        save_items( target->in_room );
    return Register( );
}

NMI_INVOKE( ObjectWrapper, unhide , "(): снова сделать видимым утонувший или закопанный предмет")
{
    checkTarget();
    target->unhide( );
    if (target->in_room && !IS_SET(target->extra_flags, ITEM_NOSAVEDROP))
        save_items( target->in_room );
    return Register( );
}

NMI_INVOKE( ObjectWrapper, obj_from_obj , "(): deprecated")
{
    return Register( );
}

NMI_INVOKE( ObjectWrapper, obj_to_obj , "(obj): положить предмет внутрь другого предмета obj")
{
    ObjectWrapper *objWrap;
    
    checkTarget();
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
    
    objWrap = wrapper_cast<ObjectWrapper>(args.front( ));
    
    obj_from_anywhere( target );
    ::obj_to_obj( target, objWrap->getTarget( ) );
    return wrap(target);
}

NMI_INVOKE( ObjectWrapper, extract , "(): полностью уничтожить предмет")
{
    Register thiz( self );
    bool count = true;
    
    checkTarget();
    
    if (!args.empty())
        count = args.front().toNumber();
    
    ::extract_obj_1( target, count );
    return Register();
}

NMI_INVOKE( ObjectWrapper, handoffStamp, "(ch): mark the item as let go of by player ch, as drop and put do, for the mule check and the transfer ledger; mobs are ignored")
{
    checkTarget();
    Character *ch = argnum2character(args, 1);
    oprog_handoff_stamp( target, ch );
    return Register();
}

NMI_INVOKE( ObjectWrapper, handoffClear, "(): forget the item's let-go mark (and its contents'), for an item that reached someone without a get")
{
    checkTarget();
    oprog_handoff_clear( target );
    return Register();
}

NMI_INVOKE( ObjectWrapper, get_extra_descr , "(key): найти экстра-описание с ключевым словом key")
{
    checkTarget();
    DLString key = args2string(args);    
    ExtraDescription *ed;

    ed = target->extraDescriptions.findUnstrict(key);
    if (ed)
        return ed->description.get(LANG_DEFAULT);

    ed = target->pIndexData->extraDescriptions.findUnstrict(key);
    if (ed)
        return ed->description.get(LANG_DEFAULT);

    return Register();
}

NMI_INVOKE( ObjectWrapper, set_extra_descr , "(key, text[, lang]): установить экстра-описание text по ключевому слову key на языке lang (0=en, 1=ru, 2=ua; по умолчанию ru). Повторные вызовы с одним keyword дополняют разные языковые слоты одного экстра-описания.")
{
    checkTarget();
    DLString keyword = argnum2string(args, 1);
    DLString description = argnum2string(args, 2);
    lang_t lang = LANG_DEFAULT;
    if (args.size() > 2)
        lang = argnum2lang(args, 3);

    target->addExtraDescr(keyword, description, lang);
    return Register( );
}

NMI_INVOKE( ObjectWrapper, wear, "(wearloc): надеть в указанную локацию тому, кто несет предмет" )
{
    Wearlocation *loc;
    
    checkTarget();
    
    DLString wearloc = args2string(args);
    if (!target->carried_by)
        throw Scripting::Exception("object not in inventory");
    if (target->wear_loc != wear_none)
        throw Scripting::Exception("object already worn");
    if (!( loc = wearlocationManager->findExisting(wearloc) ))
        throw Scripting::Exception("Unknown wearlocation: " + wearloc);

    loc->wear( target, F_WEAR_VERBOSE | F_WEAR_REPLACE );
    return Register( );
}

NMI_INVOKE( ObjectWrapper, equip, "(wearloc): надеть в указанную локацию тому, кто несет предмет, без проверок и сообщений" )
{
    Wearlocation *loc;
    
    checkTarget( );
    
    if(args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
    if (!target->carried_by)
        throw Scripting::Exception("object not in inventory");
    if (target->wear_loc != wear_none)
        throw Scripting::Exception("object already equipped");
    if (!( loc = wearlocationManager->findExisting( args.front( ).toString( ) ) ))
        throw Scripting::Exception("unknown wearlocation");

    loc->equip( target );
    return Register( );
}

NMI_INVOKE( ObjectWrapper, unequip, "(): снимает предмет без проверок и сообщений, кладет в инвентарь тому, кто несет" )
{
    checkTarget( );
    
    if (target->wear_loc == wear_none || target->carried_by == NULL)
        throw Scripting::Exception("object already un-equipped");
    
    target->wear_loc->unequip( target );
    return Register( );
}

NMI_INVOKE( ObjectWrapper, remove, "([verbose]): снимает предмет, если возможно, и кладет в инвентарь тому, кто несет" )
{
    checkTarget( );
    
    if (target->wear_loc == wear_none || target->carried_by == NULL)
        throw Scripting::Exception("object already un-equipped");
    
    int flags = args.size() > 0 && args2number(args) ? F_WEAR_VERBOSE : 0;
    return target->wear_loc->remove(target, flags);
}

NMI_INVOKE( ObjectWrapper, pour_out, "(): вылить жидкость из контейнера, создав лужу" )
{
    checkTarget( );
    
    if (target->item_type != ITEM_DRINK_CON)
        throw Scripting::Exception("Item is not a drink container."); 

    pour_out(target);
    return Register( );
}


/*-----------------------------------------------------------------------*/

NMI_INVOKE( ObjectWrapper, isAffected, "(skill): находится ли предмет под воздействием аффекта с данным именем" )
{
    Skill *skill = args2skill(args);
    
    checkTarget( );

    if (skill)
        return target->isAffected( skill->getIndex( ) );
    else
        return false;
}

NMI_GET( ObjectWrapper, affected, "список (List) всех аффектов на предмете и прототипе (структура .Affect)" )
{
    checkTarget();
    RegList::Pointer rc(NEW);

    for (auto &paf: target->pIndexData->affected) 
        rc->push_back( AffectWrapper::wrap( *paf ) );
    
    for (auto &paf: target->affected) 
        rc->push_back( AffectWrapper::wrap( *paf ) );
        
    Scripting::Object *sobj = &Scripting::Object::manager->allocate();
    sobj->setHandler(rc);

    return Register( sobj );
}

NMI_INVOKE( ObjectWrapper, affectAdd, "(aff): повесить на предмет указанный аффект (.Affect)" )
{
    checkTarget( );
    AffectWrapper *aw;
    
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
    
    aw = wrapper_cast<AffectWrapper>( args.front( ) );
    affect_to_obj( target, &(aw->getTarget()) );

    return Register( );
}

NMI_INVOKE( ObjectWrapper, affectJoin, "(aff): усилить существующий аффект или повесить новый (.Affect)" )
{
    checkTarget( );
    AffectWrapper *aw;
    
    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );
    
    aw = wrapper_cast<AffectWrapper>( args.front( ) );
    affect_enhance( target, &(aw->getTarget()) );

    return Register( );
}

NMI_INVOKE( ObjectWrapper, affectStrip, "(skill[,verbose]): снять с предмета все аффекты от умения по имени skill, показав сообщение о спадании (verbose)" )
{
    checkTarget( );
    Skill *skill = argnum2skill(args, 1);
    bool verbose = args.size() > 1 ? argnum2boolean(args, 2) : false;

    affect_strip(target, skill->getIndex(), verbose);

    // An affect hung with type -1 (personal quest rewards, OLC, a typeless
    // .Affect()) reads as "none" in Fenia, so "none" strips those too.
    if (skill->getName() == "none")
        for (auto &paf: target->affected.clone())
            if ((int)paf->type < 0)
                affect_remove_obj(target, paf, verbose);

    return Register( );
}

NMI_INVOKE( ObjectWrapper, affectStripAll, "(): снять все аффекты" )
{
    checkTarget( );
    
    for (auto &paf: target->affected.clone())
        affect_remove_obj( target, paf );

    return Register( );
}

NMI_INVOKE( ObjectWrapper, affectReplace, "(.Affect): удалить все аффекты этого типа и повесить новый" )
{
    checkTarget( );
    AffectWrapper *aw;

    if (args.empty( ))
        throw Scripting::NotEnoughArgumentsException( );

    aw = wrapper_cast<AffectWrapper>( args.front( ) );        
    affect_strip(target, aw->getTarget().type);
    affect_to_obj( target, &(aw->getTarget()) );
    return Register( );
}


NMI_INVOKE( ObjectWrapper, random_obj_list, "([item_type]): случайный объект из списка, начинающегося с этого объекта. поиск ограничивается типом item_type, если задан")
{
    int itype = -1;
    ::Object *result = NULL;
    int cnt = 0;

    checkTarget( );

    if (!args.empty( )) 
        if (( itype = item_table.value( args2string( args ).c_str( ), true ) ) == NO_FLAG)
            throw Scripting::IllegalArgumentException( );

    for (::Object *obj = target; obj; obj = obj->next_content) 
        if (itype == -1 || obj->pIndexData->item_type == itype)
            if (number_range( 0, cnt++ ) == 0)
                result = obj;

    return wrap( result );
}

NMI_INVOKE(ObjectWrapper, hasWeaponFlag, "(flags): выставлен ли хотя бы один из флагов на оружии (таблица .tables.weapon_type2 или строка)")
{
    checkTarget( );
    if (target->item_type != ITEM_WEAPON)
        throw Scripting::Exception("Weapon flags queried on non-weapon");

    Register arg = argnum(args, 1);
    int flags;

    if (arg.type == Register::NUMBER) {
        flags = args2number(args);
    } else {
        DLString flagNames = args2string(args);
        flags = weapon_type2.bitstring(flagNames, true);
    }
    
    return Register(IS_WEAPON_STAT(target, flags) != 0);
}

NMI_GET(ObjectWrapper, props, "Map (структура) из свойств поведения, ключ - имя поведения")
{
    checkTarget();
    return JsonUtils::toRegister(target->props);
}

NMI_GET(ObjectWrapper, charged, "Map заряженной вещи (spell, level, charges, max, where, crumble): с экземпляра, иначе с прототипа; null если зарядов нет")
{
    checkTarget();
    const Json::Value *c = charged_props(target);
    if (!c)
        return Register();
    return JsonUtils::toRegister(*c);
}

NMI_INVOKE(ObjectWrapper, setCharges, "(n): записать число зарядов заряженной вещи на экземпляр")
{
    checkTarget();
    if (!charged_props(target))
        throw Scripting::Exception("Object is not charged");

    charged_own(target)["charges"] = args2number(args);
    return Register();
}

NMI_INVOKE(ObjectWrapper, property, "(name, defaultValue): свойство предмета с именем name или значение по умолчанию")
{
    checkTarget();
    DLString name = args2string(args);
    Register defaultValue = args.size() > 1 ? args.back() : Register();

    DLString jsonValue;
    if (JsonUtils::findValue(target->props, name, jsonValue))
        return jsonValue;

    return defaultValue;
}

NMI_INVOKE(ObjectWrapper, setProperty, "(name,value): установить значение property с данным именем на экземпляре")
{
    checkTarget();
    DLString propName = argnum2string(args, 1);
    DLString propValue = argnum2string(args, 2);
    target->setProperty(propName, propValue);
    return Register();
}

NMI_INVOKE(ObjectWrapper, trigger, "(trigName, trigArgs...): вызвать триггер у предмета или прототипа")
{
    checkTarget();

    // Get trig name such as "Death" or "Get", and trig arguments (all but first one)
    DLString trigName = argnum2string(args, 1);
    RegisterList trigArgs = args;
    trigArgs.pop_front();

    // "Get" triggers get special handling as there are item-type specific things to do,
    // plus affect progs and behavior progs.
    if (trigName == "Get") {
        if (!target->carried_by)
            throw Scripting::Exception("Call obj_to_char before invoking onGet triggers");
        return oprog_get(target, target->carried_by); 
    }

    // "Give" is a hand-over between two characters: area quests, behaviors and
    // both sides' Fenia triggers all get a say, and any of them can take the item
    // back, so it has to run the same chain the 'give' command does.
    if (trigName == "Give") {
        Character *giver = argnum2character(trigArgs, 2);
        Character *receiver = argnum2character(trigArgs, 3);

        if (target->carried_by != receiver)
            throw Scripting::Exception("Call obj_to_char before invoking onGive triggers");

        return omprog_give(target, giver, receiver);
    }

    // Handle "Drop" trigger here until we figure out how to unify all calls.
    if (trigName == "Drop") {
        if (!target->in_room)
            throw Scripting::Exception("Call obj_to_room before invoking onDrop triggers");

        Character *ch = argnum2character(trigArgs, 2);
        return oprog_drop(target, ch);
    }

    // "Eat" runs the 'eat' chain: the Eat behavior, then instance and proto
    // triggers. True keeps the object.
    if (trigName == "Eat") {
        Character *ch = argnum2character(trigArgs, 1);
        return oprog_eat(target, ch);
    }

    // Get obj index data wrapper.
    WrapperBase *proto = get_wrapper(target->pIndexData->wrapper);

    // Helper function will invoke onDeath, postDeath triggers on item and proto.
    Register result(false);
    fenia_trigger(result, trigName, trigArgs, this, proto);
    return result;
}

NMI_INVOKE( ObjectWrapper, getKeyword, "(lang): ключевые слова предмета на языке lang (0=en,1=ru,2=ua), с откатом на прототип" )
{
    checkTarget( );
    return Register( target->getKeyword( argnum2lang( args, 1 ) ) );
}

NMI_INVOKE( ObjectWrapper, setKeyword, "(text, lang): установить ключевые слова предмета только для языка lang (0=en,1=ru,2=ua)" )
{
    checkTarget( );
    DLString text = argnum2string( args, 1 );
    target->setKeyword( text, argnum2lang( args, 2 ) );
    return Register( );
}

NMI_INVOKE( ObjectWrapper, morph, "(vnum): заменить предмет в инвентаре на новый vnum, перенеся его собственные имена, описания, экстры, материал, флаги, состояние, уровень, владельца, аффекты и questTier; надетый остается надетым. Fenia-поля, Id, таймер и прочие properties не переносятся; непустой контейнер не превращается. Старый предмет уничтожается, возвращает новый" )
{
    checkTarget( );
    int vnum = argnum2number( args, 1 );
    if (vnum <= 0)
        throw Scripting::Exception( "morph: vnum must be positive" );

    OBJ_INDEX_DATA *pIndex = get_obj_index( vnum );
    if (!pIndex)
        throw Scripting::Exception( "morph: no such object vnum" );

    Character *ch = target->carried_by;
    if (!ch)
        throw Scripting::Exception( "morph: object not in inventory" );
    if (target->contains)
        throw Scripting::Exception( "morph: container not empty" );

    // The caller's register keeps this wrapper alive past extract_obj.
    Register thiz( self );

    ::Object *old = target;
    ::Object *obj = create_object( pIndex, 0 );
    obj_to_char( obj, ch );

    obj->setOwner( old->getOwner( ) );

    // Copy only what the old object holds itself: the getters fall back to its
    // prototype, and a template there must not overwrite the new object's own text.
    for (int l = LANG_MIN; l < LANG_MAX; l++) {
        lang_t lang = (lang_t)l;

        if (!old->getRealShortDescr( lang ).empty( ))
            obj->setShortDescr( old->getRealShortDescr( lang ), lang );

        if (!old->getRealDescription( lang ).empty( ))
            obj->setDescription( old->getRealDescription( lang ), lang );
    }

    if (!old->getRealKeyword( ).empty( ))
        obj->setKeyword( old->getRealKeyword( ) );

    if (!old->getRealMaterial( ).empty( ))
        obj->setMaterial( old->getRealMaterial( ) );

    obj->extra_flags = old->extra_flags;
    obj->condition = old->condition;
    obj->level = old->level;

    for (auto &paf: old->affected)
        affect_to_obj( obj, paf );

    for (auto &ed: old->extraDescriptions)
        for (int l = LANG_MIN; l < LANG_MAX; l++) {
            lang_t lang = (lang_t)l;

            if (!ed->description.get( lang ).empty( ))
                obj->addExtraDescr( ed->keyword, ed->description.get( lang ), lang );
        }

    // Hero items rescale their affects from this tier on equip.
    if (!old->getProperty( "questTier" ).empty( ))
        obj->setProperty( "questTier", old->getProperty( "questTier" ) );

    if (old->wear_loc != wear_none) {
        Wearlocation *loc = &*old->wear_loc;
        loc->unequip( old );
        loc->equip( obj );
    }

    extract_obj( old );
    return wrap( obj );
}

NMI_INVOKE(ObjectWrapper, clone, "(): создать полную копию этого объекта")
{
    checkTarget();
    ::Object *cloned = create_object(target->pIndexData, 0);
    clone_object(target, cloned);
    return wrap(cloned);
}

NMI_INVOKE( ObjectWrapper, get_obj_content_vnum, "(vnum): поиск объекта внутри этого по внуму" )
{
    checkTarget( );

    int vnum = args2number( args );

    for (::Object *obj = target->contains; obj; obj = obj->next_content)
        if (obj->pIndexData->vnum == vnum)
            return wrap( obj );

    return Register( );
}

NMI_INVOKE( ObjectWrapper, list_obj_content_vnum, "(vnum): поиск списка (List) объектов внутри этого по внуму" )
{
    checkTarget( );
    RegList::Pointer rc(NEW);

    int vnum = args2number( args );

    for (::Object *obj = target->contains; obj; obj = obj->next_content)
        if (obj->pIndexData->vnum == vnum)
            rc->push_back( WrapperManager::getThis( )->getWrapper( obj ) );

    Scripting::Object *sobj = &Scripting::Object::manager->allocate( );
    sobj->setHandler( rc );

    return Register( sobj );
}

NMI_INVOKE( ObjectWrapper, get_owner_here, "(): вернуть персонажа-владельца в той же комнате" )
{
    checkTarget();
    
    if (target->getOwner().empty())
        return Register();
    
    for (Character *rch = target->getRoom()->people; rch; rch = rch->next_in_room)
        if (target->hasOwner(rch))
            return wrap(rch);

    return Register();    
}

NMI_INVOKE( ObjectWrapper, keyLockRoom, "(ch): комната с дверью или экстра-выходом, которые отпирает этот ключ (видимая для ch), или null" )
{
    checkTarget();
    Character *ch = argnum2character(args, 1);
    int keyVnum = target->pIndexData->vnum;

    // Same search order as Keyhole::locate: doors, then extra exits. Containers
    // and portals are found from Fenia, where the object list is reachable.
    for (auto &room: roomInstances) {
        if (!ch->can_see( room ))
            continue;

        // Hidden doors stay hidden: filter per exit, as Keyhole::locate does.
        for (int d = 0; d < DIR_SOMEWHERE; d++)
            if (room->exit[d] && room->exit[d]->key == keyVnum)
                if (!room->exit[d]->u1.to_room || ch->can_see( room->exit[d] ))
                    return wrap(room);

        for (auto &ex: room->extra_exits)
            if (ex->key == keyVnum && ch->can_see( ex ))
                return wrap(room);
    }

    return Register();
}

NMI_INVOKE( ObjectWrapper, hasBehavior, "(bhvName): true если среди поведений предмета есть указанное" )
{
    checkTarget();
    DLString bhvName = args2string(args);

    Behavior *bhv = behaviorManager->findExisting(bhvName);
    if (!bhv)
        throw Scripting::Exception("Behavior " + bhvName + " doesnt exist");

    return Register(target->pIndexData->behaviors.isSet(bhv->getIndex()));
}

NMI_GET( ObjectWrapper, items, "список (List) всех предметов внутри этого" )
{
    checkTarget();
    RegList::Pointer rc(NEW);

    for (::Object *obj = target->contains; obj; obj = obj->next_content)
        rc->push_back( WrapperManager::getThis( )->getWrapper( obj ) );
    
    Scripting::Object *sobj = &Scripting::Object::manager->allocate( );
    sobj->setHandler( rc );

    return Register( sobj );
}

NMI_INVOKE( ObjectWrapper, api, "(): печатает этот API" )
{
    ostringstream buf;
    Scripting::traitsAPI<ObjectWrapper>( buf );
    return Register( buf.str( ) );
}

NMI_INVOKE( ObjectWrapper, rtapi, "(): печатает все поля и методы, установленные в runtime" )
{
    ostringstream buf;
    traitsAPI( buf );
    return Register( buf.str( ) );
}

NMI_INVOKE( ObjectWrapper, clear, "(): очистка всех runtime полей" )
{
    guts.clear( );
    self->changed();
    return Register( );
}

