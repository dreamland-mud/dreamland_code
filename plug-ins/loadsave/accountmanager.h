/* Dream Land, passwordless account layer, 2026.
 *
 * See ACCOUNTS_NANNY_ROADMAP.md / Trello 2zFpQBoW.
 */
#ifndef ACCOUNTMANAGER_H
#define ACCOUNTMANAGER_H

#include <ctime>
#include <map>
#include <list>
#include <jsoncpp/json/json.h>
#include "dlstring.h"
#include "eventbus.h"

class PCMemoryInterface;
class PCharacter;

/**
 * An account-wide option changed on one character and was written to the
 * account: published by AccountManager::writeConfigThrough after the account's
 * other online characters got the value. The comm plugin listens and updates
 * open settings dialogs. 'except' is the character whose dialog already knows
 * (null: tell every character of the account).
 */
struct AccountConfigChangedEvent : public Event {
    AccountConfigChangedEvent(const DLString &id, const DLString &key,
                              const Json::Value &value, PCharacter *except);
    virtual ~AccountConfigChangedEvent();
    DLString id;
    DLString key;
    Json::Value value;
    PCharacter *except;
};

/**
 * The account layer.
 *
 * An account is an internal id plus one or more verified identities
 * (email / telegram / discord). The registry persists as one JSON file per
 * account at db/account/<id>.json and holds ONLY the identities. A character's
 * membership is the JSON attribute "account" ({"id":<id>}) stored on its own
 * pfile -- so renames and deletes need no registry upkeep, the link rides the
 * pfile (find_players_by_json_attribute scans the in-RAM playerbase to enumerate
 * an account's characters).
 *
 * Ships "dark": with an empty registry every mutator is unreachable and the
 * boot reconcile pass is skipped, so nothing observable changes until a redeem
 * surface (a later phase) starts calling create()/attachChar().
 */
class AccountManager {
public:
    // Boot: load db/account/*.json into the in-RAM registry. Only if at least one
    // account exists, log any character whose "account" attr points at a missing id.
    static void load();

    // --- reads (in-RAM registry / cheap pfile scans) ---
    static bool exists(const DLString &id);
    static Json::Value get(const DLString &id);                 // null Value when absent
    static DLString findByIdentity(const DLString &type, const DLString &value); // "" when none
    // Ids whose id, title, identity value or display contains text, ignoring
    // case, at most limit of them in id order. Empty text finds nothing.
    static std::list<DLString> findByText(const DLString &text, size_t limit);
    static DLString accountOf(const DLString &charName);        // "" when unattached
    static std::list<DLString> charsOf(const DLString &id);     // member character names
    // True hours over all lives of every char on pc's account (pc_total_hours
    // each), pc's own total when unattached. Walks every pfile: callers cache
    // (pc_account_hours, the hook loadsave plugs into core).
    static int totalHours(PCMemoryInterface *pc);
    static std::list<DLString> allIds();                        // every registered account id
    // id -> member character names for the WHOLE playerbase in one pass, so a
    // full-registry report costs O(pfiles) once instead of charsOf per account.
    static std::map<DLString, std::list<DLString> > allCharsByAccount();

    // The player-facing account name (a generated fantasy title, e.g. "Ashen Warden
    // of Old Thalos"). Falls back to the raw id for a legacy account minted before
    // titles existed. The id stays the internal key; players only ever see the title.
    static DLString titleOf(const DLString &id);

    // Make an externally-supplied string (a redeemer's display, a Discord username)
    // safe to echo THROUGH the mudtag renderer -- doubles '{', drops control bytes,
    // clamps length. One escaper shared by every account surface (the minter echo,
    // the in-game adopt). See the definition for why colourStrip is the wrong tool.
    static DLString echoSafe(const DLString &raw);

    // A DIFFERENT, mortal, in-world character on the same account as charName, or
    // "" (the same-account simultaneous-login block). Returns "" for an unattached
    // char; never reports the char itself (a reconnect is not a conflict) nor an
    // immortal (gods switch/test). The caller still exempts an immortal logging in.
    static DLString conflictingOnlineChar(const DLString &charName);

    // --- account-wide config (screenreader, colour, language, spam toggles) ---
    // The account is the source of truth for these keys; per-character config
    // (prompt, wimpy, auto-flags, aliases) stays on the pfile, untouched. getConfig
    // returns the account["config"] object (null when none). applyConfigToChar is
    // called on login (CON_PLAYING) to push the account's keys onto the entering
    // character. propagateConfigKey pushes one just-changed key to the account's
    // OTHER online characters live. See ACCOUNTS_NANNY_ROADMAP.md.
    static Json::Value getConfig(const DLString &id);
    static void applyConfigToChar(PCharacter *ch);
    static void propagateConfigKey(const DLString &id, const DLString &key,
                                   const Json::Value &value, PCharacter *except);

