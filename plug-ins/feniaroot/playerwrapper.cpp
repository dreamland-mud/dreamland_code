#include <algorithm>
#include "commonattributes.h"
#include "playerwrapper.h"
#include "pcharactermanager.h"
#include "pcharacter.h"
#include "pcharactermemory.h"
#include "inflectedstring.h"
#include "xmlkillingattribute.h"
#include "xmlpvpattribute.h"
#include "pvp.h"
#include "clanrecords.h"
#include "clanmanager.h"
#include "clan.h"
#include "xmlattributestatistic.h"
#include "xmlattributeglobalquest.h"
#include "xmlattributereward.h"
#include "globalquestmanager.h"
#include "player_utils.h"
#include "nativeext.h"
#include "regcontainer.h"
#include "reglist.h"
#include "lex.h"
#include "idcontainer.h"
#include "wrappermanager.h"
#include "subr.h"
#include "schedulerwrapper.h"
#include "characterwrapper.h"
#include "structwrappers.h"
#include "wrap_utils.h"
#include "areaquest.h"
#include "areaquestutils.h"
#include "xmlattributeareaquest.h"
#include "lasthost.h"
#include "lastdevice.h"
#include "hostindex.h"
#include "merc.h"
#include "def.h"

using namespace Scripting;

// Defined in characterwrapper.cpp: the Ukrainian name form the login auto-fill
// derives, or "" to leave the slot alone.
DLString autofill_ua_form(const DLString &uaPad, const DLString &ruPad,
                          const DLString &login, short sex, lang_t baseLang,
                          bool backfill);

NMI_INIT(PlayerWrapper, "Player, персонаж оффлайн или онлайн");

PlayerWrapper::PlayerWrapper(const DLString &n)
                  : name( n )
{
}

Register PlayerWrapper::wrap(const DLString &name)
{
    PCMemoryInterface *player = PCharacterManager::find(name);
    if (!player)
        return Register();
        
    return Register::handler<PlayerWrapper>(player->getName());
}

PCMemoryInterface * PlayerWrapper::getTarget() const
{
    PCMemoryInterface *player = PCharacterManager::find(name);
    if (!player)
        throw Scripting::Exception(name + ": player no longer exists");

    return player;
}

void PlayerWrapper::save() const
{
    PCMemoryInterface *player = getTarget();
    PCharacterManager::saveMemory(player);
}

NMI_INVOKE(PlayerWrapper, api, "(): печатает этот api")
{
    ostringstream buf;
    
    Scripting::traitsAPI<PlayerWrapper>(buf);
    return Scripting::Register(buf.str());
}

NMI_GET(PlayerWrapper, name, "английское имя") 
{
    return getTarget()->getName();
}

NMI_GET(PlayerWrapper, russianName, "русское имя с падежами") 
{
    return getTarget()->getRussianName().getFullForm();
}

NMI_SET(PlayerWrapper, russianName, "русское имя с падежами") 
{
    getTarget()->setRussianName(arg2string(arg));
    save();
}

// Online characters are found as PCharacter, offline ones as PCharacterMemory;
// only those two carry the Ukrainian name and the registration language.
static const InflectedString *player_ua_name(PCMemoryInterface *pci)
{
    if (PCharacter *pc = dynamic_cast<PCharacter *>(pci))
        return &pc->getUkrainianName();
    if (PCharacterMemory *pcm = dynamic_cast<PCharacterMemory *>(pci))
        return &pcm->getUkrainianName();
    return 0;
}

NMI_GET(PlayerWrapper, ukrainianName, "украинское имя с падежами")
{
    const InflectedString *ua = player_ua_name(getTarget());
    return ua ? Register(ua->getFullForm()) : Register("");
}

NMI_SET(PlayerWrapper, ukrainianName, "украинское имя с падежами")
{
    PCMemoryInterface *pci = getTarget();
    if (PCharacter *pc = dynamic_cast<PCharacter *>(pci))
        pc->setUkrainianName(arg2string(arg));
    else if (PCharacterMemory *pcm = dynamic_cast<PCharacterMemory *>(pci))
        pcm->setUkrainianName(arg2string(arg));
    else
        return;
    save();
}

