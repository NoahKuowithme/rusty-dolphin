#include <QStringList>
#include <cstdio>

extern "C" bool dolphin_contains(const unsigned short *, size_t, const unsigned short *, size_t);

int main()
{
    const QStringList names = {
        QString(), "", "A", "Documents.TXT", "中文資料夾🚀.txt", "👩‍💻照片.png",
        "İstanbul", "Straße", "Café", "Cafe\u0301", QString::fromUtf16(u"x\0Y", 3),
        QString(4096, 'a') + "b"
    };
    const QStringList queries = {
        QString(), "", "A", "a", "DOC", "TXT", ".txt", "uments.", "Documents.TXT!",
        "中文", "資料夾", "🚀.", "👩‍💻", "💻", "照片", "i\u0307", "ß", "SS",
        "é", "e\u0301", QString::fromUtf16(u"\0Y", 2), "aaaab", QString(4096, 'a') + "c"
    };
    int checked = 0;
    for (bool sensitive : {true, false}) {
        for (const auto &name : names) {
            const auto text = sensitive ? name : name.toLower();
            for (const auto &query : queries) {
                const auto pattern = sensitive ? query : query.toLower();
                const bool expected = text.contains(pattern);
                const bool actual = dolphin_contains(text.utf16(), text.size(), pattern.utf16(), pattern.size());
                if (actual != expected) {
                    std::fprintf(stderr, "Mismatch case %d (sensitive=%d, n=%lld, m=%lld, expected=%d)\n",
                                 checked, sensitive, static_cast<long long>(text.size()),
                                 static_cast<long long>(pattern.size()), expected);
                    return 1;
                }
                ++checked;
            }
        }
    }
    std::printf("%d Qt/Rust plaintext checks passed\n", checked);
}
