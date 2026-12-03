#include "character.h"
#include "commandtemplate.h"
#include "areahelp.h"
#include "websocketrpc.h"
#include "areabehaviorplugin.h"
#include "comm.h"
#include "act.h"
#include "dl_strings.h"
#include "merc.h"
#include "def.h"
#include "l10n.h"

CMDRUNP( areas )
{
    ostringstream buf, areaBuf, clanBuf, mansionBuf;
    int acnt = 0, ccnt = 0, mcnt = 0;
    int minLevel, maxLevel, level;
    DLString arguments( argument ), args, arg1, arg2;
    
    arguments.stripWhiteSpace( );
    level = minLevel = maxLevel = -1;
    args = arguments;
    arg1 = arguments.getOneArgument( );
    arg2 = arguments.getOneArgument( );
    
    if (!arg1.empty( ) && !arg2.empty( ) && arg1.isNumber( ) != arg2.isNumber( )) {
        ch->pecho( _("Использование: \r\n"
                     "зоны [<уровень> | <мин.уровень> <макс.уровень> | <название>]") );
        return;
    }
    
    try {
        if (arg1.isNumber( )) {
            level = minLevel = arg1.toInt( );
            args.clear( );
        }

        if (arg2.isNumber( )) {
            level = -1;
            maxLevel = arg2.toInt( );
            args.clear( );
            if (minLevel > maxLevel)
                std::swap( minLevel, maxLevel );
        }
    } catch (const ExceptionBadType & ) {
        ch->pecho(_("Уровень зоны указан неверно."));
        return;
    }
    
    if (level != -1)
        buf << fmt(ch, _("{YЗоны Мира Мечты для уровня %1$d:{x"), level) << endl;
    else if (!args.empty( ))
        buf << fmt(ch, _("{YНайдены зоны: {x")) << endl;
    else if (minLevel != -1 && maxLevel != -1)
        buf << fmt(ch, _("{YЗоны Мира Мечты для уровней %1$d - %2$d:{x"), minLevel, maxLevel) << endl;
    else
        buf << fmt(ch, _("{YВсе зоны Мира Мечты: {x")) << endl;
    
    buf << fmt(ch, _("Название                Сложность        Название                Сложность")) << endl
        << "-------------------------------------------------------------------------------" << endl;

    WebList web(ch, "areas");

    for(auto &pArea: areaIndexes) {

        if (IS_SET(pArea->area_flag, AREA_HIDDEN|AREA_SYSTEM)) 
            continue;
        
        // Filter areas by level or level range.
        if (level != -1) {
            if (pArea->low_range > level || pArea->high_range < level)
                continue;
        }
        else if (minLevel != -1 && maxLevel != -1) {
            // Any overlap with the range counts, but all-level areas (1-100 or
            // no levels at all) would match every query and drown the list.
            if (pArea->low_range > maxLevel || pArea->high_range < minLevel)
                continue;
            if (!area_has_levels(pArea)
                || (pArea->low_range <= 1 && pArea->high_range >= LEVEL_MORTAL))
                continue;
        }

        // Filter areas by name.
        if (!args.empty( )) {
            if (!pArea->name.matchesUnstrict(args) && !pArea->altname.matchesUnstrict(args))
                continue;
        }
        
        bool isMansion = area_is_mansion(pArea);
        bool isClan = area_is_clan(pArea);    

        // A level query is about leveling zones: clan halls and suburbs
        // have no levels worth showing there.
        if ((level != -1 || (minLevel != -1 && maxLevel != -1)) && (isMansion || isClan))
            continue;
        ostringstream &str =  isMansion ? mansionBuf : isClan ? clanBuf : areaBuf;
        int &cnt = isMansion ? mcnt : isClan ? ccnt : acnt;
        const char *nameFmt = (isMansion || isClan) ? "%-40.40s " : "%-23.23s ";

        // Make area name a clickable link to area help, if present.
        int hid = area_helpid(pArea);

        if (web.active()) {
            DLString label = pArea->getName(viewerLang(ch));
            if (!isClan && !isMansion) {
                if (area_has_levels(pArea))
                    label << ", " << pArea->low_range << "-" << pArea->high_range;
                label << ", " << area_danger_short(pArea, ch);
            }
            int row = web.row(label, hid > 0 ? DLString(hid) : DLString::emptyString);
            if (area_has_levels(pArea)) {
                web.data(row, "low", pArea->low_range);
                web.data(row, "high", pArea->high_range);
            }
            if (hid > 0)
                web.action(row, "help", "help " + DLString(hid));
        }
        if (hid > 0) {
            DLString aname = pArea->getName(viewerLang(ch));
            str << fmt(ch, web_cmd(ch, "help " + DLString(hid), nameFmt).c_str(), aname.colourStrip().c_str());
        } else {
            str << fmt(ch, nameFmt, pArea->getName(viewerLang(ch)).c_str());
        }

        // For normal areas, display level range and danger level.
        if (!isClan && !isMansion) {
            DLString levels;
            if (area_has_levels(pArea))
                levels << pArea->low_range << "-" << pArea->high_range;
            str << fmt(ch, "%7s", levels.c_str());            

            DLString danger = area_danger_short(pArea, ch);
            str << " " << fmt(ch, "%6s   ", danger.c_str());
        }

        if (++cnt % 2 == 0)
            str << endl;
    }

    if (acnt + ccnt + mcnt > 0)
        web.send();

    if (acnt + ccnt + mcnt == 0) {
        ostringstream errbuf;

        errbuf << fmt(ch, _("Не найдено ни одной зоны"));
        if (!args.empty())
            errbuf << fmt(ch, _(", содержащей '%1$s' в названии"), args.c_str());
        else if (level != -1)
            errbuf << fmt(ch, _(" для уровня %1$d"), level);
        else if (maxLevel != -1 && minLevel != -1)
            errbuf << fmt(ch, _(" для диапазона уровней %1$d-%2$d"), minLevel, maxLevel);
        errbuf << "." << endl
               << fmt(ch, _("Используй команду {hc{yзоны{x для полного списка.")) << endl;
               
        ch->send_to(errbuf);
        return;
    }

    if (!areaBuf.str().empty()) { 
        buf << areaBuf.str();
        if (acnt % 2)
            buf << endl;
    }

    if (!clanBuf.str().empty()) {
        buf << endl << fmt(ch, _("{yКлановые территории:{x")) << endl << clanBuf.str();
        if (ccnt % 2)
            buf << endl;
    }

    if (!mansionBuf.str().empty()) {
        buf << endl << fmt(ch, _("{yПригороды под застройку:{x")) << endl << mansionBuf.str();
        if (mcnt % 2)
            buf << endl;
    }
    buf << endl << fmt(ch, _("Подробнее о каждой зоне читай в {Wсправка {Dназвание зоны{x, например {y{hcсправка мидгаард{x.")) << endl;
    page_to_char( buf.str( ).c_str( ), ch );        
}


