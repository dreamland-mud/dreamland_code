/* $Id: onehit.h,v 1.1.2.4 2010/01/01 15:48:15 rufina Exp $
 * 
 * ruffina, 2004
 */
#ifndef __ONEHIT_H__
#define __ONEHIT_H__

#include "damage.h"

class Skill;
class Object;

class OneHit: public virtual Damage {
public:
    OneHit( Character *ch, Character *victim );
    
    void hit( );

    /** The next hit( ) skips the to-hit roll and lands. hit( ) clears it on
     *  entry, so a blow struck from inside that hit rolls as usual. A static
     *  keeps the class layout that groups and cards subclass. */
    static bool landNext;

    virtual bool wakesSleepingVictim( ) const { return false; }

    virtual void init( ) = 0;
    virtual bool canHit( );
    bool checkShadow();

    bool diceroll( );
    void miss( );

    virtual void calcTHAC0( );
    void thacBase( );
    void thacApplyHitroll( );
    void thacApplySkill( );

    virtual void calcArmorClass( );
    void acBase( );
    void acApplyArmorUse( );
    void acApplyBlindFighting( );
    void acApplyPosition( );

    /** Armor model: accuracy against evasion, replaces thac0 against armor class. */
    void calcAccuracy( );
    void calcEvasion( );
    bool rollToHit( );
    virtual double hitrollEff( ) const;

    virtual void calcDamage( );
    /** calcDamage for a blow struck with this weapon (null: none). */
    void calcDamageWith( Object *weapon );
    void damNormalize( );
    void damApplyPosition( );
    void damApplyStance( );
    void damApplyDamroll( );
    void damApplyAttitude( );
    
    /** protectAll for a blow struck with this weapon. A dagger the Fenia trigger
     *  onPierceShields vouches for goes past the victim's shields, not its armor. */
    void protectBlow( Object *weapon );
    void protectShadowShroud( );
    virtual void priorDamageEffects( );
    virtual void postDamageEffects( );

private:
    virtual void msgOutput( Character *, const char * );
    void msgEchoNoSpam( Character *, const char *, int, bool );
protected:
    void msgWeaponChar( const char * );
    void msgWeaponVict( const char * );
    void msgWeaponRoom( const char * );

    void msgFightChar( const char * );
    void msgFightVict( const char * );
    void msgFightRoom( const char * );

protected:
    int skill;
    int thac0;
    int victim_ac;
    double accuracy;
    double evasion;
    int orig_dam;
    // The to-hit roll was a natural 20 (or a lucky hobbit's natural 1).
    bool critical;
};

#endif