NMI_GET(PlayerWrapper, englishName, "английская форма имени, как ее видят EN-зрители; пусто -- транслит логина при входе")
{
    PCMemoryInterface *pci = getTarget();
    if (PCharacter *pc = dynamic_cast<PCharacter *>(pci))
        return Register(pc->getEnglishName());
    if (PCharacterMemory *pcm = dynamic_cast<PCharacterMemory *>(pci))
        return Register(pcm->getEnglishName());
    return Register("");
}

NMI_SET(PlayerWrapper, englishName, "английская форма имени, как ее видят EN-зрители; пусто -- транслит логина при входе")
{
    PCMemoryInterface *pci = getTarget();
    if (PCharacter *pc = dynamic_cast<PCharacter *>(pci))
        pc->setEnglishName(arg2string(arg));
    else if (PCharacterMemory *pcm = dynamic_cast<PCharacterMemory *>(pci))
        pcm->setEnglishName(arg2string(arg));
    else
        return;
    save();
}

NMI_INVOKE(PlayerWrapper, autofillUaName, "(): разовый бекфил украинской формы имени (онлайн или оффлайн), как при входе в игру, плюс замена старых копий русской формы; true, если форма записана")
{
    PCMemoryInterface *pci = getTarget();
    PCharacter *pc = dynamic_cast<PCharacter *>(pci);
    PCharacterMemory *pcm = dynamic_cast<PCharacterMemory *>(pci);
    if (!pc && !pcm)
        return Register(false);

    DLString ua = player_ua_name(pci)->getFullForm();
    lang_t base = pc ? pc->getBaseLang() : pcm->getBaseLang();
    DLString form = autofill_ua_form(ua, pci->getRussianName().getFullForm(),
                                     pci->getName(), pci->getSex(), base, true);
    if (form.empty() || form == ua)
        return Register(false);

    if (pc)
        pc->setUkrainianName(form);
    else
        pcm->setUkrainianName(form);
    save();
    return Register(true);
}

NMI_GET(PlayerWrapper, clan, "клан (структура .Clan)")
{
    return ClanWrapper::wrap(getTarget()->getClan()->getName());
}

NMI_SET(PlayerWrapper, clan, "клан (структура .Clan)")
{
    getTarget()->setClan(wrapper_cast<ClanWrapper>(arg)->name);
    save();
}

NMI_GET(PlayerWrapper, petition, "петиция в клан (структура .Clan)")
{
    return ClanWrapper::wrap(getTarget()->getPetition()->getName());
}

NMI_SET(PlayerWrapper, petition, "петиция в клан (структура .Clan)")
{
    getTarget()->setPetition(wrapper_cast<ClanWrapper>(arg)->name);
    save();
}

static int arg2bounded(int value, int lower, int upper)
{
    if (value < lower || value > upper)
        throw Scripting::Exception("value out of range");
    return value;
}

NMI_GET(PlayerWrapper, clanLevel, "клановый уровень, число от 0 до 8")
{
    return getTarget()->getClanLevel();
}

NMI_SET(PlayerWrapper, clanLevel, "клановый уровень, число от 0 до 8")
{
    getTarget()->setClanLevel(arg2bounded(arg2number(arg), 0, 8));
    save();
}

NMI_GET(PlayerWrapper, clanOffice, "должность в клане после реформы: leader, recruiter или пустая строка")
{
    return clan_office(getTarget());
}

NMI_SET(PlayerWrapper, clanOffice, "должность в клане после реформы: leader, recruiter или пустая строка")
{
    DLString error = clan_set_office(getTarget(), arg2string(arg));
    if (!error.empty())
        throw Scripting::Exception(error);
}

/** Clan records are for mortals in real clans only. */
static void check_clan_record_target(PCMemoryInterface *pcm, const Clan &clan)
{
    if (pcm->get_trust() >= LEVEL_IMMORTAL)
        throw Scripting::Exception("immortals are honorary patrons and keep no clan records");
    if (!clan_is_real(clan))
        throw Scripting::Exception(clan.getName() + " is not a clan one can belong to");
}

