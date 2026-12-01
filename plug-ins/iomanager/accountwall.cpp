/* The account wall: see accountwall.h. */
#include <stdio.h>
#include <string.h>
#include <jsoncpp/json/json.h>

#include "accountwall.h"
#include "configurable.h"
#include "logstream.h"
#include "pcharactermanager.h"
#include "pcmemoryinterface.h"
#include "accountmanager.h"
#include "linkingcode.h"
#include "dreamland.h"
#include "merc.h"
#include "def.h"

/*
 * config/accounts.json:
 *   "wall": {
 *     "deadline": "YYYY-MM-DD",          midnight server time; empty = no wall
 *     "label": {"en", "ru", "ua"},       the date as players read it (Fenia)
 *     "drill": ["Name", ...]             test characters walled before the date
 *   }
 * At boot a missing or broken file means no wall: it must never lock everyone
 * out. A reload of a broken file keeps the last good value, so the kill switch is
 * an empty deadline plus a reload, never deleting the file.
 */
static Json::Value accountsConfig;
static time_t wallDeadline = 0;

CONFIGURABLE_LOADED(config, accounts)
{
    accountsConfig = value;
    wallDeadline = 0;

    if (!accountsConfig.isObject() || !accountsConfig["wall"].isObject())
        return;

    const Json::Value &date = accountsConfig["wall"]["deadline"];
    if (!date.isString() || date.asString().empty())
        return;

    int y = 0, m = 0, d = 0;
    if (sscanf(date.asCString(), "%d-%d-%d", &y, &m, &d) != 3
        || y < 2000 || m < 1 || m > 12 || d < 1 || d > 31)
    {
        LogStream::sendError() << "config/accounts.json: bad wall.deadline '"
                               << date.asString() << "', the account wall stays down" << endl;
        return;
    }

    struct tm tm;
    memset(&tm, 0, sizeof(tm));
    tm.tm_year = y - 1900;
    tm.tm_mon = m - 1;
    tm.tm_mday = d;
    tm.tm_isdst = -1;   // local midnight, whatever the DST of that day
    wallDeadline = mktime(&tm);
    if (wallDeadline < 0)
        wallDeadline = 0;

    LogStream::sendNotice() << "Account wall: deadline " << date.asString()
                            << " (" << wallDeadline << ")" << endl;
}

static AccountWallRunner wallRunner = 0;

void account_wall_set_runner(AccountWallRunner runner)
{
    wallRunner = runner;
}

AccountWallRunner account_wall_runner()
{
    return wallRunner;
}

time_t account_wall_deadline()
{
    return wallDeadline;
}

static bool account_wall_drill(const DLString &name)
{
    if (!accountsConfig.isObject() || !accountsConfig["wall"].isObject())
        return false;

    const Json::Value &drill = accountsConfig["wall"]["drill"];
    if (!drill.isArray())
        return false;

    for (unsigned int i = 0; i < drill.size(); i++) {
        if (!drill[i].isString())
            continue;
        DLString entry = drill[i].asString();
        if (entry.capitalize() == name)
            return true;
    }
    return false;
}

bool account_wall_applies(const DLString &charName)
{
    DLString name = charName;
    name.capitalize();

    if (name.empty())
        return false;

    // With linking closed there is no way through the wall: keep it down.
    if (!LinkingCode::mintingEnabled())
        return false;

    // Trust from the persisted record, never a nanny shell: on the main port the
    // asking character is the login dummy, not the loaded player. A character
    // still being created has no record and is a mortal.
    PCMemoryInterface *pci = PCharacterManager::find(name);
    if (pci != 0 && pci->get_trust() >= LEVEL_IMMORTAL)
        return false;

    if (!AccountManager::accountOf(name).empty())
        return false;

    if (account_wall_drill(name))
        return true;

    return wallDeadline > 0 && dreamland->getCurrentTime() >= wallDeadline;
}
