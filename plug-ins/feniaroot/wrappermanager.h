/* $Id: wrappermanager.h,v 1.1.2.3.18.2 2009/11/04 03:24:33 rufina Exp $
 *
 * ruffina, 2004
 */
#ifndef __WRAPPERMANAGER_H__
#define __WRAPPERMANAGER_H__

#include "plugin.h"
#include "register-decl.h"
#include "feniamanager.h"

#define ROOM_VNUM2ID(v) (((v) << 4) | 1)
#define OBJ_VNUM2ID(v) (((v) << 4) | 2)
#define MOB_VNUM2ID(v) (((v) << 4) | 3)
#define AREA_VNUM2ID(v) (((v) << 4) | 4)

class WordEffect;
class Room;

/** Wrapper id of a room. A public room is keyed by its vnum, so its triggers
 *  outlive reboots. A private copy shares that vnum and takes its own room id
 *  instead: genID keeps those above 2^32, far from any vnum id, and a new boot
 *  never hands the same one out again. */
long long room_wrapper_id( Room * );

/** True for a wrapper id room_wrapper_id gave a private copy. */
inline bool is_copy_room_wrapper_id( long long id )
{
    return id >= (1LL << 32);
}

class WrapperManager: public WrapperManagerBase, public Plugin {
public:
    
    virtual Scripting::Register getWrapper( Character * );
    virtual Scripting::Register getWrapper( ::Object * );
    virtual Scripting::Register getWrapper( Room * );
    virtual Scripting::Register getWrapper( mob_index_data * );
    virtual Scripting::Register getWrapper( obj_index_data * );
    virtual Scripting::Register getWrapper( AreaIndexData * );
    virtual Scripting::Register getWrapper( Spell * );
    virtual Scripting::Register getWrapper( AffectHandler * );
    virtual Scripting::Register getWrapper( Affect * );
    virtual Scripting::Register getWrapper( SkillCommand * );
    virtual Scripting::Register getWrapper( WrappedCommand * );
    virtual Scripting::Register getWrapper( AreaQuest * );
    virtual Scripting::Register getWrapper( Behavior * );
    virtual Scripting::Register getWrapper( QuestRegistratorBase * );
    
    virtual void linkWrapper( Character * );
    virtual void linkWrapper( ::Object * );
    virtual void linkWrapper( Room * );
    virtual void linkWrapper( mob_index_data * );
    virtual void linkWrapper( obj_index_data * );
    virtual void linkWrapper( AreaIndexData * );
    virtual void linkWrapper( Spell * );
    virtual void linkWrapper( AffectHandler * );
    virtual void linkWrapper( Affect * );
    virtual void linkWrapper( SkillCommand * );
    virtual void linkWrapper( WrappedCommand * );
    virtual void linkWrapper( AreaQuest * );
    virtual void linkWrapper( QuestRegistratorBase * );
    virtual void linkWrapper( Behavior * );

    virtual void getTarget( const Scripting::Register &, Character *& );
    virtual void getTarget( const Scripting::Register &, ::Object *& );
    virtual void getTarget( const Scripting::Register &, Room *& );
    
    virtual void initialization( );
    virtual void destruction( );

    static WrapperManager* getThis( );

    // getWrapper stays non-virtual (only feniaroot wraps effects, via getThis()).
    // linkWrapper IS virtual on WrapperManagerBase: the languages plugin binds
    // effect wrappers at language-load time (Language::initialization), which is
    // the correct moment -- feniaroot's linkTargets() runs before languages load.
    Scripting::Register getWrapper( WordEffect * );
    virtual void linkWrapper( WordEffect * );

private:
    template <typename WrapperType, typename TargetType>
    Scripting::Register wrapperAux( long long, TargetType );
    
    template <typename WrapperType, typename TargetType>
    void linkAux( long long, TargetType );
};


#endif

