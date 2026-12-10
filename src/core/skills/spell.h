/* $Id$
 *
 * ruffina, 2004
 */
#ifndef        __SPELL_H__
#define        __SPELL_H__

#include <sstream>

#include "xmlpolymorphvariable.h"
#include "wrappertarget.h"
#include "dlstring.h"
#include "skillaction.h"

class Character;
class Object;
class Room;
class SpellTarget;
typedef ::Pointer<SpellTarget> SpellTargetPointer;
class Spell: public virtual SkillAction, public WrapperTarget, public virtual XMLPolymorphVariable {
public:
    typedef ::Pointer<Spell> Pointer;
    
    virtual ~Spell( );

    virtual long long getID() const = 0;
    
    virtual void run( Character *, SpellTargetPointer, int ) = 0;
    virtual void run( Character *, Character *, int, int ) = 0;
    virtual void run( Character *, ::Object *, int, int ) = 0;
    virtual void run( Character *, const DLString &, int, int ) = 0;
    virtual void run( Character *, Room *, int, int ) = 0;

    // Fired once the target is resolved but before anything is spent: lag, spoken
    // words, the violence flag, mana and the caster's skill improvement all come
    // later. Returning false aborts the cast at zero cost.
    // Default: nothing to object to, proceed.
    virtual bool preRun( Character *, SpellTargetPointer, int ) { return true; }

    virtual bool apply( Character *, SpellTargetPointer, int ) = 0;
    virtual bool apply( Character *ch, Character *victim, int level) = 0;
    virtual bool apply( Character *ch, ::Object *obj, int level) = 0;
    virtual bool apply( Character *ch, const DLString &, int level) = 0;
    virtual bool apply( Character *ch, Room *room, int level) = 0;

    virtual int getMaxRange( Character * ) const = 0;
    virtual bool spellbane( Character *, Character * ) const = 0;
    // Default: no third-party-buff block; DefaultSpell provides the real logic.
    virtual bool blockedByNobuff( Character *, Character * ) const { return false; }
    virtual void utter( Character *, Character *victim = 0 ) = 0;
    virtual int getSpellLevel( Character *, SpellTargetPointer & ) = 0;

    virtual int getBeats(Character *ch = 0) const = 0;
    virtual int getMana( ) const = 0;
    virtual int getTarget( ) const = 0;
    // True for a spell cast on the room itself (target 'room').
    virtual bool targetIsRoom( ) const { return false; }
    virtual int getSpellType( ) const = 0;
    virtual int getPosition() const = 0;
    virtual bool isCasted( ) const = 0;
    virtual bool isPrayer( Character * ) const = 0;
    virtual bool checkPosition( Character * ) const = 0;
    virtual bool properOrder( Character * ) const = 0;

    virtual SpellTargetPointer locateTargets( Character *, const DLString &, std::ostringstream & ) = 0;
    virtual SpellTargetPointer locateTargetObject( Character *, const DLString &, std::ostringstream & ) = 0;
};

#endif
