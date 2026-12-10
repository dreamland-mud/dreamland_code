#include <jsoncpp/json/json.h>

#include "logstream.h"
#include "feniaskillaction.h"
#include "defaultspell.h"
#include "defaultaffecthandler.h"
#include "defaultskillcommand.h"

#include "feniamanager.h"
#include "wrapperbase.h"
#include "register-impl.h"
#include "idcontainer.h"
#include "schedulerwrapper.h"

#include "stringlist.h"
#include "configurable.h"
#include "skillmanager.h"
#include "character.h"
#include "core/object.h"
#include "room.h"
#include "fight_exception.h"
#include "fight.h"
#include "magic.h"
#include "act.h"
#include "dl_math.h"
#include "math_utils.h"

using namespace Scripting;
using namespace std;

// Level 1 and 110 dice pairs defined in spell/damage_tiers.json.
struct spell_damage_t
{
    int d1;
    int d110;

    void fromJson(const Json::Value &value)
    {
        d1 = d110 = 0;
        if (value.isArray() && value.size() == 2) {
            d1 = value[0].asInt();
            d110 = value[1].asInt();
            return;
        }
    }

    int valueAtLevel(int level) const
    {
        int minLevel = 1, maxLevel = MAX_LEVEL;
        int point = URANGE(minLevel, level, maxLevel);

        return linear_interpolation(
                point,
                minLevel, maxLevel, 
                d1, d110);
    }
};

json_vector<spell_damage_t> damage_tiers;
CONFIGURABLE_LOADED(spell, damage_tiers)
{
    damage_tiers.fromJson(value);
}

// Tiers are 1-based and the table is loaded from a config file, so a spell with
// no <tier> at all (XMLIntegerNoEmpty defaults to 0) and a truncated config file
// both have to be rejected before indexing. Returns 0 when there is no such tier.
static const spell_damage_t * find_damage_tier(int tier)
{
    if (tier < 1 || (unsigned int)tier > damage_tiers.size())
        return 0;

    return &damage_tiers[tier - 1];
}

// Output a comma-separated list of damage dices for the given tier.
DLString print_damage_tiers(int tier, int level_step)
{
    const spell_damage_t *damage = find_damage_tier(tier);
    if (!damage)
        return DLString::emptyString;

    StringList dices;

    for (int lev = 0; lev <= MAX_LEVEL; lev += level_step) {
        dices.push_back(
            fmt(0, "%2d", damage->valueAtLevel(lev))
        );
    }

    return dices.join(", ");
}

// Expected (mean) direct damage of a tier-N spell cast at the given level,
// matching FeniaSpellContext::calcDamage: dam = dice(level, valueAtLevel(level)).
// The mean of dice(N,S) is N*(S+1)/2. Returns 0 for a spell with no damage tier.
// The gear advisor's proc scorer uses this so a proc's combat value follows the
// spell's <tier> automatically -- retune a tier in the skill XML and the score
// tracks it, no hand-maintained value table to drift. COMBAT_PROC_SCORING.md.
double spell_tier_avg_damage(int tier, int level)
{
    const spell_damage_t *damage = find_damage_tier(tier);
    if (!damage)
        return 0.0;

    int d = damage->valueAtLevel(level);
    return level * (d + 1) / 2.0;
}

// The same, resolved from a spell name: find the skill, read its DefaultSpell
// tier, return the tier's expected damage at the given level. Returns 0 when the
// name is not a spell or the spell declares no damage tier (an effect/buff/heal),
// which tells the caller to fall back to an explicit override value instead.
double spell_proc_tier_value(const DLString &spellName, int level)
{
    Skill *sk = skillManager->findExisting(spellName);
    if (sk == 0)
        return 0.0;

    DefaultSpell *sp = dynamic_cast<DefaultSpell *>(sk->getSpell().getPointer());
    if (sp == 0)
        return 0.0;

    return spell_tier_avg_damage(sp->tier, level);
}

void FeniaSkillActionHelper::linkWrapper(Spell *spell)
{
    if (!FeniaManager::wrapperManager) {
        LogStream::sendError() << "No Fenia manager when linking spell wrapper for " << spell->getSkill()->getName() << endl;
        return;
    }

    FeniaManager::wrapperManager->linkWrapper(spell);
    if (spell->wrapper)
        LogStream::sendNotice() << "Fenia spell: linked wrapper for " << spell->getSkill()->getName() << endl;
}

