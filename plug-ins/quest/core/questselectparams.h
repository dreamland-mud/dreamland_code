/* Dream Land, 2026 */
#ifndef QUESTSELECTPARAMS_H
#define QUESTSELECTPARAMS_H

#include <set>

#include "dlstring.h"
#include "bitstring.h"

/** The knobs a Fenia scenario turns before asking the engine to pick a target.
 *
 *  Everything here is off by default, and off means "exactly what the C++ quest
 *  models have always selected". So a type that wants no filtering at all passes
 *  nothing and gets the historical behaviour.
 *
 *  These are the per-type conditions that used to be hardcoded in the eight C++
 *  quest classes, turned into data. Each field below exists because some real
 *  code or some real player report needs it -- resist adding one in advance. An
 *  untested knob that silently does the wrong thing is worse than a missing one,
 *  and adding a field later costs a rebuild, which this migration is going to
 *  pay for anyway on its own schedule.
 */
struct QuestSelectParams {
    QuestSelectParams( )
        : levelDiffSet( false ), levelDiffMin( 0 ), levelDiffMax( 0 ),
          maxLevel( 0 ), minTier( 0 ), tierOffset( 0 ),
          noCaster( false ), casterOnly( false ), requireAlign( 0 ),
          visible( false ),
          carriedByNpc( false ), requireActFlag( 0 ), requireForm( 0 ),
          roomNoCast( false ),
          allowNoTrack( false ), allowNoExits( false ),
          allowUnreachable( false ), allowSameAlign( false ),
          allowShopkeepers( false ), allowForeignRoom( false )
    {
    }

    /** Candidate's level minus the hero's modified level must land inside
     *  [levelDiffMin, levelDiffMax]. KillQuest's four difficulty modes are four
     *  such windows (-3..0, 0..5, 5..10, 10..15). */
    bool levelDiffSet;
    int levelDiffMin;
    int levelDiffMax;

    /** Hard cap on the candidate's own level, 0 for none. Report 3069: a level
     *  17 player sent to kill something in the Abyss, level 40-55. A relative
     *  window alone does not stop that when the hero is level-drained or the
     *  window is wide. */
    int maxLevel;

    /** Mob reform tiers (1 legend .. 7 normal .. 10). Skip candidates whose
     *  tier is stronger than this, 0 for none. KillQuest sets 3: never a boss
     *  or a legend (Kit 2026-10-05, docs/plans/tier-audit.md M6). */
    int minTier;

    /** Levels an elite (tier 5) counts above a normal (tier 7) in the level
     *  window, 0 for none: the candidate's level for levelDiff* is its real
     *  level plus tierOffset * (7 - tier) / 2. KillQuest sets 5, so a champion
     *  counts +10, trash -5, and the window's reward follows real difficulty. */
    int tierOffset;

    /** Skip spellcasters. KillQuest's hardest mode refuses them. */
    bool noCaster;

    /** The opposite: spellcasters only. The Rage rite of a religion sends the
     *  hero after a caster. Setting both is legal and selects nothing. */
    bool casterOnly;

    /** Candidate's alignment: 1 good only, -1 evil only, 0 any. The Light and
     *  Dark rites. Applied on top of the victim model's own rule, which already
     *  refuses a victim of the hero's alignment. */
    int requireAlign;

    /** Require that the hero can actually see the candidate right now. Reports
     *  29108 and 30879: quest loot and quest targets nobody could see, so the
     *  quest was unfinishable from the moment it was handed out. */
    bool visible;

    /** Skip candidates carrying this named behavior WHILE they stand in a
     *  hometown area; empty for none. That is KillQuest's cityguard rule exactly:
     *  the guards of a town under law are not fair game, the same kind of mob
     *  outside one still is. */
    DLString noBehaviorInHometown;

    /** The item must be in an NPC's hands, and that NPC must be able to hand it
     *  straight back: it passes the client checks, it can see the item, and it
     *  is not already at its carry limit in either count or weight. All one
     *  condition because half of it is useless -- StealQuest::checkItem has
     *  always tested the four together, and an item held by someone who cannot
     *  give it away makes an unfinishable quest. */
    bool carriedByNpc;

    /** Candidate must be one of these prototype vnums; empty for no restriction.
     *  LocateQuest's scenarios name their customers this way, and so do the big
     *  and kidnap ones. Not expressible by retrying a random pick: a short list
     *  against a world of 10^4 mobs effectively never comes up. */
    std::set<int> vnums;

    /** Candidate must carry this act flag, or this behavior, or both if both are
     *  set -- ANY match passes, and a field left unset does not restrict.
     *
     *  That OR is not a design choice, it is StealQuest::isThief: a mob counts
     *  as a thief if it has ACT_THIEF, or the `thief` behavior, or its name is in
     *  the scenario's own list. The third is scenario data and stays in Fenia. */
    bitstring_t requireActFlag;
    DLString requireBehavior;

    /** Candidate's body must carry ANY of these form bits. Joins the OR above:
     *  the Nature rite wants undead (an act flag) or constructs (a form), and
     *  "act flag OR form" is exactly how that reads. */
    bitstring_t requireForm;

    /** Item must be one of these item types; empty for any. The Reason rite
     *  asks for wands, staves and scrolls. ItemQuestModel::checkItem still
     *  refuses potions, keys, maps and money underneath, whatever is set here. */
    std::set<int> itemTypes;

    /** Room filters. They apply wherever a client room is judged: picking a room
     *  directly with `clientRoom`/`distantRoom`, AND picking a mob, since
     *  ClientQuestModel::checkMobileClient ends by judging the mob's room. Both
     *  paths therefore have to be given the selection object -- the room ones
     *  take it as an optional last argument. */
    bool roomNoCast;        /**< reject ROOM_NO_CAST; HealQuest cannot heal there */
    DLString excludeAreaName;  /**< reject rooms in this area, by its RUSSIAN name.
                                *   Pinned to one language on purpose: LocateQuest
                                *   compares, it does not display, and a viewer's
                                *   language deciding whether a room matches would
                                *   make the same quest behave differently per
                                *   reader. */

    /** Victim filters the C++ models always applied, lifted. Boss Hunt sets all
     *  three: many bosses are notrack (snipe protection lives in the mob AI, not in
     *  quest selection), some lairs are reached only by a portal or a one-way exit,
     *  and some only by a scripted way in that no door-and-portal walk can find. */
    bool allowNoTrack;      /**< accept ACT_NOTRACK victims */
    bool allowNoExits;      /**< accept victims in rooms with no normal exits */
    bool allowUnreachable;  /**< skip the questor-to-victim path check: lairs
                             *   reached by a scripted way in, not a door */
    bool allowSameAlign;    /**< accept victims of the hero's own alignment:
                             *   a raid boss is loot, not an enemy of the faith */
    bool allowShopkeepers;  /**< accept a shopkeeper whose own behavior is the
                             *   plain basic one: a boss who also sells. The shop
                             *   lives on the prototype, so marking leaves it be.
                             *   Pet-shop stock and special behaviors stay out. */
    bool allowForeignRoom;  /**< accept a victim standing outside its own
                             *   area: Southern Midgaard resets Midgaard mobs */

    /** Victim prototypes whose room is not checked at all (safe, no_quest,
     *  underwater...). Boss Hunt lists bosses a hero drags out of a lair no
     *  quest could send anyone into, e.g. the Lady of the Lake by her necklace. */
    std::set<int> anyRoomVnums;
};

#endif
