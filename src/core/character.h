/* $Id$
 *
 * ruffina, 2004
 */
/***************************************************************************
                          character.h  -  description
                             -------------------
    begin                : Thu Apr 26 2001
    copyright            : (C) 2001 by Igor S. Petrenko
    email                : nofate@europe.com
 ***************************************************************************/


#ifndef CHARACTER_H
#define CHARACTER_H

#include <sstream>
#include <utility>
#include <vector>
#include <stdarg.h>

#include "dlstring.h"
#include "multimessage.h"
#include "nounholder.h"

#include "core/fenia/wrappertarget.h"

#include "xmlvariablecontainer.h"
#include "xmlstring.h"
#include "xmlshort.h"
#include "xmlinteger.h"
#include "xmlenumeration.h"
#include "xmlflags.h"
#include "xmllonglong.h"
#include "xmlglobalbitvector.h"

#include "pcmemoryinterface.h"
#include "clanreference.h"
#include "profession.h"
#include "race.h"
#include "religion.h"
#include "affectlist.h"

class PCharacter;
class NPCharacter;
class Object;
class SchedulerTask;
class Descriptor;
typedef Pointer<SchedulerTask> SchedulerTaskPointer;
class SpellTarget;
typedef Pointer<SpellTarget> SpellTargetPointer;
class Room;
struct extra_exit_data;
struct exit_data;

enum {
    FMT_NONE     = 0,
    FMT_INVIS    = 1,
    FMT_DOPPEL   = 2,
    FMT_PRETITLE = 4,
};

struct PlayerConfig {
    PlayerConfig( );
    PlayerConfig( const PCharacter * );

    bool holy;
    bool color;
    // Legacy 'config lang' seed only; retire with the CONFIG_RUCOMMANDS bit.
    bool rucommands;
};


/**
 * @author Igor S. Petrenko
 */
