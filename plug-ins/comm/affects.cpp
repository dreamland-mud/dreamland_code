#include "commandtemplate.h"
#include "skillgroup.h"
#include "liquid.h"
#include "religion.h"
#include "pcharacter.h"
#include "player_utils.h"
#include "npcharacter.h"
#include "object.h"
#include "wearlocation.h"
#include "affect.h"
#include "autoflags.h"
#include "affectflags.h"
#include "profflags.h"
#include "fight.h"
#include "magic.h"
#include "mudtags.h"
#include "loadsave.h"
#include "tohit.h"
#include "stats_apply.h"
#include "act.h"
#include "def.h"
#include "l10n.h"
#include "math_utils.h"

RELIG(none);

/*-----------------------------------------------------------------
 * 'affect' command
 *----------------------------------------------------------------*/
enum {
    FSHOW_LINES = (A),
    FSHOW_TIME = (B),
    FSHOW_COLOR = (C),
    FSHOW_EMPTY = (D),
};

struct AffectOutput {
    AffectOutput( ) : unitMinutes(false), negative(false), cooldown(false), viewer(0), subject(0), lang(LANG_DEFAULT) { }
    AffectOutput( Affect *, Character *viewer );

    void format_affect( Affect * );
    DLString format_affect_location( Affect * );
    DLString format_affect_bitvector( Affect * );
    DLString format_affect_global( Affect * );
    void show_affect( ostringstream &, int );

    int type;
    int duration;
    DLString name;
    list<DLString> lines;
    bool unitMinutes;
    bool negative;
    bool cooldown;
    Character *viewer;
    Character *subject;     // whose affects these are: save lines read against its saves
    lang_t lang;
};

struct ShadowAffectOutput : public AffectOutput {
    ShadowAffectOutput( int, Character *viewer );
};

ShadowAffectOutput::ShadowAffectOutput( int shadow, Character *viewer )
{
    this->viewer = viewer;
    subject = 0;
    lang = Player::displayLang( viewer );
    duration = shadow * 4;
    name = _("вторая тень").getMessage( lang );
    type = -1;
    unitMinutes = false;
}

AffectOutput::AffectOutput( Affect *paf, Character *viewer )
{
    this->viewer = viewer;
    subject = 0;
    lang = Player::displayLang( viewer );
    type = paf->type;
    name = paf->type->getNameFor( viewer );
    duration = paf->duration;
    unitMinutes = true;
    // Read-through to the skill that hangs this affect. A typeless affect
    // (sn < 0, "none") has no skill and is never flagged negative.
    negative = ((int)paf->type >= 0) && paf->type->isNegative( );
    cooldown = ((int)paf->type >= 0) && paf->type->getWebColumn( ) == "cd";
}

void AffectOutput::show_affect( ostringstream &buf, int flags )
{
    ostringstream f;
    DLString fmtResult;
    
    // Negative affects (debuffs) read red: the danger signal wins over the
    // permanence signal, so a cursed permanent affect is still red, not cyan.
    // Otherwise permanent affects (duration < 0), item-cast buffs included, read
    // cyan so a glance separates what holds while worn from what is ticking down.
    // Reuse timers (web column "cd") read magenta: a timer running out is not a
    // buff about to drop. Matches the mudjs affect panel (affectsItem.jsx).
    const char *nameColor = negative ? "{R" : (cooldown ? "{M" : ((duration < 0) ? "{C" : "{Y"));
    if (lang == LANG_EN)
        f << nameColor << "%1$-18s{x";
    else
        f << nameColor << "%1$-23s{x";

    if (IS_SET(flags, FSHOW_LINES|FSHOW_TIME))
        f << "{y:";

    if (IS_SET(flags, FSHOW_LINES))
        for (list<DLString>::iterator l = lines.begin( ); l != lines.end( ); l++) {
            if (l != lines.begin( )) {
                f << "," << endl;
                if (lang == LANG_EN)
                    f << "                   ";
                else
                    f << "                        ";
            }

            // Lines are finished text, but f becomes a format string below:
            // a bare % in them (heal gain "20%", saves "1.5%") must survive it.
            DLString line = *l;
            line.replaces( "%", "%%" );
            f << "{y " << line;
        }

    if (IS_SET(flags, FSHOW_TIME)) {
        if (duration < 0)
            f << " {c" << _("постоянно").getMessage( lang );
        else
            f << " {y" << _("в течение {m%2$d{y ").getMessage( lang )
              << (unitMinutes ? _("час%2$Iа|ов|ов").getMessage( lang ) : _("секун%2$Iды|д|д").getMessage( lang ));
    }
    
    fmtResult = fmt( 0, f.str( ).c_str( ), name.c_str( ), duration );

    buf << fmtResult << "{x" << endl;
}

