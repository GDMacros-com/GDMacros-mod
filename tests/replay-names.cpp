#include "../public/src/ReplayNames.hpp"

#include <iostream>

int main() {
    struct Case {
        std::wstring_view stem;
        std::wstring_view extension;
        int copy;
        std::wstring_view filename;
    };
    constexpr Case cases[] = {
        {L"Tartarus", L".slc", 1, L"Tartarus.slc"},
        {L"Tartarus", L".slc", 2, L"Tartarus(2).slc"},
        {L"Tartarus", L".slc", 3, L"Tartarus(3).slc"},
        {L"Bloodbath", L".gdr2", 2, L"Bloodbath(2).gdr2"},
        {L"BAD PIGGIES", L".gdr2", 2, L"BAD PIGGIES(2).gdr2"},
        {L"Stereo Madness", L".gdr", 10, L"Stereo Madness(10).gdr"},
        {L"caf\u00e9", L".slc", 2, L"caf\u00e9(2).slc"},
    };

    for (auto const& test : cases) {
        auto filename = gdmacros::replayFilename(test.stem, test.extension, test.copy);
        if (filename != std::filesystem::path(test.filename) ||
            filename.extension() != std::filesystem::path(test.extension)) {
            std::wcerr << L"Expected " << test.filename << L", got " << filename.wstring() << L"\n";
            return 1;
        }
    }
    std::cout << "Replay filename checks passed for Silicate, Mega Hack, Eclipse and zBot.\n";
}