class Character : public Grammar::NounHolder,
                  public virtual CharacterMemoryInterface, 
                  public XMLVariableContainer,
                  public WrapperTarget
{                
XML_OBJECT
public:
    typedef ::Pointer<Character> Pointer;

public:
    Character( );
    virtual ~Character( );
    
    // recycle
    virtual void extract( );
    virtual void init( );

    // gate to pc/npc info    
    virtual PCharacter *getPC( ) = 0;
    virtual NPCharacter *getNPC( ) = 0;
    virtual const PCharacter *getPC( ) const = 0;
    virtual const NPCharacter *getNPC( ) const = 0;
    virtual bool is_npc( ) const = 0;
    virtual PCharacter * getPlayer( );
    virtual NPCharacter * getMobile( );
    
    // set-get methods inherited from CharacterMemoryInterface

    virtual short getLevel( ) const ;
    virtual void setLevel( short ) ;

    virtual ReligionReference & getReligion( ) ;
    virtual void setReligion( const ReligionReference & );

    virtual int getAlignment( ) const;
    virtual void setAlignment( int );

    virtual int getEthos( ) const;
    virtual void setEthos( int );

    virtual RaceReference &getRace( ) ;
    virtual void setRace( const RaceReference & ) ;

    virtual ClanReference &getClan( ) ;
    virtual void setClan( const ClanReference & ) ;

    virtual ProfessionReference &getProfession( ) ;
    virtual void setProfession( const ProfessionReference & ) ;

    // various set-get methods 
    inline long long getID( ) const;
    void addRoundDamage( const Character *victim, int dam );
    void clearRoundDamage( );
    inline void setID( long long );
    
    inline bool isDead( ) const;
    inline void setDead( );

    const GlobalBitvector & getWearloc( );
    
    // size: the `size` field is a raw sum of race size and APPLY_SIZE mods (removal
    // must subtract exactly what was added), so it can leave the table; read it here.
    int getSize( ) const;

    // level
    short getRealLevel( ) const;
    virtual short getModifyLevel( ) const = 0;

    // name and sex formatting
    DLString sees( const Character *whomsee, char needcase = '1' ) const;
    DLString seeName( const Character *whomsee, char needcase = '1' ) const;

    // text output (implemented in descriptor)
    void send_to( const char * );
    void send_to( const DLString& );
    void send_to( ostringstream& );
    void vpecho( const char *, va_list );
    void pecho(const XMLMultiString &line);
    void pecho( const DLString &line );
    void pecho( const char *, ... );
    void pecho( int pos, const char *, ... );
    void recho( int, const char *, ... );
    void recho( const char *, ... );
    void recho( Character *, const char *, ... );
    void echo( int pos, int type, Character *vch, const char *f, ... );
    void vecho( int pos, int type, Character *, const char *, va_list );
    void vecho( int pos, int type, Character *, const char *, va_list, bool (needsOutput)(Character *));

    /* Trilinguality (Trello 2594, Phase 4): MultiMessage overloads that resolve
     * the format per recipient. Pure additions -- a MultiMessage never converts
     * to/from const char*, so no existing call changes meaning. RU/untranslated
     * renders byte-identical to the const char* path. */
    void pecho( const MultiMessage &f, ... );
    void pecho( int pos, const MultiMessage &f, ... );
    void recho( const MultiMessage &f, ... );
    void recho( int pos, const MultiMessage &f, ... );
    void recho( Character *vch, const MultiMessage &f, ... );
    void echo( int pos, int type, Character *vch, const MultiMessage &f, ... );
    void vecho( int pos, int type, Character *vch, const MultiMessage &f, va_list av );
    void vpecho( const MultiMessage &f, va_list av );
    void vecho( int pos, int type, Character *vch, const MultiMessage &f, va_list av, bool (needsOutput)(Character *) );

    // visibility of things 
    bool can_see( const Character *victim, bool ignoreDark = false ) const;
    bool can_see( const Object *obj ) const;
    bool can_hear( const Object *obj ) const;
    bool can_see( Room *pRoomIndex ) const;
    bool can_see( struct extra_exit_data *peexit ) const;
    bool can_see( struct exit_data *pexit ) const;
    bool can_sense( const Character * ) const;
    // Infravision, or a dead player's sight: dark rooms don't blind them.
    bool seesInDark( ) const;
    
    // object manipulations
    short getWearLevel( Object * );

    // trust and immortality 
    virtual bool isCoder( ) const = 0;
    virtual bool is_immortal( ) const = 0;
    
    // skills
    int getSkill( int );

    // stats
    virtual int getCurrStat( int ) = 0;
   
    // wait and daze state, fight delay time (implemented in fight_core)
    void setWaitViolence( int );
    void setWait( int );
    void setDaze( int );
    void setDazeViolence( int );
    time_t getLastFightDelay( ) const;
    void setLastFightTime( );
    void unsetLastFightTime( );
    time_t getLastFightTime( ) const;
    bool is_adrenalined( ) const;

    // misc
    virtual bool is_vampire( ) const = 0;
    virtual bool is_mirror( ) const = 0;
    const Character * getDoppel( const Character *looker = NULL ) const;
    Character * getDoppel( const Character *looker = NULL );
    bool canEnter( Room *room );
    bool isAffected( int ) const;
    void dismount( );
    
    // configuration
    virtual PlayerConfig getConfig( ) const = 0;

protected:
    XML_VARIABLE XMLLongLong ID;
    bool dead;
    XML_VARIABLE XMLShort level;
    XML_VARIABLE XMLClanReference clan;
    XML_VARIABLE XMLProfessionReference profession;
    XML_VARIABLE XMLShort sex;
    XML_VARIABLE XMLRaceReference race;
    XML_VARIABLE XMLReligionReference religion;
    time_t                        last_fight_time;

public:
    // public: cleared directly by the free function violence_update() in plug-ins/fight
    bool                          adrenaline_pending; // armed by setLastFightTime, fires one "calmed down" line when adrenaline decays
    int                           roundDamage; // total damage dealt this combat round; reset+summarized by violence_update for fightspam-OFF viewers
    std::vector<std::pair<long long, int> > roundDamageOn; // the same total split by victim ID: a room-wide attack must not read as one hit
    unsigned int                  roundImmune; // damtype bits (1 << dam_type) the victim was immune to this round, for the same summary
    time_t                        fight_start; // when the current fight began (set_fighting); a break shorter than FIGHT_DELAY_TIME is still the same fight
    time_t                        fight_end;   // when stop_fighting last cleared fighting
    int                           fightEmptyStreak; // consecutive fightspam-OFF empty rounds (no damage summary), for the "You're fighting! >>>" indicator
    bool extracted;
    // True while the corpse is being made: items leave the body and their
    // Remove triggers and wear-offs still run, but announce nothing.
    bool dying;
    Character*                         reply;
    Character*                         next;
    Character*                         prev;
    Character *                        next_in_room;
    Character *                        master;
    Character *                        leader;
    Character *                        doppel;
    Character *                        fighting;
    Character *                        last_fought;
    Descriptor *                desc;
    AffectList                  affected;
    // Runtime-only cache (never saved): skill types granted by worn items as
    // permanent affects, so isAffected sees them without materializing an entry
    // in `affected`. Rebuilt on every equip/unequip. Perma-affects engine #2758.
    GlobalBitvector             eqAffects;
    Object *                        carrying;
    Object *                        on;
    Room *                        in_room;
    Room *                        was_in_room;
    XML_VARIABLE                XMLEnumeration ethos;
    
    int                                timer;
    int                                wait;
    int                                daze;
    
    XML_VARIABLE XMLInteger                hit;
    XML_VARIABLE XMLInteger                max_hit;
    XML_VARIABLE XMLInteger                mana;
    XML_VARIABLE XMLInteger                max_mana;
    XML_VARIABLE XMLInteger                move;
    XML_VARIABLE XMLInteger                max_move;
    XML_VARIABLE XMLIntegerNoEmpty        gold;
    XML_VARIABLE XMLIntegerNoEmpty        silver;
    XML_VARIABLE XMLInteger                exp;
    
    // wizard stuff
    XML_VARIABLE XMLIntegerNoEmpty        invis_level;
    XML_VARIABLE XMLIntegerNoEmpty        incog_level;
    
    // text output
    XML_VARIABLE XMLString                prompt;
    XML_VARIABLE XMLString                batle_prompt;
    XML_VARIABLE XMLInteger                lines;  // for the pager

    XML_VARIABLE XMLFlags                act;
    XML_VARIABLE XMLFlags                comm;   
    XML_VARIABLE XMLFlags                add_comm;
    XML_VARIABLE XMLFlags                imm_flags;
    XML_VARIABLE XMLFlags                res_flags;
    XML_VARIABLE XMLFlags                vuln_flags;
    XML_VARIABLE XMLFlags                affected_by;
    XML_VARIABLE XMLFlags                detection;
    XML_VARIABLE XMLEnumeration        position;
    XML_VARIABLE XMLFlags posFlags;
    XML_VARIABLE XMLGlobalBitvector wearloc;

    int                        carry_weight;
    int                        carry_number;
    XML_VARIABLE XMLIntegerNoEmpty        saving_throw;
    XML_VARIABLE XMLInteger                alignment;
    XML_VARIABLE XMLIntegerNoEmpty        hitroll;
    XML_VARIABLE XMLIntegerNoEmpty        damroll;
    XML_VARIABLE XMLEnumerationArray    armor;
    XML_VARIABLE XMLIntegerNoEmpty   wimpy;
    int                        dam_type;
    int heal_gain;
    int mana_gain;

    // Bonus to wait state beats, in %%.
    int mod_beats;

    // Bonus to the mana cost of spells and prayers, in %%.
    int mod_mana_cost;

    // stats 
    XML_VARIABLE XMLEnumerationArray perm_stat;
    XML_VARIABLE XMLEnumerationArray mod_stat;

    // parts stuff 
    XMLFlags   form;
    XMLFlags        parts;
    int        size;
    DLString        material;
    
    // hunt data 
    int         endur;
    
    // mount data 
    bool        riding;        
    Character *        mount;

    // Ambushing target for rangers and vampires
    DLString ambushing;
    
    // traps
    int        death_ground_delay;
    Flags trap;
};

/*
 * inline set-get methods for protected fields
 */
inline long long Character::getID( ) const
{
    return ID.getValue( );
}
inline void Character::setID( long long id )
{
    ID = id;
}
inline bool Character::isDead( ) const
{
    return dead;
}
inline void Character::setDead( )
{
    dead = true;
}


/**
 * Global list of all characters
 */
extern Character * char_list;

/**
 * Global list of all nanny characters
 */
extern Character * newbie_list;

// Fenia/behavior 'Invisible' hook of an object; part of Character::can_see.
bool oprog_invisible( Object *obj, const Character *ch );


#endif