void AffectOutput::format_affect( Affect *paf )
{
    DLString l;

    if (!( l = format_affect_location( paf ) ).empty( ))
        lines.push_back( l );

    if (!( l = format_affect_bitvector( paf ) ).empty( ))
        lines.push_back( l );

    if (!( l = format_affect_global( paf ) ).empty( ))
        lines.push_back( l );
}

/** Saves read first as the change in the chance to resist a spell of one's own level,
 *  with the raw number only in brackets (Kit 2026-11-06): the same -5 is a lot at level 20 and
 *  next to nothing on top of 150 saves. The affect is already counted in the
 *  subject's saving_throw, so the change is with it vs without it. */
static DLString save_apply_line( Affect *paf, Character *subject, lang_t lang )
{
    int lvl = subject->getModifyLevel( );
    int st = subject->saving_throw;
    DLString num = saves_permille_text( saves_own_level_permille( lvl, st ) - saves_own_level_permille( lvl, st - paf->modifier ) );
    bool better = paf->modifier < 0;
    // The raw modifier rides in brackets after the percent, for players who sum their gear by hand.
    DLString raw = fmt( 0, " {D[%1$d]{y", paf->modifier );

    if (better)
        return fmt( 0, _("улучшает {mшанс устоять перед заклинаниями{y на {m%1$s%%{y").getMessage( lang ).c_str( ), num.c_str( ) ) + raw;
    return fmt( 0, _("ухудшает {mшанс устоять перед заклинаниями{y на {m%1$s%%{y").getMessage( lang ).c_str( ), num.c_str( ) ) + raw;
}

/** Armor reads as the change in the share of melee damage it stops against a mob of
 *  one's own level (Kit 2026-11-07), the raw points in brackets like the save line.
 *  The affect is already counted in the subject's armor, so the change is with it vs
 *  without it. APPLY_AC hits every column and is negative-is-good in armor[]. */
static DLString armor_apply_line( Affect *paf, Character *subject, lang_t lang )
{
    int lvl = subject->getModifyLevel( );
    int p = GET_DEFENSE(subject, AC_PIERCE), b = GET_DEFENSE(subject, AC_BASH), s = GET_DEFENSE(subject, AC_SLASH);
    int m = paf->modifier;
    int delta = to_hit_ref_permille( lvl, p, b, s ) - to_hit_ref_permille( lvl, p + m, b + m, s + m );
    DLString num = saves_permille_text( delta );
    DLString raw = fmt( 0, " {D[%1$d]{y", -m );

    if (m < 0)
        return fmt( 0, _("улучшает {mброню{y: гасит на {m%1$s%%{y больше урона").getMessage( lang ).c_str( ), num.c_str( ) ) + raw;
    return fmt( 0, _("ухудшает {mброню{y: гасит на {m%1$s%%{y меньше урона").getMessage( lang ).c_str( ), num.c_str( ) ) + raw;
}

