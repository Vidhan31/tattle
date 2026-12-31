#pragma once

#include <QStringList>

namespace SarvamLanguages {

inline const QStringList& codes() {
    using namespace Qt::StringLiterals;
    static const QStringList languages {u"en-IN"_s,  u"hi-IN"_s,  u"bn-IN"_s,  u"gu-IN"_s,  u"kn-IN"_s,  u"ml-IN"_s,
                                        u"mr-IN"_s,  u"or-IN"_s,  u"pa-IN"_s,  u"ta-IN"_s,  u"te-IN"_s,  u"as-IN"_s,
                                        u"brx-IN"_s, u"doi-IN"_s, u"ks-IN"_s,  u"kok-IN"_s, u"mai-IN"_s, u"mni-IN"_s,
                                        u"ne-IN"_s,  u"sa-IN"_s,  u"sat-IN"_s, u"sd-IN"_s,  u"ur-IN"_s};
    return languages;
}

inline QString normalize(const QString& value) {
    using namespace Qt::StringLiterals;
    const QString code = value.trimmed();
    if (code == u"od-IN"_s) {
        return u"or-IN"_s;
    }
    return codes().contains(code) ? code : u"auto"_s;
}

} // namespace SarvamLanguages