/** The record of the player's current clan, created on demand. */
static XMLClanRecord * current_clan_record(PCMemoryInterface *pcm)
{
    check_clan_record_target(pcm, *pcm->getClan());

    XMLClanRecord *rec = clan_record(pcm, pcm->getClan()->getName(), true);
    if (!rec)
        throw Scripting::Exception("clanrec attribute is held by another type");
    return rec;
}

NMI_GET(PlayerWrapper, clanTenure, "стаж в текущем клане, часов настоящего игрового времени")
{
    PCMemoryInterface *pcm = getTarget();
    return (int)(clan_tenure(pcm, pcm->getClan()->getName()) / 3600);
}

NMI_SET(PlayerWrapper, clanTenure, "стаж в текущем клане, часов настоящего игрового времени")
{
    PCMemoryInterface *pcm = getTarget();
    XMLClanRecord *rec = current_clan_record(pcm);

    rec->tenure.setValue((long)arg2bounded(arg2number(arg), 0, 100000) * 3600);
    // Count on from now, the old stamp belongs to the value just overwritten.
    PCharacter *pc = pcm->getPlayer();
    rec->since.setValue(pc ? pc->age.getTrueTime() : -1);
    save();
}

NMI_GET(PlayerWrapper, clanDonated, "кп, внесенные в текущий клан в счет следующего ранга")
{
    XMLClanRecord *rec = clan_record(getTarget(), getTarget()->getClan()->getName(), false);
    return rec ? rec->donated.getValue() : 0;
}

NMI_SET(PlayerWrapper, clanDonated, "кп, внесенные в текущий клан в счет следующего ранга")
{
    current_clan_record(getTarget())->donated.setValue(arg2bounded(arg2number(arg), 0, 1000000));
    save();
}

NMI_INVOKE(PlayerWrapper, clanRecord, "(clan): запись о клане -- rank (замороженный), tenure (часы), donated, totalDonated (всего qp за все время), office -- или null")
{
    DLString clanName = argnum2string(args, 1);
    XMLClanRecord *rec = clan_record(getTarget(), clanName, false);
    if (!rec)
        return Register();

    Register recReg = Register::handler<IdContainer>();
    IdContainer *r = recReg.toHandler().getDynamicPointer<IdContainer>();

    r->setField(IdRef("rank"), rec->rank.getValue());
    r->setField(IdRef("tenure"), (int)(clan_tenure(getTarget(), clanName) / 3600));
    r->setField(IdRef("donated"), rec->donated.getValue());
    r->setField(IdRef("office"), rec->office.getValue());
    r->setField(IdRef("totalDonated"), (int)rec->totalDonated.getValue());
    return recReg;
}

NMI_INVOKE(PlayerWrapper, clanNotice, "(msg): клановое сообщение игроку -- сразу, если онлайн, иначе при следующем входе; можно с тегами {lE..{lR..{lU..{lx")
{
    DLString msg = args2string(args);
    if (msg.empty())
        throw Scripting::Exception("empty clan notice");
    clan_notice(getTarget(), msg);
    return Register();
}

NMI_INVOKE(PlayerWrapper, setClanRecord, "(clan, rank, tenureHours): задать замороженный ранг и стаж для клана, в котором игрок сейчас не состоит")
{
    PCMemoryInterface *pcm = getTarget();
    const Clan *found = clanManager->findExisting(argnum2string(args, 1));
    if (!found)
        throw Scripting::Exception("no such clan");
    const Clan &clan = *found;

    check_clan_record_target(pcm, clan);

    if (pcm->getClan() == clan)
        throw Scripting::Exception("player is in this clan now: use clanLevel and clanTenure");

    XMLClanRecord *rec = clan_record(pcm, clan.getName(), true);
    if (!rec)
        throw Scripting::Exception("clanrec attribute is held by another type");

    rec->rank.setValue(arg2bounded(argnum2number(args, 2), 0, 8));
    rec->tenure.setValue((long)arg2bounded(argnum2number(args, 3), 0, 100000) * 3600);
    rec->since.setValue(-1);
    rec->office.setValue(DLString::emptyString);
    save();
    return Register();
}

