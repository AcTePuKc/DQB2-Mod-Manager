#pragma once
#include "../vendor/json/json.hpp"
#include <array>
#include <cstdint>
#include <cstring>
#include <new>
#include <string>
namespace RoomLabels
{
using Word = std::uintptr_t;
static_assert(sizeof(Word) == 8);
constexpr Word table = 0x13362a0;
constexpr Word text[] = {0xef3a40, 0xef3a8c, 0xef3ad8, 0xef3b28, 0xef3b78, 0xef3bc4, 0xef3c10, 0xef3c60, 0xef3cb8};
constexpr const char *names[] = {"tiny ", "small ",   "large ",      "enormous ", "cute ",
                                 "cool ", "natural ", "flamboyant ", "cheeky "};
struct Bank
{
    char form[27][32]{};
    signed char fieldGender = -1; // Omitted descriptors never inspect the selector block.
};
inline bool Valid(const std::string &s)
{
    if (s.size() < 2 || s.size() > 31 || s.back() != ' ')
        return false;
    bool space = true;
    unsigned count = 0;
    for (size_t i = 0; i < s.size();)
    {
        unsigned c = (unsigned char)s[i++];
        if (++count > 17)
            return false;
        if (c == 32)
        {
            if (space)
                return false;
            space = true;
            continue;
        }
        space = false;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
            continue;
        if (i >= s.size())
            return false;
        unsigned b = (unsigned char)s[i++];
        if (c == 0xc3 && b >= 128 && b <= 191 && b != 151 && b != 183)
            continue;
        if (c == 0xc5 && (b == 146 || b == 147))
            continue;
        if (c != 0xe2 || i >= s.size())
            return false;
        unsigned pair = (b << 8) | (unsigned char)s[i++];
        if (pair != 0x8483 && pair != 0x9886 && pair != 0x99a5 && pair != 0x99ab && pair != 0x978b)
            return false;
    }
    return true;
}
inline bool Decode(const nlohmann::json &j, Bank &out)
{
    try
    {
        if (j.size() != (j.contains("field_gender") ? 4u : 3u) || j.at("encoding") != "eu-carrier-v1" ||
            j.at("sizes").size() != 4 || j.at("ambience").size() != 5)
            return false;
        Bank copy{};
        if (j.contains("field_gender"))
        {
            const auto &gender = j.at("field_gender");
            if (gender != "M" && gender != "F" && gender != "N")
                return false;
            copy.fieldGender = gender == "M" ? 0 : gender == "F" ? 1 : 2;
        }
        unsigned k = 0;
        for (unsigned r = 0; r < 9; r++)
        {
            std::string key = names[r];
            key.pop_back();
            const auto &forms = j.at(r < 4 ? "sizes" : "ambience").at(key);
            if (forms.size() != 3)
                return false;
            for (auto gender : {"M", "F", "N"})
            {
                auto s = forms.at(gender).get<std::string>();
                if (!Valid(s))
                    return false;
                memcpy(copy.form[k++], s.data(), s.size());
            }
        }
        out = copy;
        return true;
    }
    catch (...)
    {
        return false;
    }
}
// The caller supplies only a validated startup snapshot, never a pending selection.
inline bool ArchivesReady(bool redirected, bool active, bool indexPinned, bool dataPinned, unsigned opened)
{
    return redirected && active && indexPinned && dataPinned && opened == 3;
}
// Serialized by the existing archive mutex. No retries after refusal.
template <class Store> class Session
{
    Bank *bank = nullptr;
    bool owned[27]{};
    bool terminal = false;
    bool fieldOwned = false;

    bool matches(Store &mem, int field) const
    {
        if (field == -1)
            return true;
        if (field < 0 || field > 2 || !mem.fieldAccessible())
            return false;
        // Only index 1 has a verified meaning. The rest are guards, never targets.
        const int expected[] = {1, field, 1, 0, 0, 2, 0, 2};
        for (unsigned i = 0; i < 8; ++i)
            if (mem.cell(i) != expected[i])
                return false;
        return true;
    }
    Word address(unsigned i) const
    {
        return reinterpret_cast<Word>(bank->form[i]);
    }

  public:
    Session() = default;
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;
    bool stop(Store &mem)
    {
        terminal = true;
        bool clean = true;
        if (fieldOwned)
        {
            // On a foreign value relinquish ownership permanently. No blind retries.
            fieldOwned = false;
            clean = matches(mem, bank->fieldGender);
            if (!mem.swapField(bank->fieldGender, 0) || !matches(mem, 0))
                clean = false;
        }
        for (int i = 26; i >= 0; --i)
            if (owned[i])
            {
                const Word original = mem.base + text[i / 3];
                if (!mem.swap(i, address(i), original))
                {
                    clean = false;
                    if (!mem.accessible() || mem.read(i) == address(i))
                        continue;
                }
                owned[i] = false;
                if (!mem.accessible() || mem.read(i) != original)
                    clean = false;
            }
        return clean;
    }
    bool tick(Store &mem, const Bank *pinned, bool ready)
    {
        if (terminal)
            return false;
        if (!ready || !pinned)
        {
            if (bank)
                stop(mem);
            return false;
        }
        auto reject = [&]() {
            stop(mem);
            return false;
        };
        if (!mem.valid())
            return reject();
        if (pinned->fieldGender < -1 || pinned->fieldGender > 2 ||
            !matches(mem, bank ? bank->fieldGender : (pinned->fieldGender < 0 ? -1 : 0)))
            return reject();
        if (bank && memcmp(bank, pinned, sizeof(Bank)))
            return reject();
        for (unsigned i = 0; i < 27; i++)
            if (mem.read(i) != (bank ? address(i) : mem.base + text[i / 3]))
                return reject();
        if (bank)
            return true;
        // Never release a published buffer. A native reader may retain it after rollback.
        bank = new (std::nothrow) Bank(*pinned);
        if (!bank)
            return reject();
        for (unsigned i = 0; i < 27; i++)
        {
            if (!mem.swap(i, mem.base + text[i / 3], address(i)))
                return reject();
            owned[i] = true;
        }
        if (!mem.accessible() || (bank->fieldGender >= 0 && !matches(mem, 0)))
            return reject();
        for (unsigned i = 0; i < 27; i++)
            if (mem.read(i) != address(i))
                return reject();
        if (bank->fieldGender > 0)
        {
            if (!mem.swapField(0, bank->fieldGender))
                return reject();
            fieldOwned = true;
            if (!matches(mem, bank->fieldGender))
                return reject();
        }
        return true;
    }
};
} // namespace RoomLabels
