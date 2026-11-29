// SPDX-License-Identifier: MIT
//
// MessageFormat `date` and `time` styles from a CLDR subset (docs/design/message-format.md section
// 8): month and weekday names plus the four standard patterns for en, de, fr, es, it, pt, nl, ja,
// zh, ru, pl, tr and ko; every other language renders the CLDR root (ISO-like) patterns. The value
// is Unix seconds, rendered in UTC.

#include "message_format_locale.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace tessera::appfw::message_format_detail {
namespace {

struct DateData {
    std::string_view language;
    std::array<std::string_view, 12> months_abbr;
    std::array<std::string_view, 12> months_wide;
    std::array<std::string_view, 7> weekdays_wide; // Sunday first
    std::array<std::string_view, 4> date_patterns; // short, medium, long, full
    std::array<std::string_view, 4> time_patterns;
};

// CLDR 42+ en puts U+202F before AM/PM.
constexpr DateData kDateData[] = {
    {"en",
     {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"},
     {"January", "February", "March", "April", "May", "June", "July", "August", "September",
      "October", "November", "December"},
     {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"},
     {"M/d/yy", "MMM d, y", "MMMM d, y", "EEEE, MMMM d, y"},
     {"h:mm\u202fa", "h:mm:ss\u202fa", "h:mm:ss\u202fa 'UTC'", "h:mm:ss\u202fa 'UTC'"}},
    {"de",
     {"Jan.", "Feb.", "M\u00e4rz", "Apr.", "Mai", "Juni", "Juli", "Aug.", "Sept.", "Okt.", "Nov.",
      "Dez."},
     {"Januar", "Februar", "M\u00e4rz", "April", "Mai", "Juni", "Juli", "August", "September",
      "Oktober", "November", "Dezember"},
     {"Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag"},
     {"dd.MM.yy", "dd.MM.y", "d. MMMM y", "EEEE, d. MMMM y"},
     {"HH:mm", "HH:mm:ss", "HH:mm:ss 'UTC'", "HH:mm:ss 'UTC'"}},
    {"fr",
     {"janv.", "f\u00e9vr.", "mars", "avr.", "mai", "juin", "juil.", "ao\u00fbt", "sept.", "oct.",
      "nov.", "d\u00e9c."},
     {"janvier", "f\u00e9vrier", "mars", "avril", "mai", "juin", "juillet", "ao\u00fbt",
      "septembre", "octobre", "novembre", "d\u00e9cembre"},
     {"dimanche", "lundi", "mardi", "mercredi", "jeudi", "vendredi", "samedi"},
     {"dd/MM/y", "d MMM y", "d MMMM y", "EEEE d MMMM y"},
     {"HH:mm", "HH:mm:ss", "HH:mm:ss 'UTC'", "HH:mm:ss 'UTC'"}},
    {"es",
     {"ene", "feb", "mar", "abr", "may", "jun", "jul", "ago", "sept", "oct", "nov", "dic"},
     {"enero", "febrero", "marzo", "abril", "mayo", "junio", "julio", "agosto", "septiembre",
      "octubre", "noviembre", "diciembre"},
     {"domingo", "lunes", "martes", "mi\u00e9rcoles", "jueves", "viernes", "s\u00e1bado"},
     {"d/M/yy", "d MMM y", "d 'de' MMMM 'de' y", "EEEE, d 'de' MMMM 'de' y"},
     {"H:mm", "H:mm:ss", "H:mm:ss 'UTC'", "H:mm:ss 'UTC'"}},
};

constexpr DateData kMoreDateData[] = {
    {"it",
     {"gen", "feb", "mar", "apr", "mag", "giu", "lug", "ago", "set", "ott", "nov", "dic"},
     {"gennaio", "febbraio", "marzo", "aprile", "maggio", "giugno", "luglio", "agosto", "settembre",
      "ottobre", "novembre", "dicembre"},
     {"domenica", "luned\u00ec", "marted\u00ec", "mercoled\u00ec", "gioved\u00ec", "venerd\u00ec",
      "sabato"},
     {"dd/MM/yy", "d MMM y", "d MMMM y", "EEEE d MMMM y"},
     {"HH:mm", "HH:mm:ss", "HH:mm:ss 'UTC'", "HH:mm:ss 'UTC'"}},
    {"pt",
     {"jan.", "fev.", "mar.", "abr.", "mai.", "jun.", "jul.", "ago.", "set.", "out.", "nov.",
      "dez."},
     {"janeiro", "fevereiro", "mar\u00e7o", "abril", "maio", "junho", "julho", "agosto", "setembro",
      "outubro", "novembro", "dezembro"},
     {"domingo", "segunda-feira", "ter\u00e7a-feira", "quarta-feira", "quinta-feira", "sexta-feira",
      "s\u00e1bado"},
     {"dd/MM/y", "d 'de' MMM 'de' y", "d 'de' MMMM 'de' y", "EEEE, d 'de' MMMM 'de' y"},
     {"HH:mm", "HH:mm:ss", "HH:mm:ss 'UTC'", "HH:mm:ss 'UTC'"}},
    {"nl",
     {"jan", "feb", "mrt", "apr", "mei", "jun", "jul", "aug", "sep", "okt", "nov", "dec"},
     {"januari", "februari", "maart", "april", "mei", "juni", "juli", "augustus", "september",
      "oktober", "november", "december"},
     {"zondag", "maandag", "dinsdag", "woensdag", "donderdag", "vrijdag", "zaterdag"},
     {"dd-MM-y", "d MMM y", "d MMMM y", "EEEE d MMMM y"},
     {"HH:mm", "HH:mm:ss", "HH:mm:ss 'UTC'", "HH:mm:ss 'UTC'"}},
    // ja and zh write numeric dates; only the weekday needs names.
    {"ja",
     {},
     {},
     {"\u65e5\u66dc\u65e5", "\u6708\u66dc\u65e5", "\u706b\u66dc\u65e5", "\u6c34\u66dc\u65e5",
      "\u6728\u66dc\u65e5", "\u91d1\u66dc\u65e5", "\u571f\u66dc\u65e5"},
     {"y/MM/dd", "y/MM/dd", "y\u5e74M\u6708d\u65e5", "y\u5e74M\u6708d\u65e5EEEE"},
     {"H:mm", "H:mm:ss", "H:mm:ss 'UTC'", "H:mm:ss 'UTC'"}},
    {"zh",
     {},
     {},
     {"\u661f\u671f\u65e5", "\u661f\u671f\u4e00", "\u661f\u671f\u4e8c", "\u661f\u671f\u4e09",
      "\u661f\u671f\u56db", "\u661f\u671f\u4e94", "\u661f\u671f\u516d"},
     {"y/M/d", "y\u5e74M\u6708d\u65e5", "y\u5e74M\u6708d\u65e5", "y\u5e74M\u6708d\u65e5EEEE"},
     {"HH:mm", "HH:mm:ss", "HH:mm:ss 'UTC'", "HH:mm:ss 'UTC'"}},
};

// ru, pl and tr name months and weekdays; ko writes numeric dates and only names the weekday. The
// long and full month names are the genitive forms a date uses (ru and pl decline them), which is
// also what CLDR's format context carries.
constexpr DateData kExtraDateData[] = {
    {"ru",
     {"\u044f\u043d\u0432.", "\u0444\u0435\u0432\u0440.", "\u043c\u0430\u0440.",
      "\u0430\u043f\u0440.", "\u043c\u0430\u044f", "\u0438\u044e\u043d.", "\u0438\u044e\u043b.",
      "\u0430\u0432\u0433.", "\u0441\u0435\u043d\u0442.", "\u043e\u043a\u0442.",
      "\u043d\u043e\u044f\u0431.", "\u0434\u0435\u043a."},
     {"\u044f\u043d\u0432\u0430\u0440\u044f", "\u0444\u0435\u0432\u0440\u0430\u043b\u044f",
      "\u043c\u0430\u0440\u0442\u0430", "\u0430\u043f\u0440\u0435\u043b\u044f",
      "\u043c\u0430\u044f", "\u0438\u044e\u043d\u044f", "\u0438\u044e\u043b\u044f",
      "\u0430\u0432\u0433\u0443\u0441\u0442\u0430",
      "\u0441\u0435\u043d\u0442\u044f\u0431\u0440\u044f",
      "\u043e\u043a\u0442\u044f\u0431\u0440\u044f", "\u043d\u043e\u044f\u0431\u0440\u044f",
      "\u0434\u0435\u043a\u0430\u0431\u0440\u044f"},
     {"\u0432\u043e\u0441\u043a\u0440\u0435\u0441\u0435\u043d\u044c\u0435",
      "\u043f\u043e\u043d\u0435\u0434\u0435\u043b\u044c\u043d\u0438\u043a",
      "\u0432\u0442\u043e\u0440\u043d\u0438\u043a", "\u0441\u0440\u0435\u0434\u0430",
      "\u0447\u0435\u0442\u0432\u0435\u0440\u0433", "\u043f\u044f\u0442\u043d\u0438\u0446\u0430",
      "\u0441\u0443\u0431\u0431\u043e\u0442\u0430"},
     {"dd.MM.y", "d MMM y '\u0433'.", "d MMMM y '\u0433'.", "EEEE, d MMMM y '\u0433'."},
     {"HH:mm", "HH:mm:ss", "HH:mm:ss 'UTC'", "HH:mm:ss 'UTC'"}},
    {"pl",
     {"sty", "lut", "mar", "kwi", "maj", "cze", "lip", "sie", "wrz", "pa\u017a", "lis", "gru"},
     {"stycznia", "lutego", "marca", "kwietnia", "maja", "czerwca", "lipca", "sierpnia",
      "wrze\u015bnia", "pa\u017adziernika", "listopada", "grudnia"},
     {"niedziela", "poniedzia\u0142ek", "wtorek", "\u015broda", "czwartek", "pi\u0105tek",
      "sobota"},
     {"d.MM.y", "d MMM y", "d MMMM y", "EEEE, d MMMM y"},
     {"HH:mm", "HH:mm:ss", "HH:mm:ss 'UTC'", "HH:mm:ss 'UTC'"}},
    {"tr",
     {"Oca", "\u015eub", "Mar", "Nis", "May", "Haz", "Tem", "A\u011fu", "Eyl", "Eki", "Kas", "Ara"},
     {"Ocak", "\u015eubat", "Mart", "Nisan", "May\u0131s", "Haziran", "Temmuz", "A\u011fustos",
      "Eyl\u00fcl", "Ekim", "Kas\u0131m", "Aral\u0131k"},
     {"Pazar", "Pazartesi", "Sal\u0131", "\u00c7ar\u015famba", "Per\u015fembe", "Cuma",
      "Cumartesi"},
     {"d.MM.y", "d MMM y", "d MMMM y", "d MMMM y EEEE"},
     {"HH:mm", "HH:mm:ss", "HH:mm:ss 'UTC'", "HH:mm:ss 'UTC'"}},
    // ko writes numeric dates, and its 12-hour clock puts the day period first (`day_period`).
    {"ko",
     {},
     {},
     {"\uc77c\uc694\uc77c", "\uc6d4\uc694\uc77c", "\ud654\uc694\uc77c", "\uc218\uc694\uc77c",
      "\ubaa9\uc694\uc77c", "\uae08\uc694\uc77c", "\ud1a0\uc694\uc77c"},
     {"yy. M. d.", "y. M. d.", "y\ub144 M\uc6d4 d\uc77c", "y\ub144 M\uc6d4 d\uc77c EEEE"},
     {"a h:mm", "a h:mm:ss", "a h\uc2dc m\ubd84 s\ucd08 'UTC'", "a h\uc2dc m\ubd84 s\ucd08 'UTC'"}},
};

// CLDR root: used for languages without a table here. English names are never shown because the
// root patterns are numeric.
constexpr DateData kRoot = {"",
                            {},
                            {},
                            {},
                            {"y-MM-dd", "y-MM-dd", "y-MM-dd", "y-MM-dd"},
                            {"HH:mm", "HH:mm:ss", "HH:mm:ss 'UTC'", "HH:mm:ss 'UTC'"}};

struct Civil {
    std::int64_t year;
    unsigned month;   // 1..12
    unsigned day;     // 1..31
    unsigned weekday; // 0 = Sunday
    unsigned hour;
    unsigned minute;
    unsigned second;
};

// Howard Hinnant's days-to-civil conversion (proleptic Gregorian).
Civil civil_from_seconds(std::int64_t seconds) {
    std::int64_t days = seconds / 86400;
    std::int64_t rem = seconds % 86400;
    if (rem < 0) {
        rem += 86400;
        --days;
    }
    Civil civil{};
    civil.hour = static_cast<unsigned>(rem / 3600);
    civil.minute = static_cast<unsigned>(rem % 3600 / 60);
    civil.second = static_cast<unsigned>(rem % 60);
    civil.weekday = static_cast<unsigned>(((days % 7) + 11) % 7); // 1970-01-01 was a Thursday
    const std::int64_t z = days + 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const auto doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const std::int64_t y = static_cast<std::int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    civil.day = doy - (153 * mp + 2) / 5 + 1;
    civil.month = mp < 10 ? mp + 3 : mp - 9;
    civil.year = y + (civil.month <= 2 ? 1 : 0);
    return civil;
}

void append_padded(std::string& out, std::int64_t value, std::size_t width) {
    std::string digits = std::to_string(value);
    if (digits.size() < width) {
        out.append(width - digits.size(), '0');
    }
    out += digits;
}

const DateData& data_for(std::string_view locale) {
    std::string_view language = locale.substr(0, locale.find_first_of("-_"));
    for (const auto& table :
         {std::span<const DateData>(kDateData), std::span<const DateData>(kMoreDateData),
          std::span<const DateData>(kExtraDateData)}) {
        for (const DateData& data : table) {
            if (language.size() == data.language.size() &&
                (language[0] | 0x20) == data.language[0] &&
                (language[1] | 0x20) == data.language[1]) {
                return data;
            }
        }
    }
    return kRoot;
}

// The 12-hour day period: AM/PM everywhere but ko, which says U+C624 U+C804 / U+C624 U+D6C4.
std::string_view day_period(const DateData& data, bool pm) {
    if (data.language == "ko") {
        return pm ? "\uc624\ud6c4" : "\uc624\uc804";
    }
    return pm ? "PM" : "AM";
}

// Runs of the CLDR pattern letters y M d E H h m s a; `'..'` quotes literal text, `''` is one
// apostrophe.
void render(std::string_view pattern, const DateData& data, const Civil& civil, std::string& out) {
    std::size_t i = 0;
    while (i < pattern.size()) {
        const char c = pattern[i];
        if (c == '\'') {
            if (i + 1 < pattern.size() && pattern[i + 1] == '\'') {
                out.push_back('\'');
                i += 2;
                continue;
            }
            for (++i; i < pattern.size() && pattern[i] != '\''; ++i) {
                out.push_back(pattern[i]);
            }
            ++i;
            continue;
        }
        std::size_t run = 1;
        while (i + run < pattern.size() && pattern[i + run] == c) {
            ++run;
        }
        i += run;
        switch (c) {
        case 'y':
            append_padded(out, run == 2 ? civil.year % 100 : civil.year, run == 2 ? 2 : 1);
            break;
        case 'M':
            if (run >= 4) {
                out += data.months_wide[civil.month - 1];
            } else if (run == 3) {
                out += data.months_abbr[civil.month - 1];
            } else {
                append_padded(out, civil.month, run);
            }
            break;
        case 'd':
            append_padded(out, civil.day, run);
            break;
        case 'E':
            out += data.weekdays_wide[civil.weekday];
            break;
        case 'H':
            append_padded(out, civil.hour, run);
            break;
        case 'h':
            append_padded(out, civil.hour % 12 == 0 ? 12 : civil.hour % 12, run);
            break;
        case 'm':
            append_padded(out, civil.minute, run);
            break;
        case 's':
            append_padded(out, civil.second, run);
            break;
        case 'a':
            out += day_period(data, civil.hour >= 12);
            break;
        default:
            out.append(run, c);
            break;
        }
    }
}

} // namespace

bool parse_date_length(std::string_view text, DateLength& length) noexcept {
    while (!text.empty() && text.front() == ' ') {
        text.remove_prefix(1);
    }
    while (!text.empty() && text.back() == ' ') {
        text.remove_suffix(1);
    }
    if (text == "short") {
        length = DateLength::Short;
    } else if (text == "medium") {
        length = DateLength::Medium;
    } else if (text == "long") {
        length = DateLength::Long;
    } else if (text == "full") {
        length = DateLength::Full;
    } else {
        return false;
    }
    return true;
}

bool format_date_time(const DateTimeStyle& style, std::string_view locale, double seconds,
                      std::string& out) {
    constexpr double kMin = -62135596800.0; // 0001-01-01T00:00:00Z
    constexpr double kMax = 253402300799.0; // 9999-12-31T23:59:59Z
    if (!std::isfinite(seconds) || seconds < kMin || seconds > kMax) {
        return false;
    }
    const DateData& data = data_for(locale);
    const Civil civil = civil_from_seconds(static_cast<std::int64_t>(std::floor(seconds)));
    const auto index = static_cast<std::size_t>(style.length);
    render(style.time ? data.time_patterns[index] : data.date_patterns[index], data, civil, out);
    return true;
}

} // namespace tessera::appfw::message_format_detail
