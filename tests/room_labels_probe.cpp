#include "../src/localization_pack.h"
#include <cassert>
#include <fstream>
#include <iostream>
using namespace RoomLabels;
namespace L = LocalizationPack;
using J = L::Json;
struct Mock
{
    Word base = 0x140000000, slots[27]{};
    int fail = -1, foreign = -1, writes = 0;
    bool ok = true, allow = true;
    std::array<int, 8> cells{1, 0, 1, 0, 0, 2, 0, 2};
    int fieldWrites = 0, fieldChecks = 0;
    bool page = true, race = false, late = false;
    bool fieldAccessible()
    {
        ++fieldChecks;
        return page;
    }
    int cell(unsigned i)
    {
        return cells.at(i);
    }
    bool swapField(int old, int next)
    {
        if (race)
            cells[1] = 7;
        if (!page || cells[1] != old)
            return false;
        cells[1] = next;
        ++fieldWrites;
        if (late)
            cells[5] = 7;
        return true;
    }
    Mock()
    {
        for (int i = 0; i < 27; i++)
            slots[i] = base + text[i / 3];
    }
    bool accessible()
    {
        return allow;
    }
    bool valid()
    {
        return ok && allow;
    }
    Word read(unsigned i)
    {
        assert(i < 27 && allow);
        return slots[i];
    }
    bool swap(unsigned i, Word old, Word next)
    {
        assert(i < 27);
        if (!allow || slots[i] != old || writes++ == fail)
            return false;
        slots[i] = next;
        if (writes == 27 && foreign >= 0)
            slots[foreign] = 42;
        return true;
    }
    void stock(int skip = -1)
    {
        for (int i = 0; i < 27; i++)
            assert(slots[i] == (i == skip ? 42 : base + text[i / 3]));
    }
};
using S = Session<Mock>;
int main(int argc, char **argv)
{
    assert(argc == 3);
    auto root = std::filesystem::absolute(argv[1]);
    auto path = root / "mock-locale";
    std::filesystem::create_directories(path);
    std::ofstream(path / "LINKDATA_PATCH.IDX") << "i";
    std::ofstream(path / "LINKDATA_PATCH.BIN") << "b";
    J j = J::parse(
        R"({"schema": 2, "id": "mock-locale", "locale": "xx", "profile": "steam-eu-1-7-3d", "name": "Mock", "version": "1", "type": "language", "restart_required": true, "idx": {"size": 1, "sha256": "de7d1b721a1e0632b7cf04edf5032c8ecffa9f9a08492152b926f1a5a7e765d7"}, "bin": {"size": 1, "sha256": "3e23e8160039594a33894f6564e1b1348bbd7a0088d42c4acb73eeaed59c009d"}})");
    j["room_labels"] = J::parse(std::ifstream(argv[2]));
    auto save = [&](J x) {
        std::ofstream(path / "manifest.json") << x.dump();
        return L::Parse(path);
    };
    auto pack = save(j);
    assert(pack && pack->rooms);
    std::string expected = "c7736c7fa7c2a6ea7073dfc5d8804052f98eecf6c3b681b0ad1bad5a11d2d943";
    assert(pack->manifestSha == expected && L::Identity(*pack).size() == 9);
    assert(L::Select(root, &*pack) && L::Selected(root, {*pack}) == pack->id);
    auto v1 = j;
    v1.erase("room_labels");
    v1["schema"] = 1;
    auto legacy = save(v1);
    assert(legacy && !legacy->rooms && L::Identity(*legacy).size() == 8);
    assert(L::Selected(root, {*legacy}).empty());
    assert(L::Select(root, &*legacy) && L::Selected(root, {*legacy}) == legacy->id);
    assert(save(j) && L::Select(root, &*pack));
    for (auto key : {"id", "profile", "locale", "version", "name", "bin", "idx", "form"})
    {
        auto x = j;
        std::string k = key;
        if (k == "bin" || k == "idx")
            x[k]["sha256"] = std::string(64, 'a');
        else if (k == "form")
            x["room_labels"]["sizes"]["tiny"]["F"] = "Test ";
        else
            x[k] = "changed";
        auto p = save(x);
        assert(!p || L::Selected(root, {*p}).empty());
        assert(!L::Select(root, &*pack));
    }
    auto x = j;
    x["schema"] = 1;
    assert(!save(x));
    x = j;
    x.erase("room_labels");
    assert(!save(x));
    x = j;
    x["room_labels"]["address"] = 123;
    assert(!save(x));
    x = j;
    x["room_labels"]["encoding"] = "utf8";
    assert(!save(x));
    x = j;
    x["room_labels"]["ambience"]["cool"].erase("N");
    assert(!save(x));
    x = j;
    x["room_labels"]["sizes"]["small"]["P"] = "Test ";
    assert(!save(x));
    for (std::string s :
         {"", " ", " x ", "x", "x  ", "x\n ", "x% ", "{X} ", "<b> ", "\u0410 ", "abcdefghijklmnopq ", "♫♫♫♫♫♫♫♫♫♫♫ "})
    {
        x = j;
        x["room_labels"]["sizes"]["small"]["F"] = s;
        assert(!save(x));
    }
    x = j;
    x["room_labels"]["sizes"]["tiny"]["M"] = std::string("x\0y ", 4);
    assert(!save(x));
    std::ofstream(path / "manifest.json") << "{\"schema\":2," << j.dump().substr(1);
    assert(!L::Parse(path));
    assert(Valid("♫♫♫♫♫♫♫♫♫♫ "));
    assert(!Valid(std::string("\xC3", 1) + " "));
    for (unsigned mask = 0; mask < 5; mask++)
    {
        for (unsigned flags = 0; flags < 16; flags++)
        {
            const bool ready =
                ArchivesReady((flags & 1) != 0, (flags & 2) != 0, (flags & 4) != 0, (flags & 8) != 0, mask);
            assert(ready == (flags == 15 && mask == 3));
            Mock trial;
            S once;
            assert(once.tick(trial, &*pack->rooms, ready) == ready);
            if (!ready)
                assert(!trial.writes);
            assert(once.stop(trial));
            trial.stock();
        }
    }
    assert(pack->rooms->fieldGender == -1);
    Mock legacyData;
    legacyData.page = false;
    S legacySession;
    assert(legacySession.tick(legacyData, &*pack->rooms, true));
    assert(legacySession.stop(legacyData) && !legacyData.fieldChecks && !legacyData.fieldWrites);
    for (const J &bad : J::array({"", "m", "F ", "NUL", "P", 1, true, nullptr, J::array(), J::object()}))
    {
        auto doc = j;
        doc["room_labels"]["field_gender"] = bad;
        assert(!save(doc));
    }
    for (const char *unknown : {"room_gender", "plaza_gender", "pen_gender", "field_address"})
    {
        auto doc = j;
        doc["room_labels"]["field_gender"] = "F";
        doc["room_labels"][unknown] = "M";
        assert(!save(doc));
    }
    for (int gender = 0; gender < 3; ++gender)
    {
        auto doc = j;
        doc["room_labels"]["field_gender"] = std::string(1, "MFN"[gender]);
        auto selected = save(doc);
        assert(selected && selected->rooms && selected->rooms->fieldGender == gender);
        assert(L::Selected(root, {*selected}).empty());
        assert(L::Select(root, &*selected) && L::Selected(root, {*selected}) == selected->id);
        assert(save(j) && !L::Select(root, &*selected));
        const auto *forms = &*selected->rooms;
        Mock m;
        S session;
        const auto original = m.cells;
        assert(!session.tick(m, forms, false) && !m.writes && !m.fieldChecks);
        assert(session.tick(m, forms, true) && session.tick(m, forms, true));
        assert(m.cells[1] == gender && m.fieldWrites == (gender ? 1 : 0));
        assert(session.stop(m) && m.cells == original && m.fieldWrites == (gender ? 2 : 0));
        m.stock();
        for (unsigned i = 0; i < 8; ++i)
        {
            Mock a;
            S first;
            a.cells[i] = 7;
            assert(!first.tick(a, forms, true) && !a.writes && !a.fieldWrites);
            Mock b;
            S second;
            assert(second.tick(b, forms, true));
            b.cells[i] = 7;
            assert(!second.tick(b, forms, true));
            auto remaining = original;
            remaining[i] = 7;
            assert(b.cells == remaining && !second.tick(b, forms, true));
            b.stock();
        }
        Mock c;
        S denied;
        c.page = false;
        assert(!denied.tick(c, forms, true) && !c.writes);
        Mock d;
        S partial;
        d.fail = 26;
        assert(!partial.tick(d, forms, true) && !d.fieldWrites);
        d.stock();
        if (!gender)
            continue;
        Mock e;
        S raced;
        e.race = true;
        assert(!raced.tick(e, forms, true) && e.cells[1] == 7 && !e.fieldWrites);
        e.stock();
        Mock f;
        S changed;
        f.late = true;
        assert(!changed.tick(f, forms, true) && f.cells[1] == 0 && f.cells[5] == 7);
        f.stock();
        Mock g;
        S loss;
        assert(loss.tick(g, forms, true) && !loss.tick(g, forms, false) && g.cells == original);
        g.stock();
        Mock h;
        S conflict;
        assert(conflict.tick(h, forms, true));
        h.cells[1] = 7;
        assert(!conflict.stop(h) && h.cells[1] == 7);
        h.stock();
    }
    std::cout << "PASS optional Field M/F/N, eight guards, manifest changes, ownership and rollback\n";
    // Distinguish every slot independently of the invariant public example.
    for (unsigned i = 0; i < 9; i++)
    {
        std::string key = names[i];
        key.pop_back();
        for (auto g : {"M", "F", "N"})
            j["room_labels"][i < 4 ? "sizes" : "ambience"][key][g] = key + g + " ";
    }
    pack = save(j);
    assert(pack && pack->rooms);
    auto bank = &*pack->rooms;
    for (int i = 0; i < 27; i++)
    {
        Mock a;
        S t;
        a.fail = i;
        assert(!t.tick(a, bank, true));
        a.stock();
        assert(!t.tick(a, bank, true));
        Mock b;
        S u;
        b.slots[i] = 42;
        assert(!u.tick(b, bank, true) && !b.writes);
        b.stock(i);
        Mock c;
        S v;
        c.foreign = i;
        assert(!v.tick(c, bank, true));
        c.stock(i);
        Mock d;
        S w;
        assert(w.tick(d, bank, true));
        d.slots[i] = 42;
        assert(!w.tick(d, bank, true));
        d.stock(i);
        Mock e;
        S y;
        assert(y.tick(e, bank, true));
        e.fail = 27 + i;
        assert(!y.stop(e));
        assert(y.stop(e));
        e.stock();
    }
    Mock m;
    S s;
    assert(!s.tick(m, nullptr, true) && !s.tick(m, bank, false) && !m.writes);
    assert(s.tick(m, bank, true) && s.tick(m, bank, true) && m.writes == 27);
    for (int i = 0; i < 27; i++)
    {
        std::string label = names[i / 3];
        label.back() = "MFN"[i % 3];
        label += " ";
        assert(label == reinterpret_cast<const char *>(m.slots[i]));
    }
    auto ptr = reinterpret_cast<const char *>(m.slots[4]);
    assert(!s.tick(m, bank, false));
    m.stock();
    assert(std::string(ptr) == "smallF ");
    Mock a;
    S t;
    a.ok = false;
    assert(!t.tick(a, bank, true) && !a.writes);
    Mock b;
    S u;
    assert(u.tick(b, bank, true));
    b.allow = false;
    assert(!u.tick(b, bank, true));
    b.allow = true;
    assert(u.stop(b));
    b.stock();
    std::cout << "PASS schema 1/2, selection digest, malformed inputs, archive readiness, 27 slots x 5 fault "
                 "scenarios, loss of readiness, page refusal, lifetime\n";
}
