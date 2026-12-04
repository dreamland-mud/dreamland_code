/*
 * Subclass records (fight/subclasses.json): the one reader of the config.
 * It sits in the profession plugin because Profession::getFlags reads a
 * record's archetype, and every other reader (fight, feniaroot) sits above
 * this plugin. Fenia reads the whole file (dreamland_fenia "utils/subclass");
 * the skill gate itself is the <subclasses> nodes of each skill
 * (GenericSkill). The weapon rules of a record live in fight/subclass.h.
 */
#ifndef __PROFESSION_SUBCLASSRULES_H__
#define __PROFESSION_SUBCLASSRULES_H__

#include <jsoncpp/json/json.h>

class DLString;
class Character;
class CharacterMemoryInterface;
class PCMemoryInterface;
class Flags;

/** The record of subclass name, a null value when there is none. */
const Json::Value & subclass_rules( const DLString &name );

/** The record of ch's subclass (PC string attribute "subclass"), a null
 *  value for NPCs, for no subclass and for an unknown one. */
const Json::Value & subclass_rules( Character *ch );

/** The same for a player record, online or not (a separate name: a
 *  PCharacter is both a Character and a PCMemoryInterface). */
const Json::Value & subclass_rules_pcm( PCMemoryInterface *pcm );

/**
 * Class flags with the archetype of the player's subclass record applied.
 * A record with "archetype": "melee" | "agile" | "caster" clears all four
 * archetype bits (caster, melee, agile, hybrid) and sets that one; magic,
 * divine and nature stay. An NPC, no subclass or a record without the key:
 * the flags unchanged. Needs only the attribute, so an offline player
 * (PCMemoryInterface) answers too.
 */
Flags subclass_archetype( const Flags &flags, CharacterMemoryInterface *player );

/**
 * Class spell-level penalty at level: caster level/20, hybrid
 * max(2, level/16), agile max(3, level/13), anyone else max(5, level/10).
 * Class flags with the subclass archetype and without the druid battle form
 * of Profession::getFlags(ch): any cast ends the form.
 */
int class_spell_penalty( Character *ch, int level );

#endif