void FeniaSkillActionHelper::extractWrapper(Spell *spell) 
{
    if (!spell->wrapper)
        return;
        
    if (!FeniaManager::wrapperManager) {
        LogStream::sendError() << "No Fenia manager when extracting spell wrapper for " << spell->getSkill()->getName() << endl;
        return;
    }

    spell->extractWrapper(false);
}

void FeniaSkillActionHelper::linkWrapper(AffectHandler *ah) 
{
    if (!FeniaManager::wrapperManager) {
        LogStream::sendError() << "No Fenia manager when linking affect handler wrapper for " << ah->getSkill()->getName() << endl;
        return;
    }

    FeniaManager::wrapperManager->linkWrapper(ah);
    if (ah->wrapper)
        LogStream::sendNotice() << "Fenia affect handler: linked wrapper for " << ah->getSkill()->getName() << endl;
}

void FeniaSkillActionHelper::extractWrapper(AffectHandler *ah) 
{
    if (!ah->wrapper)
        return;
        
    if (!FeniaManager::wrapperManager) {
        LogStream::sendError() << "No Fenia manager when extracting affect handler wrapper for " << ah->getSkill()->getName() << endl;
        return;
    }

    ah->extractWrapper(false);
}

void FeniaSkillActionHelper::linkWrapper(SkillCommand *cmd) 
{
    if (!FeniaManager::wrapperManager) {
        LogStream::sendError() << "No Fenia manager when linking skill command wrapper for " << cmd->getSkill()->getName() << endl;
        return;
    }

    FeniaManager::wrapperManager->linkWrapper(cmd);
    if (cmd->wrapper)
        LogStream::sendNotice() << "Fenia skill command: linked wrapper for " << cmd->getSkill()->getName() << endl;
}

void FeniaSkillActionHelper::extractWrapper(SkillCommand *cmd) 
{
    if (!cmd->wrapper)
        return;
        
    if (!FeniaManager::wrapperManager) {
        LogStream::sendError() << "No Fenia manager when extracting skill command wrapper for " << cmd->getSkill()->getName() << endl;
        return;
    }

    cmd->extractWrapper(false);
}

bool FeniaSkillActionHelper::executeSpellRun(DefaultSpell *spell, Character *ch, SpellTarget::Pointer &spellTarget, int level) 
{
    bool rcIgnored;
    Scripting::Register ctx = createContext(spell, ch, spellTarget, level);
    SavesSpellScope savesScope(spell, ch);
    // Figure out applicable runXXX method and call it, if defined on the spell wrapper.
    return executeMethod(spell, "run" + getMethodSuffix(spellTarget), ctx, rcIgnored);
}

bool FeniaSkillActionHelper::executeSpellPreRun(DefaultSpell *spell, Character *ch, SpellTarget::Pointer &spellTarget, int level, bool &rc)
{
    Scripting::Register ctx = createContext(spell, ch, spellTarget, level);
    // Figure out applicable preRunXXX method and call it, if defined on the spell wrapper.
    return executeMethod(spell, "preRun" + getMethodSuffix(spellTarget), ctx, rc);
}

bool FeniaSkillActionHelper::executeCommandPreRun(DefaultSkillCommand *cmd, Character *ch, const CommandTarget &target, bool &rc)
{
    return executeMethod(cmd, "preRun", createContext(cmd, ch, target), rc);
}

bool FeniaSkillActionHelper::executeSpellApply(DefaultSpell *spell, Character *ch, ::Pointer<SpellTarget> &spellTarget, int level, bool &rc)
{
    Scripting::Register ctx = createContext(spell, ch, spellTarget, level);
    SavesSpellScope savesScope(spell, ch);
    // Figure out applicable applyXXX method and call it, if defined on the spell wrapper.
    return executeMethod(spell, "apply" + getMethodSuffix(spellTarget), ctx, rc);
}

bool FeniaSkillActionHelper::executeCommandRun(DefaultSkillCommand *cmd, Character *ch, const CommandTarget &target)
{
    bool rcIgnored;
    return executeMethod(cmd, "run", createContext(cmd, ch, target), rcIgnored);
}