DLString AffectOutput::format_affect_location( Affect *paf )
{
    DLString buf;

    if (is_save_apply( paf->location ) && paf->modifier != 0 && subject && saves_model( ) == 1)
        return save_apply_line( paf, subject, lang );

    if (paf->location == APPLY_AC && paf->modifier != 0 && subject && to_hit_model( ) == 1)
        return armor_apply_line( paf, subject, lang );
    
    if (paf->location != APPLY_NONE) 
        switch (paf->location) {
        // The modifier is a percent added on top of the base regeneration
        // (update_params.cpp: gain += gain * heal_gain / 100), not a rate
        // around 100: +20 is 20% faster, -50 is half as fast.
        case APPLY_HEAL_GAIN:
        case APPLY_MANA_GAIN:
            if (paf->modifier > 0)
                buf << fmt( 0, _("улучшает {m%1$s{y на {m%2$d%%{y").getMessage( lang ).c_str( ),
                               apply_flags.message( paf->location, '1', lang ).c_str( ),
                               (int)paf->modifier );
            else if (paf->modifier < 0)
                buf << fmt( 0, _("ухудшает {m%1$s{y на {m%2$d%%{y").getMessage( lang ).c_str( ),
                               apply_flags.message( paf->location, '1', lang ).c_str( ),
                               -(int)paf->modifier );
            break;

        // Negative is better in armor[], players only ever see the positive scale.
        case APPLY_AC:
            if (paf->modifier < 0)
                buf << fmt( 0, _("улучшает {mброню{y на {m%1$d{y").getMessage( lang ).c_str( ),
                               -(int)paf->modifier );
            else if (paf->modifier > 0)
                buf << fmt( 0, _("ухудшает {mброню{y на {m%1$d{y").getMessage( lang ).c_str( ),
                               (int)paf->modifier );
            break;

        case APPLY_BITVECTOR:
            /* do nothing */
            break;

        // A percent of the lag or of the mana cost, not points.
        case APPLY_BEATS:
        case APPLY_MANA_COST:
            buf << fmt( 0, _("изменяет {m%1$s{y на {m%2$d%%{y").getMessage( lang ).c_str( ),
                           apply_flags.message( paf->location, '1', lang ).c_str( ),
                           (int)paf->modifier );
            break;

        // The weapon overrides read their modifier as a table index, not as a
        // bonus, so the default arm below would announce "changes weapon class
        // by 4". What they did is already visible on the weapon itself.
        case APPLY_WEAPON_CLASS:
        case APPLY_WEAPON_ATTACK:
        case APPLY_DICE_NUMBER:
        case APPLY_DICE_SIZE:
            break;

        default:
            if (paf->global.empty()) {
                buf << fmt( 0, _("изменяет {m%1$s{y на {m%2$d{y").getMessage( lang ).c_str( ),
                               apply_flags.message( paf->location, '1', lang ).c_str( ),
                               paf->modifier );
            }
            break;
        }

    return buf;
}

DLString AffectOutput::format_affect_bitvector( Affect *paf )
{
    ostringstream buf;
    const FlagTable *table = paf->bitvector.getTable();
    bitstring_t b = paf->bitvector;
    bool removes = paf->location == APPLY_BITVECTOR && paf->modifier < 0;

    if (table && b) {
        DLString word;
        char gcase = '1';
        DLString ending;

        if (table == &affect_flags) {
            word = (removes ? _("{1{Rотнимает{2") : _("добавляет")).getMessage( lang );
            gcase = '4';
        } else if (table == &imm_flags) {
            word = (removes ? _("{1{Rотнимает{2 иммунитет к") : _("иммунитет к")).getMessage( lang );
        } else if (table == &res_flags) {
            word = (removes ? _("{1{Rотнимает{2 сопротивляемость к") : _("сопротивляемость к")).getMessage( lang );
        } else if (table == &vuln_flags) {
            word = (removes ? _("отнимает уязвимость к") : _("уязвимость к")).getMessage( lang );
        } else if (table == &detect_flags) {
            if (IS_SET(b, ADET_WEB|ADET_FEAR)) {
                word = (removes ? _("отнимает") : _("добавляет")).getMessage( lang );
                gcase = '4';
            } else {
                word = (removes ? _("отнимает обнаружение") : _("обнаружение")).getMessage( lang );
                gcase = '2';
            }
        } else if (table == &form_flags) {
            word = (removes ? _("отнимает форму") : _("добавляет форму")).getMessage( lang );
        } else if (table == &part_flags) {
            word = (removes ? _("отнимает часть тела") : _("добавляет часть тела")).getMessage( lang );
        }

        if (!word.empty())
            buf << word << " {m" << table->messages( b, true, gcase, lang ) << "{y" << ending;
    }

    return buf.str();
}