NMI_GET(PlayerWrapper, profession, "класс (структура .Profession)")
{
    return Register::handler<ProfessionWrapper>(getTarget()->getProfession()->getName());
}

NMI_SET(PlayerWrapper, profession, "класс (структура .Profession)")
{
    getTarget()->setProfession(wrapper_cast<ProfessionWrapper>(arg)->name);
    save();
}

NMI_GET(PlayerWrapper, religion, "религия (структура .Religion)")
{
    return Register::handler<ReligionWrapper>(getTarget()->getReligion()->getName());
}

NMI_SET(PlayerWrapper, religion, "религия (структура .Religion)")
{
    getTarget()->setReligion(wrapper_cast<ReligionWrapper>(arg)->name);
    save();
}

NMI_GET(PlayerWrapper, hometown, "родной город (структура .Hometown)")
{
    return Register::handler<HometownWrapper>(getTarget()->getHometown()->getName());
}

NMI_SET(PlayerWrapper, hometown, "родной город (структура .Hometown)")
{
    getTarget()->setHometown(wrapper_cast<HometownWrapper>(arg)->name);
    save();
}

NMI_GET(PlayerWrapper, race, "раса (структура .Race)")
{
    return RaceWrapper::wrap(getTarget()->getRace()->getName());
}

NMI_SET(PlayerWrapper, race, "раса (структура .Race)")
{
    getTarget()->setRace(wrapper_cast<RaceWrapper>(arg)->name);
    save();
}

NMI_GET(PlayerWrapper, level, "настоящий уровень")
{
    return getTarget()->getLevel();
}

NMI_SET(PlayerWrapper, level, "настоящий уровень")
{
    getTarget()->setLevel(arg2number(arg, 1, MAX_LEVEL));
    save();
}

NMI_GET(PlayerWrapper, remorts, "структура с ремортами")
{
    PCMemoryInterface *player = getTarget();
    Register remortsReg = Register::handler<IdContainer>();
    IdContainer *remorts = remortsReg.toHandler().getDynamicPointer<IdContainer>();
    RegList::Pointer lifes(NEW);

    for (auto r: player->getRemorts()) {
        Register lifeReg = Register::handler<IdContainer>();
        IdContainer *life = lifeReg.toHandler().getDynamicPointer<IdContainer>();

        life->setField(IdRef("race"), r.race);
        life->setField(IdRef("class"), r.classCh);
        life->setField(IdRef("time"), (int)r.time);
        life->setField(IdRef("bonus"), r.bonus.getValue());

        lifes->push_back(lifeReg);
    }

    remorts->setField(IdRef("lifes"), ::wrap(lifes));
    remorts->setField(IdRef("pretitle"), player->getRemorts().pretitle.getValue());
    remorts->setField(IdRef("hp"), player->getRemorts().hp.getValue());
    remorts->setField(IdRef("mana"), player->getRemorts().mana.getValue());
    remorts->setField(IdRef("level"), player->getRemorts().level.getValue());
    remorts->setField(IdRef("owners"), player->getRemorts().owners.getValue());

    for (int i = 0; i < stat_table.size; i++) {
        remorts->setField(IdRef(stat_table.fields[i].name), player->getRemorts().stats[i].getValue());
    }

    return remortsReg;
}

NMI_GET(PlayerWrapper, sex, "пол (таблица .tables.sex_table)")
{
    return getTarget()->getSex();
}

NMI_SET(PlayerWrapper, sex, "пол (таблица .tables.sex_table)")
{
    getTarget()->setSex(arg2flag(arg, sex_table));
    save();
}

NMI_GET(PlayerWrapper, alignment, "натура, от -1000 до 1000")
{
    return getTarget()->getAlignment();
}

NMI_SET(PlayerWrapper, alignment, "натура, от -1000 до 1000")
{
    getTarget()->setAlignment(arg2number(arg, ALIGN_EVIL, ALIGN_GOOD));
    save();
}

NMI_GET(PlayerWrapper, ethos, "этос")
{
    return getTarget()->getEthos();
}

NMI_SET(PlayerWrapper, ethos, "этос")
{
    getTarget()->setEthos(arg2flag(arg, ethos_table));
    save();
}