bool FeniaSkillActionHelper::executeCommandApply(DefaultSkillCommand *cmd, Character *ch, Character *victim, int level, bool &rc)
{
    Scripting::Register ctx =  createContext(cmd, ch, victim, level);
    // A defense that kills the attacker (kaeshi, iaido) must end his blow:
    // every C++ caller of a Fenia command apply expects VictimDeathException.
    return executeMethod(cmd, "apply", ctx, rc, true);
}

bool FeniaSkillActionHelper::executeMethod(WrapperTarget *wtarget, const DLString &methodName, Scripting::Register ctx, bool &rc, bool propagateDeath)
{
    // Find method defined on the wrapper.
    WrapperBase *wrapper = wtarget->getWrapper();
    if (!wrapper)
        return false;

    IdRef methodId(methodName);
    Register method;
    if (!wrapper->triggerFunction(methodId, method))
        return false;

    // Invoke the function with the provided context, save its return value for further use.
    try {
        Register returnValue = method.toFunction()->invoke(ctx, RegisterList());
        if (returnValue.type != Register::NONE)
            rc = returnValue.toBoolean();

    } catch (const CustomException &ce) {
        // Propagate exception further on victim's death.
        if (ce.message == "victim is dead" || ce.message == "caster is dead")
            throw VictimDeathException();        

    } catch (const VictimDeathException &e) {
        // A native death (damage_nocatch, skill_one_hit) unwinding through the script.
        if (propagateDeath)
            throw;

        FeniaManager::getThis()->croak(0, methodId, e);

    } catch (const ::Exception &e) {
        // On error, complain to the logs and to all immortals in the game.
        FeniaManager::getThis()->croak(0, methodId, e);
    }

    return true;
}

Scripting::Register FeniaSkillActionHelper::createContext(DefaultSpell *spell, Character *ch, ::Pointer<SpellTarget> &spellTarget, int level) 
{
    FeniaSpellContext::Pointer ctx(NEW);
    Scripting::Object *obj = &Scripting::Object::manager->allocate();
    obj->setHandler(ctx);

    ctx->name = spell->getSkill()->getName();
    ctx->spell = Register(spell->wrapper);
    ctx->ch = FeniaManager::wrapperManager->getWrapper(ch);
    ctx->level = level;
    ctx->tier = spell->tier;
    ctx->damPercent = spellTarget->damPercent;
    ctx->state = Register::handler<IdContainer>();
    
    switch (spellTarget->type) {
    case SpellTarget::NONE:
        ctx->arg = spellTarget->arg;
        break;
    case SpellTarget::CHAR:
        ctx->vict = FeniaManager::wrapperManager->getWrapper(spellTarget->victim);
        break;
    case SpellTarget::OBJECT:
        ctx->obj = FeniaManager::wrapperManager->getWrapper(spellTarget->obj);
        break;
    case SpellTarget::ROOM:
        ctx->room = FeniaManager::wrapperManager->getWrapper(spellTarget->room);
        break;        
    case SpellTarget::EXIT:
        ctx->room = FeniaManager::wrapperManager->getWrapper(spellTarget->room);
        ctx->door = spellTarget->argdoor;
        ctx->extraExit = spellTarget->extraExit;
        ctx->doorOrExtraExit = spellTarget->doorOrExtraExit;
        break;
    default:
        break;
    }

    ctx->calcDamage();

    return Register(ctx->getSelf());    
}

Scripting::Register FeniaSkillActionHelper::createContext(DefaultSkillCommand *cmd, Character *ch, const CommandTarget &target) 
{
    FeniaCommandContext::Pointer ctx(NEW);
    Scripting::Object *obj = &Scripting::Object::manager->allocate();
    obj->setHandler(ctx);

    ctx->name = cmd->getSkill()->getName();
    ctx->command = Register(cmd->wrapper);
    ctx->ch = FeniaManager::wrapperManager->getWrapper(ch);
    ctx->state = Register::handler<IdContainer>();
    ctx->argAll = target.argAll;
    ctx->argOne = target.argOne;
    ctx->argTwo = target.argTwo;
    ctx->dam = 0;
    ctx->door = target.door;
    ctx->extraExit = target.extraExit;
    ctx->doorOrExtraExit = target.doorOrExtraExit;

    if (target.obj)
        ctx->obj = FeniaManager::wrapperManager->getWrapper(target.obj);
    
    if (target.vict)
        ctx->vict = FeniaManager::wrapperManager->getWrapper(target.vict);

    return Register(ctx->getSelf());        
}