DLString AffectOutput::format_affect_global( Affect *paf )
{
    DLString buf;
    const GlobalRegistryBase *registry = paf->global.getRegistry();
    int mod = paf->modifier;

    if (registry) {
        if (registry == skillManager) {
            buf << (mod >= 0 ? _("повышает") : _("понижает")).getMessage( lang ) << " "
                << (paf->location == APPLY_LEARNED ? _("владение умением") : _("уровень умения")).getMessage( lang )
                << " {m" << paf->global.toString(lang).quote()
                << "{y " << _("на").getMessage( lang ) << " {m" << (int)abs(mod) << "{y";
        } else if (registry == skillGroupManager) {
            buf << (mod >= 0 ? _("повышает") : _("понижает")).getMessage( lang ) << " "
                << (paf->location == APPLY_LEARNED ? _("владение группой умений") : _("уровень умений группы")).getMessage( lang )
                << " {m" << paf->global.toString(lang).quote()
                << "{y " << _("на").getMessage( lang ) << " {m" << (int)abs(mod) << "{y";
        } else if (registry == liquidManager) {
            buf << _("добавляет запах").getMessage( lang ) << " {m" << paf->global.toString(lang, '2', ",").colourStrip() << "{x";
        } else if (registry == wearlocationManager) {
            StringList cut;

            for (auto wearlocIndex: paf->global.toArray()) {
                Wearlocation *wearloc = wearlocationManager->find(wearlocIndex);
                cut.push_back(wearloc->getRibName(lang).ruscase('2'));
            }

            buf << _("лишает").getMessage( lang ) << " {1{m" << cut.join("{2, {1{m");
        } else {
            buf << _("неизвестный вектор").getMessage( lang );
        }
    }

    return buf;
}

// What a raw debuff bit does on its own, with no owning spell affect to carry
// a modifier: the gear-borne case (random-loot affix, prototype grant). Only
// effects the engine actually applies for the bare bit are listed. Weaken has
// no mechanical effect without the spell's own modifiers, so its line says
// what others see (look.cpp).
static DLString mal_bit_effect( bitstring_t bit, lang_t lang )
{
    switch (bit) {
    case AFF_BLIND:
        return _("ты ничего не видишь").getMessage( lang );
    case AFF_POISON:
        return _("восстановление в {m4{y раза медленнее").getMessage( lang );
    case AFF_PLAGUE:
        return _("восстановление в {m8{y раз медленнее").getMessage( lang );
    case AFF_CURSE:
        return _("не пускает в порталы, мешает молитве о возвращении и перемещающим заклинаниям").getMessage( lang );
    case AFF_SLOW:
        return _("ходьба отнимает вдвое больше шагов, зато силы восстанавливаются вдвое быстрее").getMessage( lang );
    case AFF_FAERIE_FIRE:
        return _("ты светишься и не можешь спрятаться или замаскироваться").getMessage( lang );
    case AFF_WEAKEN:
        return _("ты выглядишь беспомощно и слабо").getMessage( lang );
    default:
        return DLString::emptyString;
    }
}

// Effect lines for an affect a worn item grants: real location/global
// modifiers as usual, and each affect_flags debuff bit as what it does
// rather than a bare "adds <bit>". Duplicates are skipped.
static void gear_affect_lines( AffectOutput &ao, Affect *paf )
{
    list<DLString> add;
    DLString l;

    if (!( l = ao.format_affect_location( paf ) ).empty( ))
        add.push_back( l );

    const FlagTable *table = paf->bitvector.getTable( );
    bitstring_t b = paf->bitvector;
    if (table == &affect_flags && b
        && !(paf->location == APPLY_BITVECTOR && paf->modifier < 0)) {
        bitstring_t rest = b;
        for (int i = 0; i < 63; i++) {
            bitstring_t bit = ((bitstring_t)1) << i;
            if (!IS_SET( b, bit ))
                continue;
            DLString e = mal_bit_effect( bit, ao.lang );
            if (e.empty( ))
                continue;
            add.push_back( e );
            REMOVE_BIT( rest, bit );
        }
        if (rest)
            add.push_back( _("добавляет").getMessage( ao.lang ) + " {m"
                           + affect_flags.messages( rest, true, '4', ao.lang ) + "{y" );
    } else if (!( l = ao.format_affect_bitvector( paf ) ).empty( )) {
        add.push_back( l );
    }

    if (!( l = ao.format_affect_global( paf ) ).empty( ))
        add.push_back( l );

    for (auto &a: add) {
        bool dup = false;
        for (auto &e: ao.lines)
            if (e == a) { dup = true; break; }
        if (!dup)
            ao.lines.push_back( a );
    }
}

static bool __aff_sort_time__( const AffectOutput &a, const AffectOutput &b )
{
    if (a.unitMinutes == b.unitMinutes)
        return a.duration < b.duration;
    else
        return a.unitMinutes ? b.duration : a.duration;
}

static bool __aff_sort_name__( const AffectOutput &a, const AffectOutput &b )
{
    return a.name < b.name;
}