NMI_GET(PlayerWrapper, description, "описание персонажа")
{
    return getTarget()->getDescription(LANG_DEFAULT);
}

NMI_SET(PlayerWrapper, description, "описание персонажа")
{
    getTarget()->setDescription(arg2string(arg), LANG_DEFAULT);
    save();
}

NMI_GET(PlayerWrapper, title, "титул персонажа")
{
    return getTarget()->getTitle();
}

NMI_SET(PlayerWrapper, title, "титул персонажа")
{
    getTarget()->setTitle(arg2string(arg));
    save();
}

NMI_GET(PlayerWrapper, pretitle, "предтитул персонажа")
{
    return getTarget()->getPretitle();
}

NMI_SET(PlayerWrapper, pretitle, "предтитул персонажа")
{
    getTarget()->setPretitle(arg2string(arg));
    save();
}

NMI_GET(PlayerWrapper, russianPretitle, "русский предтитул персонажа")
{
    return getTarget()->getRussianPretitle();
}

NMI_SET(PlayerWrapper, russianPretitle, "русский предтитул персонажа")
{
    getTarget()->setRussianPretitle(arg2string(arg));
    save();
}

NMI_GET(PlayerWrapper, parsedTitle, "титул персонажа как мы его видим")
{
    return Player::title(getTarget());
}

NMI_INVOKE(PlayerWrapper, parsedTitleFor, "(viewer): титул как его видит зритель viewer -- auto-титул в языке зрителя, custom-титул как задан")
{
    return Player::title(getTarget(), Player::displayLang(arg2character(get_unique_arg(args))));
}

NMI_GET(PlayerWrapper, questpoints, "квестовые очки")
{
    return getTarget()->getQuestPoints();
}

NMI_SET(PlayerWrapper, questpoints, "квестовые очки")
{
    getTarget()->setQuestPoints(arg2number(arg));
    save();
}

NMI_GET(PlayerWrapper, trust, "уровень привилегий")
{
    return getTarget()->get_trust();
}

NMI_GET(PlayerWrapper, lastAccessHost, "последний IP адрес")
{
    return getTarget()->getLastAccessHost();
}

NMI_GET(PlayerWrapper, lastAccessTime, "время (в секундах) последнего захода в мир")
{
    return (int)getTarget()->getLastAccessTime().getTime();
}

NMI_GET(PlayerWrapper, created, "время (в секундах) создания персонажа, 0 если неизвестно")
{
    return (int)getTarget()->getCreated();
}

NMI_GET(PlayerWrapper, playedHours, "сыграно часов в текущей жизни")
{
    return getTarget()->getPlayedHours();
}

NMI_GET(PlayerWrapper, online, "true если персонаж в мире")
{
    return getTarget()->isOnline();
}

NMI_INVOKE(PlayerWrapper, hasAttribute, "(attr): true если установлен аттрибут с именем attr")
{
    return getTarget()->getAttributes().isAvailable(args2string(args));
}

NMI_INVOKE(PlayerWrapper, eraseAttribute, "(attr): удаляет аттрибут с именем attr")
{
    getTarget()->getAttributes().eraseAttribute(args2string(args));
    save();
    return Register();
}

NMI_INVOKE(PlayerWrapper, setAttribute, "(name, value[, save]): строковый аттрибут name = value (перезаписывает), работает и для офлайн-персонажа; save=false -- без сохранения профиля (по умолчанию сохраняет)")
{
    DLString name = argnum2string(args, 1);
    DLString value = argnum2string(args, 2);
    bool doSave = args.size() < 3 || argnum(args, 3).toBoolean();
    if (name.empty())
        throw Scripting::Exception("attribute name is empty");

    XMLAttributes &attrs = getTarget()->getAttributes();
    // getAttr on an attribute of another type casts to null: refuse instead.
    if (attrs.isAvailable(name) && !attrs.findAttr<XMLStringAttribute>(name))
        throw Scripting::Exception("Attribute " + name + " is not a string attribute");

    attrs.getAttr<XMLStringAttribute>(name)->setValue(value);
    if (doSave)
        save();
    return Register();
}

