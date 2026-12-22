#ifndef QUESTTURNINHOOK_H
#define QUESTTURNINHOOK_H

#include "dlstring.h"

class PCharacter;
class NPCharacter;

/**
 * The questor's turn-in and cancel for a quest given by a mob that is not a
 * questor (a Guild fixer), reached from Fenia root, which can't link
 * quest_command. They run the questor's own code with giver as the teller:
 * the same pay, wait, victory count and achievements. quest_command sets the
 * hooks on load and must reset them to NULL on unload.
 */
typedef void (*QuestTurnInHook)( PCharacter *client, NPCharacter *giver, const DLString &args );
extern QuestTurnInHook quest_complete_hook;
extern QuestTurnInHook quest_cancel_hook;

#endif