struct PermanentAffects {
    // viewer is who reads the lines: ch itself, or the master of a charmed ch.
    PermanentAffects(Character *ch, Character *viewer) {
        this->ch = ch;
        this->viewer = viewer;
        my_res = ch->res_flags;
        my_vuln = ch->vuln_flags;
        my_imm = ch->imm_flags;
        my_aff = ch->affected_by;
        my_det = ch->detection;
        my_hgain = ch->heal_gain;
        my_mgain = ch->mana_gain;
        my_beats = ch->mod_beats;
        my_mcost = ch->mod_mana_cost;
    }

    void printAll() const {
        // A master checking a charmed follower sees its permanent bits in the
        // third person. Regen, skill lag and the religion penalty are PC concerns.
        if (viewer != ch) {
            print(_("У %1$C2 иммунитет к"), my_imm, imm_flags, '2');
            print(_("%1$^C1 обладает сопротивляемостью к"), my_res, imm_flags, '3');
            print(_("%1$^C1 уязвим%1$Gо||а к"), my_vuln, imm_flags, '3');
            print(_("%1$^C1 способ%1$Gно|ен|на обнаружить"), my_det, detect_flags, '4');
            print(_("%1$^C1 под воздействием"), my_aff, affect_flags, '2');
            return;
        }

        print(_("У тебя иммунитет к"), my_imm, imm_flags, '2');
        print(_("Ты обладаешь сопротивляемостью к"), my_res, imm_flags, '3');
        print(_("Ты уязвим%1$Gо||а к"), my_vuln, imm_flags, '3');
        print(_("Ты способ%1$Gно|ен|на обнаружить"), my_det, detect_flags, '4');
        print(_("Ты под воздействием"), my_aff, affect_flags, '2');

        if (ch->getProfession()->getFlags().isSet(PROF_DIVINE) && ch->getReligion() == god_none)
            ch->pecho(_("У тебя {rштраф{x на все молитвы, пока ты не выберешь себе {hh1религию{x."));

        if (my_hgain <= -100)
            ch->pecho(_("Твоё здоровье и шаги не восстанавливаются!"));
        else if (my_hgain != 0)
            ch->pecho(_("Твоё здоровье и шаги восстанавливаются на {%s%d%%{x %s."),
                    my_hgain > 0 ? "C" : "r",
                    abs(my_hgain), (my_hgain > 0 ? _("быстрее") : _("медленнее")).getMessage(Player::displayLang(ch)).c_str());

        if (my_mgain <= -100)
            ch->pecho(_("Твоя мана не восстанавливается!"));
        else if (my_mgain != 0)
            ch->pecho(_("Твоя мана восстанавливается на {%s%d%%{x %s."),
                       my_mgain > 0 ? "C" : "r",
                       abs(my_mgain), (my_mgain > 0 ? _("быстрее") : _("медленнее")).getMessage(Player::displayLang(ch)).c_str());

        if (my_beats < SKILL_BEATS_FLOOR)
            ch->pecho(_("Задержки от всех умений у тебя на {C%d%%{x короче (это предел, без него было бы %d%%)."),
                       -SKILL_BEATS_FLOOR, -my_beats);
        else if (my_beats != 0)
            ch->pecho(_("Задержки от всех умений у тебя на {%s%d%%{x %s."),
                       my_beats > 0 ? "r" : "C",
                       abs(my_beats), (my_beats > 0 ? _("длиннее") : _("короче")).getMessage(Player::displayLang(ch)).c_str());

        if (my_mcost < MANA_COST_FLOOR)
            ch->pecho(_("Заклинания и молитвы стоят тебе на {C%d%%{x меньше маны (это предел, без него было бы %d%%)."),
                       -MANA_COST_FLOOR, -my_mcost);
        else if (my_mcost != 0)
            ch->pecho(_("Заклинания и молитвы стоят тебе на {%s%d%%{x %s маны."),
                       my_mcost > 0 ? "r" : "C",
                       abs(my_mcost), (my_mcost > 0 ? _("больше") : _("меньше")).getMessage(Player::displayLang(ch)).c_str());
    }

    // A raw bit already shown as its own affect row leaves the summary line.
    void dropAff(bitstring_t bit) {
        REMOVE_BIT(my_aff, bit);
    }

    bool isSet() const {
        return my_res || my_vuln || my_imm || my_aff || my_det;
    }