NMI_INVOKE(PlayerWrapper, attribute, "(name): вернуть аттрибут с данным именем, в виде строки или структуры, либо null")
{
    DLString name = args2string(args);
    PCMemoryInterface *player = getTarget();

    if (!player->getAttributes().isAvailable(name))
        return Register();

    XMLAttribute::Pointer attr = player->getAttributes().find(name)->second;
    return attr->toRegister();
}

// One of a player's keyed int maps (address or device id -> count or unix
// time) as a Fenia container; empty when the player has no such attribute.
template <typename Attr, typename Rows>
static Register attr_rows_register(PCMemoryInterface *player, const char *attrName, Rows rows)
{
    Register reg = Register::handler<RegContainer>();
    RegContainer *container = reg.toHandler().getDynamicPointer<RegContainer>();

    auto attr = player->getAttributes().template findAttr<Attr>(attrName);
    if (!attr)
        return reg;

    for (auto &row: rows(*attr))
        container->setField(row.first, (int)row.second.getValue());

    return reg;
}

NMI_GET(PlayerWrapper, ips, "массив (.Array), ключ - IP адес, значение - количество заходов")
{
    return attr_rows_register<XMLAttributeLastHost>(getTarget(), "lasthost",
            [](const XMLAttributeLastHost *a) -> const XMLAttributeLastHost::Hosts & { return a->getHosts(); });
}

NMI_GET(PlayerWrapper, ipsSeen, "array (.Array): key = IP address, value = when it was last used (unix time); addresses with no date are left out")
{
    return attr_rows_register<XMLAttributeLastHost>(getTarget(), "lasthost",
            [](const XMLAttributeLastHost *a) -> const XMLAttributeLastHost::Dates & { return a->getSeen(); });
}

NMI_GET(PlayerWrapper, devicesSeen, "array (.Array): key = web client device id, value = when it was last used (unix time); ids with no date are left out")
{
    return attr_rows_register<XMLAttributeDevices>(getTarget(), "devices",
            [](const XMLAttributeDevices *a) -> const XMLAttributeDevices::Dates & { return a->getSeen(); });
}

NMI_GET(PlayerWrapper, alts, "массив (.Array), ключ - IP, значение - Array из имен альтов и количества их заходов с этого IP")
{
    PCMemoryInterface *player = getTarget();
    Register altsReg = Register::handler<RegContainer>();
    RegContainer *alts = altsReg.toHandler().getDynamicPointer<RegContainer>();

    auto myLastHostAttr = player->getAttributes().findAttr<XMLAttributeLastHost>("lasthost");  
    if (!myLastHostAttr)
        return altsReg;
        
    std::map<DLString, std::map<DLString, int> > loginsByHostByPlayer;

    // For each address of the target, how many times every other char logged in from it.
    for (const auto &h: myLastHostAttr->getHosts()) {
        const DLString &host = h.first;

        for (const auto &alt: HostIndex::hostLogins(host))
            if (!(alt.first ^ player->getName()))
                loginsByHostByPlayer[host][alt.first] += alt.second;
    }

    // Populate Fenia array
    for (const auto &lhp: loginsByHostByPlayer) {
        Register loginsByPlayerReg = Register::handler<RegContainer>();
        RegContainer *loginsByPlayerContainer = loginsByPlayerReg.toHandler().getDynamicPointer<RegContainer>();
        
        const DLString &altHost = lhp.first;
        const auto &loginsByPlayer = lhp.second;

        for (const auto &lp: loginsByPlayer) {
            const DLString &altName = lp.first;
            int altLogins = lp.second;
            loginsByPlayerContainer->setField(altName, altLogins);
        }

        alts->setField(altHost, loginsByPlayerReg);
    }

    return altsReg;
}

NMI_GET(PlayerWrapper, start_room, "vnum комнаты, в которой зайдут в мир")
{
    return getTarget()->getStartRoom();
}

NMI_SET(PlayerWrapper, start_room, "vnum комнаты, в которой зайдут в мир")
{
    getTarget()->setStartRoom(arg2number(arg, 1, 1000000));
    save();
}

