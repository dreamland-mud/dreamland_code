/*
 * A character's name leaves the playerbase or changes: PCharacterManager
 * publishes these so a plugin that keys records on the name can follow it in
 * C++ (the olc plugin moves player homes, olchome.cpp). Fenia scripts get the
 * onCharDelete and onCharRename triggers right after.
 */
#ifndef CHAREVENTS_H
#define CHAREVENTS_H

#include "dlstring.h"
#include "eventbus.h"

/**
 * A character was deleted: published by PCharacterManager::pfDelete once the
 * name is free (the profile moved away, the playerbase forgot it). name is
 * lower case. account is the id of the account the character was on, read
 * before it left the playerbase, empty when it was on none. born is its
 * creation time, read then too, 0 when unknown: a name is handed out again,
 * name plus born is the character.
 */
struct CharDeletedEvent : public Event {
    CharDeletedEvent(const DLString &name, const DLString &account, long born);
    virtual ~CharDeletedEvent();
    DLString name;
    DLString account;
    long born;
};

/**
 * A character was renamed: published by PCharacterManager::rename once the
 * playerbase knows it by newName. Names as the caller gave them.
 */
struct CharRenamedEvent : public Event {
    CharRenamedEvent(const DLString &oldName, const DLString &newName);
    virtual ~CharRenamedEvent();
    DLString oldName;
    DLString newName;
};

#endif