    // Will printAll() print anything at all (bits, or the PC-only regen,
    // skill lag and religion lines)? Used for the blank separator line only.
    bool hasOutput() const {
        if (isSet())
            return true;
        if (viewer != ch)
            return false;
        return my_hgain != 0 || my_mgain != 0 || my_beats != 0 || my_mcost != 0
            || (ch->getProfession()->getFlags().isSet(PROF_DIVINE) && ch->getReligion() == god_none);
    }

private:
    void print(const MultiMessage &prefix, const int &my_flags, const FlagTable &my_table, char gcase) const {
        if (my_flags == 0)
            return;

        lang_t lang = Player::displayLang(viewer);
        // imm/res/vuln all read "...до <damage>" in UA, which governs the GENITIVE,
        // so the RU-tuned gcase (dative, for "к") renders the wrong UA case
        // ("вразлив до кислоті" -> should be "кислоти"). RU/EN names are fixed
        // strings (bits.conf) and ignore gcase; only UA declines -> force genitive.
        char gc = (lang == LANG_UA) ? '2' : gcase;
        StringList names = my_table.toStringList(my_flags, gc, lang);
        DLString message = prefix.getMessage(lang) + " " + names.wrap("{Y", "{x").join(", ") + ".";
        viewer->pecho(message.c_str(), ch);
    }

    Character *ch;
    Character *viewer;
    int my_res;
    int my_vuln;
    int my_imm;
    int my_aff;
    int my_det;
    int my_hgain;
    int my_mgain;   
    int my_beats;
    int my_mcost;
};