NMI_GET(PlayerWrapper, killed, "статистика убийств мобов")
{
    PCMemoryInterface *player = getTarget();
    auto killingAttr = player->getAttributes().getAttr<XMLKillingAttribute>("killed");
    return killingAttr->toRegister();
}

NMI_GET(PlayerWrapper, pvp, "засчитанные убийства игроков (для правил вступления в кланы): kills, unique, victims")
{
    XMLPvpAttribute::Pointer attr = getTarget()->getAttributes().findAttr<XMLPvpAttribute>("pvp");
    if (attr)
        return attr->toRegister();

    XMLPvpAttribute::Pointer empty(NEW);
    return empty->toRegister();
}

NMI_INVOKE(PlayerWrapper, pvpSeed, "(victimName, time): засчитать прошлое убийство из лога ПК с теми же фильтрами, true если засчитано")
{
    PCMemoryInterface *victim = PCharacterManager::find(argnum2string(args, 1));
    if (!victim)
        return Register(false);

    if (!pvp_seed_kill(getTarget(), victim, argnum2number(args, 2)))
        return Register(false);

    save();
    return Register(true);
}

NMI_GET(PlayerWrapper, loyalty, "лояльность по отношению к закону")
{
    return getTarget()->getLoyalty();
}

NMI_SET(PlayerWrapper, loyalty, "лояльность по отношению к закону")
{
    getTarget()->setLoyalty(arg2number(arg));
    save();
}

NMI_GET(PlayerWrapper, gquest, "статистика побед в глобальных квестах")
{
    PCMemoryInterface *player = getTarget();
    auto statAttr = player->getAttributes().findAttr<XMLAttributeStatistic>("gquest");
    if (!statAttr)
        return Register();
    return statAttr->toRegister(player, "gquest");
}

NMI_GET(PlayerWrapper, quest, "статистика побед в авто квестах")
{
    PCMemoryInterface *player = getTarget();
    auto statAttr = player->getAttributes().findAttr<XMLAttributeStatistic>("questdata");
    if (!statAttr)
        return Register();
    return statAttr->toRegister(player, "questdata");
}

NMI_GET(PlayerWrapper, aquest, "статистика побед в арийных квестах, без учета квестов онбординга")
{
    PCMemoryInterface *player = getTarget();
    Register victoryReg = Register::handler<IdContainer>();
    IdContainer *victory = victoryReg.toHandler().getDynamicPointer<IdContainer>();
    int victoriesThisLife = 0;
    int victoriesTotal = 0;
    int availableThisLife = 0;
    int availableTotal = 0;

    for (auto &q: areaQuests) {
        AreaQuest *quest = q.second;

        if (quest->flags.isSet(AQUEST_ONBOARDING))
            continue;

        availableTotal++;

        AreaQuestData &qdata = aquest_data(player, quest->vnum.toString());

        // A quest won this life always counts. Otherwise it must still be
        // reachable: mutually exclusive ones (one craft per life) drop out
        // once the choice is made.
        if (qdata.thisLife > 0
            || (aquest_can_participate_ever(player, quest)
                && !aquest_closed_this_life(player, quest)))
            availableThisLife++;

        if (qdata.total > 0)
            victoriesTotal++;

        if (qdata.thisLife > 0)
            victoriesThisLife++;
    }

    victory->setField(IdRef("victoriesTotal"), victoriesTotal);
    victory->setField(IdRef("victoriesThisLife"), victoriesThisLife);
    victory->setField(IdRef("availableTotal"), availableTotal);
    victory->setField(IdRef("availableThisLife"), availableThisLife);

    return victoryReg;
}

NMI_GET(PlayerWrapper, attributes, "Array всех аттрибутов, ключ - имя аттрибута, значение - Map с полями аттрибута либо пустая строка")
{
    PCMemoryInterface *player = getTarget();
    return player->getAttributes().toRegister();
}

NMI_GET(PlayerWrapper, newbie, "true если нет ремортов, <50 квестов")
{
    PCMemoryInterface *player = getTarget();
    return Player::isNewbie(player);
}

NMI_GET(PlayerWrapper, player, "экземпляр персонажа, если online, иначе null")
{
    PCMemoryInterface *pci = getTarget();
    PCharacter *player = pci->getPlayer();
    if (player)
        return ::wrap(player);
    else
        return Register();
}