    // The config options (ConfigElement names, not bit names) the account owns.
    static bool isAccountWideConfig(const DLString &key);
    // A linked character changed an account-wide option: record it on the
    // account, push it to the account's other online characters and publish
    // AccountConfigChangedEvent. An unlinked character is a no-op. Every command
    // that sets an account-wide value calls this, so the next login does not
    // re-apply a stale one. notifySelf: the caller has no way to update the
    // changer's own settings dialog, so the event covers it too.
    static void writeConfigThrough(PCharacter *ch, const DLString &key,
                                   const Json::Value &value, bool notifySelf = false);

    // --- mutations (persist immediately) ---
    // No callers until the linking-code / redeem surface lands in a later phase.
    // Caller contract (the redeem surface must honour it):
    //  - create/addIdentity mark the identity verified, so call them ONLY after the
    //    identity has actually been proven (emailed-code round-trip, bot DM, OAuth).
    //  - attachChar does NOT check for an existing link on the char; the surface decides
    //    the re-attach policy (refuse, or detach first) so a second code can't steal a char.
    //  - create() returns "" if the on-disk write fails (db/account must exist).
    static DLString create(const DLString &type, const DLString &value, const DLString &display); // -> new id, "" on failure
    static bool addIdentity(const DLString &id, const DLString &type, const DLString &value, const DLString &display);
    static bool attachChar(const DLString &id, const DLString &charName);
    static bool detachChar(const DLString &charName);
    // An immortal's attach/detach (account admin, Fenia .accountAttach and
    // .accountDetach): checks, the change, an admin_attach/admin_detach audit
    // row naming actor. "" on success, else the reason in a sentence.
    // A char already on account id attaches again, as it always did.
    static DLString adminAttach(const DLString &charName, const DLString &id, const DLString &actor);
    static DLString adminDetach(const DLString &charName, const DLString &actor);

    // --- attach-at-creation (Phase 4 / nanny V2) -------------------------------
    // A character created in the nanny is not on disk yet, so attachChar (which keys
    // off the in-RAM playerbase index) cannot link it at redeem time. Instead the
    // redeem surface records the VERIFIED identity against the creating character's
    // name here (in RAM, reboot-cleared like a linking code); the nanny calls
    // commitPendingAttach once the character is saved and in allList. No account is
    // created until commit, so an abandoned creation leaves nothing behind -- the
    // droplink path drops the entry via clearPendingAttach.
    static void recordPendingAttach(const DLString &charName, const DLString &type,
                                    const DLString &value, const DLString &display);
    // Apply a recorded pending attach: find-or-create the identity's account, attach
    // the now-saved character, mirror a messenger id down to it. One-shot -- the entry
    // is cleared whether or not the attach below succeeds. Returns true only when a
    // pending entry existed AND the character was attached.
    static bool commitPendingAttach(const DLString &charName);
    // Drop a pending attach without applying it (creation abandoned / droplink).
    static void clearPendingAttach(const DLString &charName);
    // True while a verified identity waits for this creating character (the
    // nanny's mandatory account step reads it as "linked").
    static bool hasPendingAttach(const DLString &charName);

    // Write one account-wide config key and persist. Used by the `config` command's
    // write-through when a linked character changes an account-wide option.
    static bool setConfigKey(const DLString &id, const DLString &key, const Json::Value &value);

    // The shared vault's one-time unlock, bought once per account (top-level
    // "vault": true in the account record). Every member character opens the same
    // bank/account/<id>/ cell, so the unlock belongs to the account, not a char.
    static bool vaultUnlocked(const DLString &id);
    static bool setVaultUnlocked(const DLString &id);

    // Ko-fi supporter status (top-level "supporter": {"until": <unix>, "paid": true}).
    // 0 when the account never supported or does not exist. extendSupporter pushes
    // the date forward by `seconds` from max(now, until); negative seconds claw
    // time back from until, never below now. A call that changes nothing writes
    // nothing. Refuses (RAM untouched) when the disk write fails. It never sets
    // "paid": referral months are supporter time without a real payment.
    static time_t supporterUntil(const DLString &id);
    static bool extendSupporter(const DLString &id, long long seconds);