Scripting::Register FeniaSkillActionHelper::createContext(DefaultSkillCommand *cmd, Character *ch, Character *victim, int level)
{
    FeniaCommandContext::Pointer ctx(NEW);
    Scripting::Object *obj = &Scripting::Object::manager->allocate();
    obj->setHandler(ctx);

    ctx->name = cmd->getSkill()->getName();
    ctx->command = Register(cmd->wrapper);
    ctx->ch = FeniaManager::wrapperManager->getWrapper(ch);
    ctx->level = level;

    if (victim)
        ctx->vict = FeniaManager::wrapperManager->getWrapper(victim);

    return Register(ctx->getSelf());        
}

bool FeniaSkillActionHelper::spellHasTrigger(Spell *spell, const DLString &trigName) 
{
    WrapperBase *wrapper = spell->getWrapper();
    if (wrapper) {
        IdRef methodId(trigName);
        Register method;
        return wrapper->triggerFunction(methodId, method);
    }

    return false;
}



DLString FeniaSkillActionHelper::getMethodSuffix(SpellTarget::Pointer &spellTarget) 
{
    switch (spellTarget->type) {
    case SpellTarget::NONE:   return "Arg";
    case SpellTarget::CHAR:   return "Vict";
    case SpellTarget::OBJECT: return "Obj";
    case SpellTarget::ROOM:   return "Room";
    default:                  return DLString::emptyString;
    }    
}

/*--------------------------------------------------------------------
 * FeniaSpellContext
 *-------------------------------------------------------------------*/

FeniaSpellContext::FeniaSpellContext() 
    : damPercent(100), dispelWorn(0)
{
}

FeniaSpellContext::~FeniaSpellContext() 
{
}

void FeniaSpellContext::setSelf(Scripting::Object *s) 
{
    self = s;
}

NMI_INIT(FeniaSpellContext, "контекст для вызова заклинания")

NMI_GET(FeniaSpellContext, spell, "прототип заклинания (.Spell())")
{
    return spell;
}

NMI_GET(FeniaSpellContext, ch, "персонаж, произносящий заклинание")
{
    return ch;
}

NMI_GET(FeniaSpellContext, arg, "строка, цель заклинания для runArg")
{
    return arg;
}

NMI_GET(FeniaSpellContext, obj, "предмет, цель заклинания для runObj")
{
    return obj;
}

NMI_GET(FeniaSpellContext, vict, "персонаж, цель заклинания для runVict - как синоним victim")
{
    return vict;
}

NMI_GET(FeniaSpellContext, victim, "персонаж, цель заклинания для runVict - как синоним vict")
{
    return vict;
}

NMI_GET(FeniaSpellContext, room, "комната, цель заклинания для runRoom")
{
    return room;
}

NMI_GET(FeniaSpellContext, level, "уровень заклинания")
{
    return Register(level);
}

NMI_SET(FeniaSpellContext, level, "уровень заклинания")
{
    level = arg.toNumber();
}

NMI_GET(FeniaSpellContext, dispelWorn, "how many affects held against checkDispel in this spell and wore down")
{
    return Register(dispelWorn);
}

NMI_GET(FeniaSpellContext, proc, "true, пока заклинание срабатывает как боевой эффект предмета (combatcast), а не произносится")
{
    return Register(spell_proc_cast( ));
}

NMI_GET(FeniaSpellContext, dam, "расчетные повреждения")
{
    return Register(dam);
}

NMI_SET(FeniaSpellContext, dam, "расчетные повреждения")
{
    dam = arg.toNumber();
}

NMI_GET(FeniaSpellContext, state, "структура для хранения временных переменных")
{
    return state;
}

NMI_GET(FeniaSpellContext, door, "номер выхода в аргументах")
{
    return Register(door);
}

NMI_GET(FeniaSpellContext, extraExit, "ключевые слова экстра-выхода в аргументах")
{
    return Register(extraExit);
}