NMI_INVOKE(PlayerWrapper, restring, "(skill,key,names,short,long,extra): установить аттрибут для рестринга результатов заклинаний")
{
    PCMemoryInterface *pci = getTarget();

    args2restringAttribute(args, pci);
    save();

    return Register();
}

// getAttr on an attribute of another type casts to null: refuse instead.
static void gquest_attr_check(XMLAttributes &attrs)
{
    if (attrs.isAvailable("gquest") && !attrs.findAttr<XMLAttributeGlobalQuest>("gquest"))
        throw Scripting::Exception("gquest attribute is held by another type");
}

NMI_INVOKE(PlayerWrapper, gqReward, "(id, gold, qp, exp, practice, reasonEn, reasonRu, reasonUa): награда глобального квеста id, как у встроенных gquest: сразу, если онлайн, иначе при входе; учитывает gquest noexp")
{
    PCMemoryInterface *pcm = getTarget();
    XMLReward r;

    r.id = argnum2string(args, 1);
    if (r.id.getValue().empty())
        throw Scripting::Exception("empty gquest id");

    r.gold = arg2bounded(argnum2number(args, 2), 0, 100000);
    r.qpoints = arg2bounded(argnum2number(args, 3), 0, 5000);
    r.experience = arg2bounded(argnum2number(args, 4), 0, 1000000);
    r.practice = arg2bounded(argnum2number(args, 5), 0, 50);
    r.reason[LANG_EN] = argnum2string(args, 6);
    r.reason[LANG_RU] = argnum2string(args, 7);
    r.reason[LANG_UA] = argnum2string(args, 8);

    XMLAttributes &attrs = pcm->getAttributes();
    if (attrs.isAvailable("reward") && !attrs.findAttr<XMLAttributeReward>("reward"))
        throw Scripting::Exception("reward attribute is held by another type");
    gquest_attr_check(attrs);

    GlobalQuestManager::rewardChar(pcm, r);
    return Register();
}

NMI_INVOKE(PlayerWrapper, gqVictory, "(id): засчитать победу в глобальном квесте id (whois, достижения), онлайн или оффлайн")
{
    PCMemoryInterface *pcm = getTarget();
    DLString id = argnum2string(args, 1);
    if (id.empty())
        throw Scripting::Exception("empty gquest id");

    XMLAttributes &attrs = pcm->getAttributes();
    gquest_attr_check(attrs);

    attrs.getAttr<XMLAttributeGlobalQuest>("gquest")->rememberVictory(id);
    save();
    return Register();
}

NMI_INVOKE(PlayerWrapper, gqSetVictories, "(id, n): выставить число побед в глобальном квесте id ровно в n (как gquest set), онлайн или оффлайн")
{
    PCMemoryInterface *pcm = getTarget();
    DLString id = argnum2string(args, 1);
    if (id.empty())
        throw Scripting::Exception("empty gquest id");

    int count = argnum2number(args, 2);
    if (count < 0)
        throw Scripting::Exception("negative gquest victory count");

    XMLAttributes &attrs = pcm->getAttributes();
    gquest_attr_check(attrs);

    attrs.getAttr<XMLAttributeGlobalQuest>("gquest")->setVictories(id, count);
    save();
    return Register();
}

NMI_GET(PlayerWrapper, gqNoExp, "true, если игрок отказался от опыта в наградах глобальных квестов (gquest noexp)")
{
    XMLAttributes &attrs = getTarget()->getAttributes();
    gquest_attr_check(attrs);

    XMLAttributeGlobalQuest::Pointer attr = attrs.findAttr<XMLAttributeGlobalQuest>("gquest");
    return Register(attr && attr->getNoExp());
}

NMI_SET(PlayerWrapper, gqNoExp, "true, если игрок отказался от опыта в наградах глобальных квестов (gquest noexp)")
{
    XMLAttributes &attrs = getTarget()->getAttributes();
    gquest_attr_check(attrs);

    attrs.getAttr<XMLAttributeGlobalQuest>("gquest")->setNoExp(arg.toBoolean());
    save();
}