CMDRUNP( affects )
{
    ostringstream buf;
    list<AffectOutput> output;
    list<AffectOutput>::iterator o;
    int flags = FSHOW_LINES|FSHOW_TIME|FSHOW_COLOR|FSHOW_EMPTY;

    // The display language follows the charmer when the char is charmed.
    Character *viewer = IS_CHARMED(ch) ? ch->master : ch;

    // Keep track of res, vuln, hp/mana gain.
    PermanentAffects permAff(ch, viewer);

    for (auto &paf: ch->affected) {
        if (output.empty( ) || output.back( ).type != paf->type) {
            output.push_back( AffectOutput( paf, viewer ) );
            output.back( ).subject = ch;
        }

        output.back( ).format_affect( paf );
    }

    if (HAS_SHADOW(ch))
        output.push_front( ShadowAffectOutput( ch->getPC( )->shadow, viewer ) );

    // Gear-granted named affects (<affects registry="skill"> and <grant> on worn
    // items) apply through affect_modify / eqAffects and never enter ch->affected,
    // so the loop above misses them: a sanctuary or fly from a worn item read only
    // as a raw flag, never as a listed buff. Synthesize a "постоянно" line for each,
    // deduped against a real affect of the same skill already listed.
    for (int sn: ch->eqAffects.toArray( )) {
        bool already = false;
        for (auto &ao: output)
            if (ao.type == sn) { already = true; break; }
        if (already)
            continue;

        Skill *skill = skillManager->find( sn );
        if (skill == 0)
            continue;

        AffectOutput ao;
        ao.viewer = viewer;
        ao.subject = ch;
        ao.lang = Player::displayLang( viewer );
        ao.type = sn;
        ao.name = skill->getNameFor( viewer );
        ao.duration = -1;               // permanent while the item is worn
        ao.unitMinutes = false;
        ao.negative = skill->isNegative( );  // a gear-granted debuff still reads red
        ao.cooldown = skill->getWebColumn( ) == "cd";

        // Effect lines from the granting items' prototype affects (the same
        // list rebuild_eq_affects reads), or the row is a bare name.
        for (Object *obj = ch->carrying; obj != 0; obj = obj->next_content) {
            if (!obj->wear_loc->givesAffects( ))
                continue;
            for (auto &paf: obj->pIndexData->affected)
                if (paf->type.getElement( ) == skill)
                    gear_affect_lines( ao, paf );
        }

        output.push_back( ao );
    }

    // Raw affect bits with no owning affect (a generated item's haste or curse,
    // race): list each as its own permanent row (red for debuffs) and drop it
    // from the closing "under the effect of" line. Same bit set as the web
    // panel's fallbacks (plug-ins/web/impl.cpp addAffFallbacks). The
    // skill name dedups against a gear-grant row of that skill already listed
    // (eqAffects maps bare stealth bits to their skills).
    static const struct { bitstring_t bit; const char *skill; bool negative; } rawBits[] = {
        { AFF_INVISIBLE,    "invisibility",    false },
        { AFF_IMP_INVIS,    "improved invis",  false },
        { AFF_HIDE,         "hide",            false },
        { AFF_SNEAK,        "sneak",           false },
        { AFF_FLYING,       "fly",             false },
        { AFF_PASS_DOOR,    "pass door",       false },
        { AFF_FADE,         "fade",            false },
        { AFF_CAMOUFLAGE,   "camouflage",      false },
        { AFF_SANCTUARY,    "sanctuary",       false },
        { AFF_PROTECT_EVIL, "protection evil", false },
        { AFF_PROTECT_GOOD, "protection good", false },
        { AFF_REGENERATION, "regeneration",    false },
        { AFF_HASTE,        "haste",           false },
        { AFF_BLIND,        "blindness",       true },
        { AFF_POISON,       "poison",          true },
        { AFF_PLAGUE,       "plague",          true },
        { AFF_CORRUPTION,   "corruption",      true },
        { AFF_FAERIE_FIRE,  "faerie fire",     true },
        { AFF_CHARM,        "charm person",    true },
        { AFF_CURSE,        "curse",           true },
        { AFF_WEAKEN,       "weaken",          true },
        { AFF_SLOW,         "slow",            true },
        { AFF_SCREAM,       "scream",          true },
        { AFF_SLEEP,        "sleep",           true },
        { AFF_BLOODTHIRST,  "bloodthirst",     true },
        { AFF_STUN,         0,                 true },
        { AFF_WEAK_STUN,    0,                 true },
    };
    for (const auto &rb: rawBits) {
        bitstring_t bit = rb.bit;
        if (!IS_AFFECTED( ch, bit ))
            continue;

        bool owned = false;
        for (auto &paf: ch->affected)
            if (paf->bitvector.getTable( ) == &affect_flags && paf->bitvector.isSet( bit )) {
                owned = true;
                break;
            }
        if (owned)
            continue;

        AffectOutput ao;
        ao.viewer = viewer;
        ao.lang = Player::displayLang( viewer );
        ao.type = -2;                   // no skill: never matches a real row
        ao.name = affect_flags.messages( bit, false, '1', ao.lang );
        ao.duration = -1;
        ao.unitMinutes = false;
        ao.negative = rb.negative;

        DLString effect = mal_bit_effect( bit, ao.lang );
        if (!effect.empty( ))
            ao.lines.push_back( effect );

        Skill *skill = rb.skill ? skillManager->findExisting( rb.skill ) : 0;
        bool dup = false;
        for (auto &o: output)
            if (o.name == ao.name || (skill != 0 && o.type == skill->getIndex( ))) {
                dup = true;
                break;
            }
        if (!dup)
            output.push_back( ao );
        permAff.dropAff( bit );
    }

    DLString words = argument;
    for (auto &word: words.split(" ")) {
        if (arg_is( word, "time" ))
            output.sort( __aff_sort_time__ );
        
        if (arg_is( word, "name" ))
            output.sort( __aff_sort_name__ );

        if (arg_is( word, "descend" ))
            output.reverse( );

        if (arg_is( word, "short" ))
            REMOVE_BIT(flags, FSHOW_LINES);

        if (arg_is( word, "nocolor" ))
            REMOVE_BIT(flags, FSHOW_COLOR);

        if (arg_is( word, "noempty" ))
            REMOVE_BIT(flags, FSHOW_EMPTY);
    }

    for (o = output.begin( ); o != output.end( ); o++)
        o->show_affect( buf, flags );

    // Output skill and level bonuses in the end.
    if (!ch->is_npc()) {
        PCharacter *pch = ch->getPC();
        lang_t lang = Player::displayLang(viewer);
        // The joiner glues a skill name to its modifier ("dagger <joiner> 10%").
        // RU/UA read "на"; English needs "by" or it leaks "dagger на 10%".
        const DLString joiner = (lang == LANG_EN) ? " {yby{m " : " {yна{m ";
        StringList learnedSkills;
        StringList learnedGroups = pch->mod_skill_groups.toStringList(lang, joiner);
        StringList levelSkills = pch->mod_level_skills.toStringList(lang, joiner);
        StringList levelGroups = pch->mod_level_groups.toStringList(lang, joiner);

        for ( int sn = 0; sn < skillManager->size( ); sn++) {
            Skill *skill = skillManager->find(sn);
            if (skill->available(pch) && pch->mod_skills[sn] != 0) {
                DLString line = skill->getNameFor(viewer);
                line << joiner << pch->mod_skills[sn];
                learnedSkills.push_back( line );
            }
        }
        if (!learnedSkills.empty())
            buf << _("{yИзменено владение умениями: ").getMessage(lang) << learnedSkills.wrap("{m", "%{y").join(", ") << "." << endl;
        if (!learnedGroups.empty())
            buf << _("{yИзменено владение группами умений: ").getMessage(lang) << learnedGroups.wrap("{m", "%{y").join(", ") << "." << endl;
        if (pch->mod_skill_all != 0)
            buf << _("{yВладение всеми умениями изменено на {m").getMessage(lang) << pch->mod_skill_all << "%{y.{x" << endl;
        if (!levelSkills.empty())
            buf << _("{yИзменен уровень умений: ").getMessage(lang) << levelSkills.wrap("{m", "{y").join(", ") << "." << endl;
        if (!levelGroups.empty())
            buf << _("{yИзменен уровень группы умений: ").getMessage(lang) << levelGroups.wrap("{m", "{y").join(", ") << "." << endl;
        if (pch->mod_level_all != 0)
            buf << _("{yУровень всех умений изменен на {m").getMessage(lang) << pch->mod_level_all << "{y.{x" << endl;
        if (pch->mod_level_spell != 0) {
            // Shown in percent too, like the save lines: what the levels do to a same-level target.
            int lv = pch->mod_level_spell;
            DLString pct = saves_permille_text( saves_edge_permille( lv ) );
            if (lv > 0)
                buf << fmt( 0, _("{yУровень всех заклинаний изменен на {m%1$d{y: цель того же уровня устоит перед ними на {m%2$s%%{y реже.{x").getMessage( lang ).c_str( ), lv, pct.c_str( ) ) << endl;
            else
                buf << fmt( 0, _("{yУровень всех заклинаний изменен на {m%1$d{y: цель того же уровня устоит перед ними на {m%2$s%%{y чаще.{x").getMessage( lang ).c_str( ), lv, pct.c_str( ) ) << endl;
        }
    }

    if (IS_CHARMED(ch)) {
        // A summoned pet disappears when its timer runs out. The timer counts down once
        // per char tick, the same unit as affect durations (shown as hours above).
        DLString lifeLine;
        if (ch->is_npc( ) && ch->timer > 0)
            lifeLine = fmt( 0, _("{yИсчезнет через {m%1$d{y час%1$Iа|ов|ов.{x").getMessage( Player::displayLang( viewer ) ).c_str( ), ch->timer );

        // Raw affected_by/res/imm/detect bits (e.g. fly from worn wings) never
        // enter ch->affected, so they only surface through permAff.
        if (buf.str( ).empty( ) && !permAff.isSet( )) {
            oldact(_("$C1 не находится под действием каких-либо аффектов."), ch->master, 0, ch, TO_CHAR);
            if (!lifeLine.empty( ))
                ch->master->pecho( lifeLine );
            return;
        }

        oldact(_("$C1 находится под действием следующих аффектов:"), ch->master, 0, ch, TO_CHAR);
        bool listed = !buf.str( ).empty( );
        buf << "{x";
        ch->master->send_to( buf );

        // Permanent bits go below the timed affect list.
        if (listed && permAff.isSet( ))
            ch->master->pecho( "" );
        permAff.printAll( );

        if (!lifeLine.empty( ))
            ch->master->pecho( lifeLine );
        return;
    }

    if (buf.str( ).empty( )) {
        if (IS_SET(flags, FSHOW_EMPTY) && !permAff.isSet())
            ch->pecho( _("Ты не находишься под действием каких-либо аффектов.") );
    } 
    else {
        ch->pecho( _("Ты находишься под действием следующих аффектов:") );
        buf << "{x";

        if (!IS_SET(flags, FSHOW_COLOR)) {
            ostringstream showbuf;
            mudtags_convert( buf.str( ).c_str( ), showbuf, TAGS_CONVERT_VIS|TAGS_CONVERT_COLOR|TAGS_ENFORCE_NOCOLOR, ch );
            ch->send_to( showbuf );
        }
        else
            ch->send_to( buf );

        if (permAff.hasOutput( ))
            ch->pecho( "" );
    }

    // Permanent bits (imm/res/vuln/detect, regen) go below the timed affect list.
    permAff.printAll();
}