    // True once a real Ko-fi payment credited the account (KofiLedger sets it,
    // the boot pass backfills it from the ledger). Perks that need money, not
    // just supporter time, check this.
    static bool supporterPaid(const DLString &id);
    static bool setSupporterPaid(const DLString &id);

    // Write text to path via a temp file + rename(). False (target untouched) on
    // any open, write, flush, close or rename failure. Shared with KofiLedger.
    static bool writeAtomic(const DLString &path, const DLString &text);

    // The shared money bank (top-level "bank": {"gold","silver","qp"}). Every
    // member character deposits into and withdraws from the same balances, so
    // the money belongs to the account, not a char. bankBalance answers 0 for an
    // absent key or account. bankAdd applies all three deltas in ONE write and
    // refuses (changing nothing) when any balance would go negative or overflow
    // int, or when the disk write fails -- RAM never claims what disk lacks.
    static int bankBalance(const DLString &id, const DLString &currency);
    // The audit row names `charName` (whose bank), `actorName` (who moved the
    // money, left out when empty or the same char) and `why` (deposit,
    // withdraw, transfer, fold, fine).
    static bool bankAdd(const DLString &id, int gold, int silver, int qp,
                        const DLString &charName, const DLString &actorName, const DLString &why);
    // Deposit ceiling in gold: a base plus a slice per member character, so a
    // bigger account can park more. Silver caps at the same value (x100).
    // Only deposits check it; folds and fines may run a pool past it.
    static int bankCapGold(const DLString &id);

    // --- messenger identities folded into the account (telegram/discord) ---
    // The account owns a verified messenger identity (a numeric id proven by the bot
    // /link, the /attach bot, or the web widget). setMessengerIdentity adds-or-moves
    // that identity onto the account (one id per account -- an id on another account is
    // moved, and the previous owner's characters lose their mirror) then mirrors it down
    // to EVERY member character's own attribute, the shape the who-list / bot bridge
    // already read: discord -> json {id,username,status}; telegram -> the numeric id
    // string (servlet_find_player resolves telegram by that id). display is username /
    // @handle, shown but never trusted. A self-typed, UNVERIFIED handle must never reach
    // this -- it is not a login identity. removeIdentity strips an identity from whatever
    // account holds it (index + record + disk).
    static void setMessengerIdentity(const DLString &id, const DLString &type,
                                     const DLString &value, const DLString &display);
    static bool removeIdentity(const DLString &type, const DLString &value);

    // One person on two accounts: fold account `from` into `into`. Every member
    // character, identity, bank balance, vault entry, the vault unlock and supporter
    // time move to `into`, then `from` is deleted (record, index, file). Refuses up
    // front, changing nothing, on an unknown or identical id, or when both accounts
    // hold a messenger identity of the same type (one per account). If a vault entry
    // will not move, `from` is kept with it so no item is orphaned. Returns "" when
    // `from` is gone, else what stopped it. One "merge" audit row names the actor.
    static DLString merge(const DLString &from, const DLString &into, const DLString &actor);

private:
    // Apply a single account-wide config key to a character (maps the key to the
    // right flag/attribute). Shared by applyConfigToChar and propagateConfigKey.
    static void applyConfigKeyToChar(PCharacter *ch, const DLString &key, const Json::Value &value);

    // Mirror the account's telegram/discord identities onto one character's own
    // attributes (the bridge/who-list read those, online and offline). Preserves a live
    // discord status. Does not persist -- the caller saves.
    static void applyMessengersToChar(PCMemoryInterface *pc, const Json::Value &account);
    // Re-mirror the account's messenger identities onto every member character and
    // persist each -- so a just-set/moved identity reaches offline pfiles too.
    static void mirrorMessengersToAccountChars(const DLString &id);

    static DLString mintId();
    static DLString mintTitle();
    static bool saveAccount(const DLString &id);
    static DLString identityKey(const DLString &type, const DLString &value);
    static void indexIdentities(const DLString &id, const Json::Value &account);

    // A verified identity held for a character still being created (see the
    // attach-at-creation block above). In-RAM only, keyed by capitalize()d name.
    struct PendingAttach {
        DLString type;
        DLString value;
        DLString display;
    };

    static const DLString ACCOUNT_TABLE;
    static const DLString ACCOUNT_EXT;

    static std::map<DLString, Json::Value> accounts;    // id -> account record
    static std::map<DLString, DLString> identityIndex;  // "type\tvalue" -> id
    static std::map<DLString, PendingAttach> pendingAttach; // creating char -> identity
};

#endif