NMI_GET(FeniaSpellContext, doorOrExtraExit, "название направления или ключевые слова экстра-выхода в аргументах")
{
    return Register(doorOrExtraExit);
}


void FeniaSpellContext::calcDamage()
{
    // Called unconditionally from createContext for every Fenia spell, and again
    // per victim from damageRoom, so most of these calls are for spells that
    // declare no damage tier at all. Those get a zero and have to set dam
    // themselves; a tier that is present but bogus is a data error worth a log.
    const spell_damage_t *damage = find_damage_tier(tier);
    if (!damage) {
        if (tier != 0)
            LogStream::sendError() << "Spell " << name << ": damage tier "
                                   << tier << " out of range" << endl;
        dam = 0;
        return;
    }

    int d = damage->valueAtLevel(level);
    dam = dice(level, d) * damPercent / 100;
}


NMI_INVOKE(FeniaSpellContext, start, "(func[, args...]): запустить в новом потоке функцию с аргументами")
{
    // First argument is a function to run asyncronously, all remaining optional args are function parameters.
    RegisterList::const_iterator ai = args.begin();
    if (ai == args.end())
        throw Scripting::NotEnoughArgumentsException();

    Register asyncFun = (*ai++);
    if (asyncFun.type != Register::FUNCTION)
        throw Scripting::Exception("First argument is not a function");
    
    RegisterList asyncArgs;
    asyncArgs.assign(ai, args.end( ));

    // Create and kick off new process. 
    FeniaProcess::Pointer process(NEW);
    process->args.assign(asyncArgs.begin(), asyncArgs.end());
    // Ensure that same context variables (ch, vict, skill) will be accessible from within the process function.
    process->thiz = Register(self);
    process->fun = asyncFun;
    process->name.setValue("Thread for spell '" + name + "'");

    Scripting::Object *obj = &Scripting::Object::manager->allocate();
    obj->setHandler(process);
    
    process->start();
    return Register();
}

/*--------------------------------------------------------------------
 * FeniaCommandContext
 *-------------------------------------------------------------------*/

FeniaCommandContext::FeniaCommandContext() 
{
    
}

FeniaCommandContext::~FeniaCommandContext() 
{
    
}

void FeniaCommandContext::setSelf(Scripting::Object *s) 
{
    self = s;    
}

NMI_INIT(FeniaCommandContext, "контекст для вызова команды умения")

NMI_GET(FeniaCommandContext, command, "прототип команды умения (.SkillCommand())")
{
    return command;
}

NMI_GET(FeniaCommandContext, ch, "персонаж, выполняющий команду")
{
    return ch;
}

NMI_GET(FeniaCommandContext, argAll, "аргумент команды целиком")
{
    return argAll;
}

NMI_GET(FeniaCommandContext, argOne, "первый аргумент команды")
{
    return argOne;
}

NMI_GET(FeniaCommandContext, argTwo, "второй аргумент команды")
{
    return argTwo;
}

NMI_GET(FeniaCommandContext, obj, "предмет, цель команды")
{
    return obj;
}

NMI_GET(FeniaCommandContext, vict, "персонаж, цель команды - как синоним victim")
{
    return vict;
}

NMI_GET(FeniaCommandContext, victim, "персонаж, цель команды - как синоним vict")
{
    return vict;
}

NMI_GET(FeniaCommandContext, state, "структура для хранения временных переменных")
{
    return state;
}

NMI_GET(FeniaCommandContext, level, "уровень, с которым вызвали apply")
{
    return Register(level);
}

NMI_GET(FeniaCommandContext, dam, "расчетные повреждения")
{
    return Register(dam);
}

NMI_SET(FeniaCommandContext, dam, "расчетные повреждения")
{
    dam = arg.toNumber();
}

NMI_GET(FeniaCommandContext, door, "номер выхода в аргументах")
{
    return Register(door);
}

NMI_GET(FeniaCommandContext, extraExit, "ключевые слова экстра-выхода в аргументах")
{
    return Register(extraExit);
}

NMI_GET(FeniaCommandContext, doorOrExtraExit, "название направления или ключевые слова экстра-выхода в аргументах")
{
    return Register(doorOrExtraExit);
}
