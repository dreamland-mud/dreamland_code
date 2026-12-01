/* Session resume for web clients.
 *
 * A phone suspends the browser tab a second or two after the player switches
 * apps, and WebKit tears the WebSocket down with it -- the engine finds out
 * only when its next write returns EPIPE (1445 "Broken pipe" across the log
 * archive, against zero timeouts: the close always comes from the peer). No
 * server or nginx setting can hold that socket open, so the connection is
 * treated as expendable and the SESSION is made to survive it instead.
 *
 * Each web session carries a token, refreshed on every prompt and on any frame
 * the playing client sends (the web client pings every ~25s while in the
 * world), and handed to the client inside the web prompt and the resume_ok
 * reply. When the client comes back it presents the token instead of a name
 * and password, and the new descriptor is attached to the character it left
 * linkdead -- the same take-over `nanny.reconnect` does after a manual
 * re-login, minus the login and minus the announcement.
 *
 * The token is credential-grade for as long as it lives, so: RESUME_TTL (180s)
 * past the last sign of life, one use (burned on presentation, valid or not),
 * one live token per player, never written to a log, and useless unless that
 * character is actually in the world. It is NOT limited to a linkdead body: a
 * valid token takes over a body still on a CON_PLAYING descriptor (resume_attach
 * closes that descriptor -- the phone-suspend case). And since any frame from
 * the playing socket refreshes it, it lives for the whole connected session,
 * idle or not: a leaked token can take over a live session at any time until
 * the player quits or the socket has been silent for RESUME_TTL. Mitigations:
 * single use, a password login takes the body back, and it travels only in
 * wss frames and the tab's sessionStorage.
 *
 * Every RESUME_OK hands the client a fresh token at once (resume_ok arg 0):
 * the presented one is spent, and a quiet resume produces no prompt to carry
 * the next one.
 *
 * The window is that short and not longer because of what has to be true for a
 * resume to land: the body must still be in the world. char_update_lostlink()
 * runs every pulse and, with `lostlink: 0`, quits a descriptor-less player out
 * a quarter of a second after the socket dies -- so resume_pending() holds that
 * sweep off while a session can still come back, and every second of that is a
 * second the character stands there able to be attacked.
 */
#ifndef RESUME_H
#define RESUME_H

#include "dlstring.h"
#include "plugin.h"

class Descriptor;
class PCharacter;

/** How resume_attach ended. The client needs a dead token (log in now) told
 *  apart from a not-yet-linkdead own socket (ask again in a moment) -- without
 *  it, a deliberate quit runs the whole retry budget before reaching the nanny. */
enum ResumeResult {
    RESUME_OK,      // attached to the linkdead body; client gets resume_ok
    RESUME_RETRY,   // token kept: the player's own old socket has not gone
                    // linkdead yet -- a bounded client retry is the cure
    RESUME_FINAL    // token unknown/expired/spent, or the body is gone -- no
                    // retry can help, the client logs in fresh right away
};

/** This player's token, minted on first call and refreshed thereafter. */
DLString resume_token_issue(PCharacter *ch);

/** Push an existing, still-live token's expiry out by a full TTL. Never mints
 *  and never revives an expired one. Called on traffic from the player's own
 *  playing descriptor, so an idle player (no prompts) whose client keeps the
 *  line alive does not lose the resume window before the socket ever drops. */
void resume_token_touch(PCharacter *ch);

/** Forget this player's token (they quit, or it has just been spent). */
void resume_token_clear(PCharacter *ch);

/**
 * Attach `d` to the linkdead character the token was issued to.
 * RESUME_OK on success. RESUME_RETRY when the token is still valid but the
 * player's own previous socket has not gone linkdead yet (the login flow's job).
 * RESUME_FINAL for any token that is unknown, expired, already spent, or whose
 * character is gone, playing elsewhere, or switched into a mob -- the descriptor
 * is left untouched at the login prompt.
 */
ResumeResult resume_attach(Descriptor *d, const DLString &token);

/**
 * True while this player has a live token and lost their link recently enough
 * to use it -- the window in which char_update_lostlink() must leave the body
 * alone, or there will be nothing left to resume into.
 */
bool resume_pending(PCharacter *ch);

namespace Json { class Value; }

/** Live resume tokens as a JSON array, and back. For SessionTokenKeeper only. */
void resume_tokens_dump(Json::Value &out);
void resume_tokens_restore(const Json::Value &in);

/**
 * Keeps both token maps (resume and entry) across a reload of this plugin.
 * They live in this .so's statics, so a reload that unloads iomanager (every
 * loadsave reload drags it along) used to wipe them: the client's socket died
 * in the reload stall, its `resume` found no token and the player was sent
 * back to log in. destruction() writes them to a file in the db dir,
 * initialization() reads them back -- only under the same pid, so a cold
 * boot never revives a token (after an exec reboot a token whose character
 * left the world resolves to nothing, as before).
 */
class SessionTokenKeeper : public Plugin {
public:
    typedef ::Pointer<SessionTokenKeeper> Pointer;

    virtual void initialization( );
    virtual void destruction( );
};

#endif
