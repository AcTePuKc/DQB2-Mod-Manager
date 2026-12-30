#pragma once
#include "game_profile.h"
#include "room_labels.h"
namespace RoomLabels
{
class Image
{
  public:
    bool accessible() const
    {
        return base && page(base, table, 216, true);
    }
    const Word base = reinterpret_cast<Word>(GetModuleHandleW(nullptr));
    static bool page(Word base, Word r, size_t n, bool data)
    {
        MEMORY_BASIC_INFORMATION m{};
        if (VirtualQuery(reinterpret_cast<void *>(base + r), &m, sizeof m) != sizeof m)
            return false;
        return Word(m.AllocationBase) == base && m.Type == MEM_IMAGE && m.State == MEM_COMMIT &&
               Word(m.BaseAddress) + m.RegionSize >= base + r + n &&
               (data ? (m.Protect == PAGE_READWRITE || m.Protect == PAGE_WRITECOPY) : m.Protect == PAGE_READONLY);
    }
    bool valid() const
    {
        if (!base || !GameProfile::ExactEu() || !page(base, table, 216, true))
            return false;
        const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
        if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew != 400)
            return false;
        auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + 400);
        if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
            nt->FileHeader.NumberOfSections != 12 || nt->FileHeader.TimeDateStamp != 0x66a30163 ||
            nt->FileHeader.SizeOfOptionalHeader != 240 || nt->OptionalHeader.SizeOfImage != 0x169f000)
            return false;
        auto s = IMAGE_FIRST_SECTION(nt);
        if (memcmp(s[2].Name, ".data", 6) || s[2].Characteristics != 0xc0000040 || s[2].VirtualAddress != 0x12bf000 ||
            s[2].Misc.VirtualSize != 0x2738c1 || memcmp(s[1].Name, ".rdata", 7) || s[1].Characteristics != 0x40000040 ||
            s[1].VirtualAddress != 0xe6d000 || s[1].Misc.VirtualSize != 0x451f55)
            return false;
        for (int i = 0; i < 9; i++)
        {
            auto len = strlen(names[i]) + 1;
            if (!page(base, text[i], len, false) || memcmp(reinterpret_cast<void *>(base + text[i]), names[i], len))
                return false;
        }
        return true;
    }
    static constexpr Word selectors = 0x1336280;
    static_assert(selectors + 32 == table && selectors % 4 == 0 && sizeof(LONG) == 4);
    bool fieldAccessible() const
    {
        return base && page(base, selectors, 32, true);
    }
    LONG cell(unsigned i) const
    {
        return *reinterpret_cast<volatile const LONG *>(base + selectors + 4 * i);
    }
    bool swapField(LONG old, LONG next)
    {
        if (!fieldAccessible() || !((old == 0 && (next == 1 || next == 2)) || (next == 0 && (old == 1 || old == 2))))
            return false;
        auto *target = reinterpret_cast<volatile LONG *>(base + selectors + 4);
        return InterlockedCompareExchange(target, next, old) == old;
    }
    Word read(unsigned i) const
    {
        return *reinterpret_cast<volatile const Word *>(base + table + 8 * i);
    }
    bool swap(unsigned i, Word old, Word next)
    {
        if (i >= 27 || !page(base, table, 216, true))
            return false;
        return Word(InterlockedCompareExchange64(reinterpret_cast<volatile LONG64 *>(base + table + 8 * i),
                                                 LONG64(next), LONG64(old))) == old;
    }
};
} // namespace RoomLabels
