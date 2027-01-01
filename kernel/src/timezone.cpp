#include "timezone.hpp"

#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string_view>

#include "linux.hpp"
#include "log.hpp"
#include "registry.hpp"

namespace pn {

namespace {

TimeZone g_zone;

// Windows' zones and the places in them, as the tz database names these. Some names there are older ones
// of the same place.
struct Places {
    const char *zone, *places;
};
constexpr Places kPlaces[] = {
    {"UTC", "UTC Etc/UTC Etc/GMT GMT Etc/UCT Etc/Zulu"},
    {"China Standard Time", "Asia/Shanghai Asia/Hong_Kong Asia/Macau Asia/Chongqing Asia/Harbin PRC Hongkong"},
    {"Taipei Standard Time", "Asia/Taipei"},
    {"Singapore Standard Time", "Asia/Singapore Asia/Kuala_Lumpur Asia/Kuching Asia/Manila Asia/Brunei Asia/Makassar Singapore"},
    {"W. Australia Standard Time", "Australia/Perth"},
    {"Aus Central W. Standard Time", "Australia/Eucla"},
    {"Ulaanbaatar Standard Time", "Asia/Ulaanbaatar Asia/Choibalsan"},
    {"North Asia East Standard Time", "Asia/Irkutsk"},
    {"Tokyo Standard Time", "Asia/Tokyo Asia/Jayapura Asia/Dili Pacific/Palau Japan"},
    {"Korea Standard Time", "Asia/Seoul ROK"},
    {"North Korea Standard Time", "Asia/Pyongyang"},
    {"Yakutsk Standard Time", "Asia/Yakutsk Asia/Khandyga"},
    {"Transbaikal Standard Time", "Asia/Chita"},
    {"SE Asia Standard Time", "Asia/Bangkok Asia/Ho_Chi_Minh Asia/Saigon Asia/Jakarta Asia/Pontianak Asia/Phnom_Penh Asia/Vientiane Indian/Christmas"},
    {"North Asia Standard Time", "Asia/Krasnoyarsk Asia/Novokuznetsk"},
    {"N. Central Asia Standard Time", "Asia/Novosibirsk"},
    {"Tomsk Standard Time", "Asia/Tomsk"},
    {"Altai Standard Time", "Asia/Barnaul"},
    {"W. Mongolia Standard Time", "Asia/Hovd"},
    {"Myanmar Standard Time", "Asia/Yangon Asia/Rangoon Indian/Cocos"},
    {"Bangladesh Standard Time", "Asia/Dhaka Asia/Thimphu"},
    {"Central Asia Standard Time", "Asia/Bishkek Asia/Urumqi Indian/Chagos Asia/Kashgar"},
    {"Omsk Standard Time", "Asia/Omsk"},
    {"Nepal Standard Time", "Asia/Kathmandu Asia/Katmandu"},
    {"India Standard Time", "Asia/Kolkata Asia/Calcutta"},
    {"Sri Lanka Standard Time", "Asia/Colombo"},
    {"Pakistan Standard Time", "Asia/Karachi"},
    {"West Asia Standard Time", "Asia/Tashkent Asia/Samarkand Asia/Ashgabat Asia/Dushanbe Indian/Maldives Indian/Kerguelen"},
    {"Qyzylorda Standard Time", "Asia/Qyzylorda Asia/Almaty Asia/Aqtau Asia/Aqtobe Asia/Atyrau Asia/Oral Asia/Qostanay"},
    {"Ekaterinburg Standard Time", "Asia/Yekaterinburg"},
    {"Afghanistan Standard Time", "Asia/Kabul"},
    {"Arabian Standard Time", "Asia/Dubai Asia/Muscat"},
    {"Azerbaijan Standard Time", "Asia/Baku"},
    {"Caucasus Standard Time", "Asia/Yerevan"},
    {"Georgian Standard Time", "Asia/Tbilisi"},
    {"Mauritius Standard Time", "Indian/Mauritius Indian/Reunion Indian/Mahe"},
    {"Astrakhan Standard Time", "Europe/Astrakhan Europe/Ulyanovsk"},
    {"Saratov Standard Time", "Europe/Saratov"},
    {"Russia Time Zone 3", "Europe/Samara"},
    {"Iran Standard Time", "Asia/Tehran"},
    {"Arab Standard Time", "Asia/Riyadh Asia/Kuwait Asia/Aden Asia/Bahrain Asia/Qatar"},
    {"Arabic Standard Time", "Asia/Baghdad"},
    {"Belarus Standard Time", "Europe/Minsk"},
    {"E. Africa Standard Time", "Africa/Nairobi Africa/Addis_Ababa Africa/Asmara Africa/Dar_es_Salaam Africa/Djibouti Africa/Kampala Africa/Mogadishu Indian/Antananarivo Indian/Comoro Indian/Mayotte"},
    {"Russian Standard Time", "Europe/Moscow Europe/Kirov Europe/Simferopol"},
    {"Volgograd Standard Time", "Europe/Volgograd"},
    {"Turkey Standard Time", "Europe/Istanbul Asia/Istanbul Turkey"},
    {"Jordan Standard Time", "Asia/Amman"},
    {"Syria Standard Time", "Asia/Damascus"},
    {"Middle East Standard Time", "Asia/Beirut"},
    {"West Bank Standard Time", "Asia/Gaza Asia/Hebron"},
    {"Israel Standard Time", "Asia/Jerusalem Israel"},
    {"Egypt Standard Time", "Africa/Cairo"},
    {"E. Europe Standard Time", "Europe/Chisinau"},
    {"FLE Standard Time", "Europe/Kiev Europe/Kyiv Europe/Helsinki Europe/Riga Europe/Sofia Europe/Tallinn Europe/Vilnius Europe/Mariehamn"},
    {"GTB Standard Time", "Europe/Bucharest Europe/Athens Asia/Nicosia Asia/Famagusta"},
    {"Kaliningrad Standard Time", "Europe/Kaliningrad"},
    {"Libya Standard Time", "Africa/Tripoli"},
    {"Namibia Standard Time", "Africa/Windhoek"},
    {"South Africa Standard Time", "Africa/Johannesburg Africa/Blantyre Africa/Bujumbura Africa/Gaborone Africa/Harare Africa/Kigali Africa/Lubumbashi Africa/Lusaka Africa/Maputo Africa/Maseru Africa/Mbabane"},
    {"South Sudan Standard Time", "Africa/Juba"},
    {"Sudan Standard Time", "Africa/Khartoum"},
    {"W. Europe Standard Time", "Europe/Berlin Europe/Amsterdam Europe/Andorra Europe/Busingen Europe/Gibraltar Europe/Luxembourg Europe/Malta Europe/Monaco Europe/Oslo Europe/Rome Europe/San_Marino Europe/Stockholm Europe/Vaduz Europe/Vatican Europe/Vienna Europe/Zurich Arctic/Longyearbyen"},
    {"Romance Standard Time", "Europe/Paris Europe/Brussels Europe/Copenhagen Europe/Madrid Africa/Ceuta"},
    {"Central Europe Standard Time", "Europe/Budapest Europe/Belgrade Europe/Bratislava Europe/Ljubljana Europe/Podgorica Europe/Prague Europe/Tirane"},
    {"Central European Standard Time", "Europe/Warsaw Europe/Sarajevo Europe/Skopje Europe/Zagreb Poland"},
    {"W. Central Africa Standard Time", "Africa/Lagos Africa/Algiers Africa/Bangui Africa/Brazzaville Africa/Douala Africa/Kinshasa Africa/Libreville Africa/Luanda Africa/Malabo Africa/Ndjamena Africa/Niamey Africa/Porto-Novo Africa/Tunis"},
    {"Morocco Standard Time", "Africa/Casablanca Africa/El_Aaiun"},
    {"GMT Standard Time", "Europe/London Europe/Dublin Europe/Lisbon Europe/Guernsey Europe/Isle_of_Man Europe/Jersey Atlantic/Canary Atlantic/Faeroe Atlantic/Faroe Atlantic/Madeira GB"},
    {"Greenwich Standard Time", "Atlantic/Reykjavik Africa/Abidjan Africa/Accra Africa/Bamako Africa/Banjul Africa/Bissau Africa/Conakry Africa/Dakar Africa/Freetown Africa/Lome Africa/Monrovia Africa/Nouakchott Africa/Ouagadougou Atlantic/St_Helena"},
    {"Sao Tome Standard Time", "Africa/Sao_Tome"},
    {"Azores Standard Time", "Atlantic/Azores"},
    {"Cape Verde Standard Time", "Atlantic/Cape_Verde"},
    {"UTC-02", "America/Noronha Atlantic/South_Georgia"},
    {"Greenland Standard Time", "America/Godthab America/Nuuk"},
    {"E. South America Standard Time", "America/Sao_Paulo"},
    {"SA Eastern Standard Time", "America/Cayenne America/Fortaleza America/Belem America/Maceio America/Recife America/Santarem America/Paramaribo Atlantic/Stanley"},
    {"Argentina Standard Time", "America/Buenos_Aires America/Argentina/Buenos_Aires America/Argentina/Cordoba America/Argentina/Mendoza America/Argentina/Salta America/Argentina/Tucuman America/Argentina/Ushuaia"},
    {"Bahia Standard Time", "America/Bahia"},
    {"Tocantins Standard Time", "America/Araguaina"},
    {"Montevideo Standard Time", "America/Montevideo"},
    {"Magallanes Standard Time", "America/Punta_Arenas"},
    {"Saint Pierre Standard Time", "America/Miquelon"},
    {"Newfoundland Standard Time", "America/St_Johns"},
    {"Atlantic Standard Time", "America/Halifax America/Glace_Bay America/Goose_Bay America/Moncton America/Thule Atlantic/Bermuda"},
    {"Central Brazilian Standard Time", "America/Cuiaba America/Campo_Grande"},
    {"Paraguay Standard Time", "America/Asuncion"},
    {"Pacific SA Standard Time", "America/Santiago"},
    {"SA Western Standard Time", "America/La_Paz America/Manaus America/Puerto_Rico America/Santo_Domingo America/Barbados America/Martinique America/Port_of_Spain America/Curacao America/Guyana America/Porto_Velho America/Boa_Vista America/Anguilla America/Antigua America/Aruba America/Dominica America/Grenada America/Guadeloupe America/Montserrat America/St_Kitts America/St_Lucia America/St_Thomas America/St_Vincent America/Tortola"},
    {"Venezuela Standard Time", "America/Caracas"},
    {"Eastern Standard Time", "America/New_York America/Detroit America/Toronto America/Montreal America/Nassau America/Louisville America/Kentucky/Louisville America/Iqaluit US/Eastern"},
    {"US Eastern Standard Time", "America/Indiana/Indianapolis America/Indianapolis America/Fort_Wayne"},
    {"Cuba Standard Time", "America/Havana Cuba"},
    {"Haiti Standard Time", "America/Port-au-Prince"},
    {"Turks And Caicos Standard Time", "America/Grand_Turk"},
    {"Eastern Standard Time (Mexico)", "America/Cancun"},
    {"SA Pacific Standard Time", "America/Bogota America/Lima America/Guayaquil America/Panama America/Jamaica America/Cayman America/Rio_Branco America/Coral_Harbour"},
    {"Central Standard Time", "America/Chicago America/Winnipeg America/Menominee America/Matamoros America/Indiana/Knox America/North_Dakota/Center US/Central"},
    {"Central Standard Time (Mexico)", "America/Mexico_City America/Monterrey America/Merida America/Bahia_Banderas"},
    {"Canada Central Standard Time", "America/Regina America/Swift_Current"},
    {"Central America Standard Time", "America/Guatemala America/Belize America/Costa_Rica America/El_Salvador America/Managua America/Tegucigalpa Pacific/Galapagos"},
    {"Easter Island Standard Time", "Pacific/Easter"},
    {"Mountain Standard Time", "America/Denver America/Boise America/Edmonton America/Yellowknife America/Ciudad_Juarez US/Mountain"},
    {"Mountain Standard Time (Mexico)", "America/Mazatlan America/Chihuahua"},
    {"US Mountain Standard Time", "America/Phoenix America/Hermosillo America/Creston America/Dawson_Creek"},
    {"Yukon Standard Time", "America/Whitehorse America/Dawson"},
    {"Pacific Standard Time", "America/Los_Angeles America/Vancouver US/Pacific"},
    {"Pacific Standard Time (Mexico)", "America/Tijuana"},
    {"UTC-08", "Pacific/Pitcairn"},
    {"Alaskan Standard Time", "America/Anchorage America/Juneau America/Nome America/Sitka America/Yakutat"},
    {"UTC-09", "Pacific/Gambier"},
    {"Marquesas Standard Time", "Pacific/Marquesas"},
    {"Hawaiian Standard Time", "Pacific/Honolulu Pacific/Tahiti Pacific/Rarotonga Pacific/Johnston US/Hawaii"},
    {"Aleutian Standard Time", "America/Adak"},
    {"UTC-11", "Pacific/Pago_Pago Pacific/Niue Pacific/Midway"},
    {"Dateline Standard Time", "Etc/GMT+12"},
    {"AUS Central Standard Time", "Australia/Darwin"},
    {"Cen. Australia Standard Time", "Australia/Adelaide Australia/Broken_Hill"},
    {"AUS Eastern Standard Time", "Australia/Sydney Australia/Melbourne Australia/Canberra"},
    {"E. Australia Standard Time", "Australia/Brisbane Australia/Lindeman"},
    {"Tasmania Standard Time", "Australia/Hobart Antarctica/Macquarie"},
    {"Lord Howe Standard Time", "Australia/Lord_Howe"},
    {"West Pacific Standard Time", "Pacific/Port_Moresby Pacific/Guam Pacific/Saipan Pacific/Truk Pacific/Chuuk"},
    {"Vladivostok Standard Time", "Asia/Vladivostok Asia/Ust-Nera"},
    {"Bougainville Standard Time", "Pacific/Bougainville"},
    {"Magadan Standard Time", "Asia/Magadan"},
    {"Sakhalin Standard Time", "Asia/Sakhalin"},
    {"Russia Time Zone 10", "Asia/Srednekolymsk"},
    {"Russia Time Zone 11", "Asia/Kamchatka Asia/Anadyr"},
    {"Norfolk Standard Time", "Pacific/Norfolk"},
    {"Central Pacific Standard Time", "Pacific/Guadalcanal Pacific/Noumea Pacific/Efate Pacific/Ponape Pacific/Pohnpei Pacific/Kosrae"},
    {"New Zealand Standard Time", "Pacific/Auckland Antarctica/McMurdo NZ"},
    {"Fiji Standard Time", "Pacific/Fiji"},
    {"UTC+12", "Pacific/Tarawa Pacific/Majuro Pacific/Kwajalein Pacific/Funafuti Pacific/Nauru Pacific/Wake Pacific/Wallis"},
    {"Chatham Islands Standard Time", "Pacific/Chatham"},
    {"Tonga Standard Time", "Pacific/Tongatapu"},
    {"Samoa Standard Time", "Pacific/Apia"},
    {"UTC+13", "Pacific/Enderbury Pacific/Kanton Pacific/Fakaofo"},
    {"Line Islands Standard Time", "Pacific/Kiritimati"},
};

std::string host_zone() {
#ifdef __ANDROID__
    if (on_linux()) return linux_zone();
    if (const char* tz = std::getenv("TZ"); tz && *tz) return tz[0] == ':' ? tz + 1 : tz;
    char value[PROP_VALUE_MAX] = "";
    __system_property_get("persist.sys.timezone", value);
    return value;
#else
    return linux_zone();
#endif
}

const char* zone_of(const std::string& place) {
    if (place.empty()) return nullptr;
    for (auto& p : kPlaces) {
        std::string_view all = p.places;
        for (size_t at = 0; at < all.size();) {
            size_t end = std::min(all.find(' ', at), all.size());
            if (all.substr(at, end - at) == place) return p.zone;
            at = end + 1;
        }
    }
    return nullptr;
}

i32 minutes_east(time_t t) {
    if (on_linux()) return linux_seconds_east(t) / 60;  // the C library in here knows Android's zones only
    tm local{};
    localtime_r(&t, &local);
    return static_cast<i32>(local.tm_gmtoff / 60);
}

bool load(RegNode& n, TimeZone& z, int year) {
    const RegValue* v = reg_value(n, u"TZI");  // bias, standard, daylight, SYSTEMTIME twice
    // Zones whose rules have changed have a value for every year up to the last change.
    if (RegNode* years = reg_child(n, u"Dynamic DST"))
        if (const RegValue* last = reg_value(*years, u"LastEntry"); last && last->data.size() >= 4) {
            int end;
            std::memcpy(&end, last->data.data(), 4);
            if (const RegValue* rule = reg_value(*years, widen(std::to_string(std::min(year, end))))) v = rule;
        }
    if (!v || v->data.size() < 44) return false;
    i32 bias[3];
    std::memcpy(bias, v->data.data(), 12);
    z.key = n.name;
    z.bias = bias[0];
    z.standard_bias = bias[1];
    z.daylight_bias = bias[2];
    for (int i = 0; i < 2; ++i) {
        u16 d[8];
        std::memcpy(d, v->data.data() + 12 + 16 * i, 16);
        // SYSTEMTIME has the day of the week in third place, TIME_FIELDS at the end.
        u16 fields[8] = {d[0], d[1], d[3], d[4], d[5], d[6], d[7], d[2]};
        std::memcpy(i ? z.daylight_date : z.standard_date, fields, 16);
    }
    auto text = [&](const char16_t* name, const char16_t* other) {
        const RegValue* t = reg_value(n, name);
        if (!t) t = reg_value(n, other);
        std::u16string s;
        if (t) s.assign(reinterpret_cast<const char16_t*>(t->data.data()), t->data.size() / 2);
        while (!s.empty() && !s.back()) s.pop_back();
        return s.substr(0, 31);
    };
    z.standard = text(u"MUI_Std", u"Std");  // "@tzres.dll,-572": kernelbase.dll finds the name in the language
    z.daylight = text(u"MUI_Dlt", u"Dlt");
    return true;
}

i32 east(const TimeZone& z, bool daylight) { return -(z.bias + (daylight ? z.daylight_bias : z.standard_bias)); }

// Whether it gives the phone's time in January and in July.
bool fits(const TimeZone& z, i32 january, i32 july) {
    bool saves = z.standard_date[1] != 0, south = z.daylight_date[1] > z.standard_date[1];
    return east(z, saves && south) == january && east(z, saves && !south) == july;
}

}  // namespace

const TimeZone& timezone() { return g_zone; }

i64 timezone_bias(u32& id) {
    i32 now = minutes_east(time(nullptr));
    id = !g_zone.standard_date[1] ? 0 : now == east(g_zone, false) ? 1 : 2;
    return -static_cast<i64>(now) * 600'000'000;
}

void timezone_init() {
    RegistryLock lk;
    std::shared_ptr<RegNode> all, current;
    if (!nt_success(reg_open(u"\\REGISTRY\\MACHINE\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Time Zones", false, all))) return;
    time_t now = time(nullptr);
    using namespace std::chrono;
    const year y = year_month_day{floor<days>(sys_seconds{seconds{now} + minutes{minutes_east(now)}})}.year();
    auto first_of = [&](month m) { return static_cast<time_t>(sys_seconds{sys_days{y / m / 1}}.time_since_epoch().count()); };
    i32 january = minutes_east(first_of(January)), july = minutes_east(first_of(July));
    std::string place = host_zone();
    TimeZone z;
    bool found = false;
    if (const char* name = zone_of(place))
        if (RegNode* n = reg_child(*all, widen(name))) found = load(*n, z, int(y)) && fits(z, january, july);
    // A place that is not in the table, or whose rules have changed: any zone with the same time.
    if (!found) {
        reg_load(*all);
        for (auto& k : reg_kids(*all))
            if ((found = load(*k, z, int(y)) && fits(z, january, july))) break;
    }
    if (!found) {
        z = {};
        z.bias = -minutes_east(now);
    }
    g_zone = z;
    PN_INFO("[time] %s is \"%s\"", place.c_str(), narrow(z.key).c_str());

    // What the settings of Windows would have written; not kept.
    if (!nt_success(reg_open(u"\\REGISTRY\\MACHINE\\SYSTEM\\CurrentControlSet\\Control\\TimeZoneInformation", false, current))) return;
    auto set = [&](const char16_t* name, u32 type, const void* data, size_t size) {
        RegValue* v = const_cast<RegValue*>(reg_value(*current, name));
        if (!v) v = &current->values.emplace_back(RegValue{name, type, {}});
        v->type = type;
        v->data.assign(static_cast<const u8*>(data), static_cast<const u8*>(data) + size);
    };
    auto number = [&](const char16_t* name, i32 v) { set(name, reg::REG_DWORD, &v, 4); };
    auto text = [&](const char16_t* name, const std::u16string& s) { set(name, reg::REG_SZ, s.c_str(), 2 * s.size() + 2); };
    number(u"Bias", z.bias);
    number(u"StandardBias", z.standard_bias);
    number(u"DaylightBias", z.daylight_bias);
    number(u"ActiveTimeBias", -minutes_east(now));
    number(u"DynamicDaylightTimeDisabled", 0);
    text(u"TimeZoneKeyName", z.key);
    text(u"StandardName", z.standard);
    text(u"DaylightName", z.daylight);
    for (int i = 0; i < 2; ++i) {
        const u16* f = i ? z.daylight_date : z.standard_date;
        u16 d[8] = {f[0], f[1], f[7], f[2], f[3], f[4], f[5], f[6]};
        set(i ? u"DaylightStart" : u"StandardStart", reg::REG_BINARY, d, 16);
    }
}

}  // namespace pn
